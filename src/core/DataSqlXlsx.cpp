#include "core/Engine.hpp"
#include "core/DataInternal.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QSqlRecord>

namespace openamk {

using A = ActionType;

namespace {

bool parseSqlBinds(const QVariant& rawBinds, const std::function<QString(const QString&)>& expand,
                   QVariantList& outBinds, QString& errOut) {
    outBinds.clear();
    if (!rawBinds.isValid() || rawBinds.isNull()) return true;
    if (rawBinds.typeId() == QMetaType::QVariantList) {
        for (const QVariant& v : rawBinds.toList()) {
            outBinds.append(v.typeId() == QMetaType::QString ? QVariant(expand(v.toString())) : v);
        }
        return true;
    }
    if (rawBinds.typeId() == QMetaType::QStringList) {
        for (const QString& s : rawBinds.toStringList()) outBinds.append(expand(s));
        return true;
    }
    const QString text = expand(rawBinds.toString()).trimmed();
    if (text.isEmpty()) return true;
    QJsonParseError jerr;
    const QJsonDocument doc = QJsonDocument::fromJson(text.toUtf8(), &jerr);
    if (jerr.error != QJsonParseError::NoError || !doc.isArray()) {
        errOut = QStringLiteral("SQL binds must be a JSON array");
        return false;
    }
    for (const QJsonValue& item : doc.array()) {
        if (item.isNull() || item.isUndefined()) outBinds.append(QVariant());
        else if (item.isBool()) outBinds.append(item.toBool());
        else if (item.isDouble()) outBinds.append(item.toVariant());
        else if (item.isString()) outBinds.append(item.toString());
        else outBinds.append(QString::fromUtf8(QJsonDocument::fromVariant(item.toVariant()).toJson(QJsonDocument::Compact)));
    }
    return true;
}

} // namespace

bool ScriptEngine::executeDataSqlXlsx(const Action& a, QString& detail) {
    if (!m_data) m_data = std::make_shared<DataContext>();
    auto& context = *m_data;
    const auto t = a.type;
    const auto& p = a.params;
    const auto dry = m_platform.isDryRun;
    auto val = [&](const char* key, QString fallback = {}) {
        return expandVariables(p.value(key, fallback).toString());
    };
    auto fail = [&](QString why) {
        detail = redactSecrets(why);
        return false;
    };
    auto output = [&](const QString& value) {
        const auto var = p.value("var").toString().trimmed();
        if (var.isEmpty()) return fail(QStringLiteral("Missing result variable"));
        setVariable(var, value);
        return true;
    };
    auto count = [&](qsizetype n) { return output(QString::number(n)); };
    const auto value = val("value");
    const auto name = val("name", QStringLiteral("items"));
    const auto rawPath = val("path");

    if (t >= A::Database_Connect && t <= A::Database_Close) {
        const auto key = val("db", QStringLiteral("db"));
        if (t == A::Database_Close) {
            context.connections.remove(key);
            return true;
        }
        if (t <= A::Database_ConnectSQLite) {
            auto c = std::make_shared<Connection>();
            if (!dry) {
                const bool sqlite = (t == A::Database_ConnectSQLite);
                auto db = QSqlDatabase::addDatabase(sqlite ? QStringLiteral("QSQLITE") : QStringLiteral("QODBC"), c->id);
                QString dbName = sqlite ? rawPath.trimmed() : val("dsn");
                if (sqlite && !dbName.isEmpty() && dbName != QLatin1String(":memory:") &&
                    !dbName.startsWith(QStringLiteral("file:"), Qt::CaseInsensitive)) {
                    dbName = resolveScriptPath(dbName);
                }
                db.setDatabaseName(dbName);
                if (db.databaseName().isEmpty() || !db.open()) return fail(db.lastError().text());
            }
            context.connections.insert(key, c);
            return true;
        }
        auto c = context.connections.value(key);
        if (!c) return fail(QStringLiteral("Database is not connected"));
        if (dry) {
            detail = QStringLiteral("[dry] SQL skipped");
            if (t == A::Database_GetField) return output(QString());
            if (t == A::Database_RecordSetEOF || t == A::Database_RecordSetGetFieldCount) {
                return count(t == A::Database_RecordSetEOF ? 1 : 0);
            }
            return true;
        }
        if (t == A::Database_Execute) {
            c->query = QSqlQuery(QSqlDatabase::database(c->id));
            c->row = false;
            c->query.setForwardOnly(true);
            const QString sql = val("sql");
            if (p.contains(QStringLiteral("binds"))) {
                QVariantList binds;
                QString bindErr;
                if (!parseSqlBinds(p.value(QStringLiteral("binds")),
                                   [this](const QString& s) { return expandVariables(s); },
                                   binds, bindErr)) {
                    return fail(bindErr);
                }
                if (!binds.isEmpty()) {
                    if (!c->query.prepare(sql)) return fail(c->query.lastError().text());
                    for (const QVariant& b : binds) c->query.addBindValue(b);
                    if (!c->query.exec()) return fail(c->query.lastError().text());
                } else {
                    if (!c->query.exec(sql)) return fail(c->query.lastError().text());
                }
            } else {
                if (!c->query.exec(sql)) return fail(c->query.lastError().text());
            }
            c->row = c->query.isSelect() && c->query.next();
        } else if (t == A::Database_RecordSetEOF) {
            return count(!c->row ? 1 : 0);
        } else if (t == A::Database_RecordSetMoveNext) {
            c->row = c->query.next();
        } else if (t == A::Database_RecordSetGetFieldCount) {
            return count(c->query.record().count());
        } else {
            bool ok = false;
            const auto col = val("column", QStringLiteral("0"));
            int i = col.toInt(&ok);
            if (!ok) i = c->query.record().indexOf(col);
            if (!c->row || i < 0 || i >= c->query.record().count()) {
                return fail(QStringLiteral("No current row or field"));
            }
            return output(c->query.value(i).toString());
        }
        return !c->query.lastError().isValid() || fail(c->query.lastError().text());
    }

    if (t >= A::XLS_Open && t <= A::XLS_SheetColumnCount) {
        const auto id = val("book", QStringLiteral("book"));
        const auto tab = val("sheet", QStringLiteral("Sheet1"));
        if (t == A::XLS_Open || t == A::XLS_Save) {
            const QString path = resolveScriptPath(rawPath);
            if (!path.endsWith(QStringLiteral(".xlsx"), Qt::CaseInsensitive)) {
                return fail(QStringLiteral("Expected .xlsx"));
            }
            if (t == A::XLS_Open) {
                QByteArray bytes;
                if (dry) {
                    const QString key = m_mockFiles.contains(path) ? path : rawPath;
                    bytes = m_mockFiles.value(key).toLatin1();
                } else {
                    QFile f(path);
                    if (!f.open(QIODevice::ReadOnly) || f.size() > 64 * 1024 * 1024) {
                        return fail(QStringLiteral("Cannot open workbook"));
                    }
                    bytes = f.readAll();
                }
                Workbook book;
                if (!book.read(bytes, detail)) return false;
                context.books[id] = book;
                return true;
            }
            const auto bytes = context.books.value(id).write(detail);
            if (bytes.isEmpty()) return false;
            const bool replace = p.value("overwrite").toBool();
            if (dry) {
                if (!replace && m_mockFiles.contains(path)) return fail(QStringLiteral("File exists"));
                m_mockFiles[path] = QString::fromLatin1(bytes);
                return true;
            }
            if (!replace) {
                QFile f(path);
                if (!f.open(QIODevice::WriteOnly | QIODevice::NewOnly)) return fail(f.errorString());
                if (f.write(bytes) != bytes.size() || !f.flush()) {
                    f.remove();
                    return fail(QStringLiteral("Write failed"));
                }
                return true;
            }
            QSaveFile f(path);
            if (!f.open(QIODevice::WriteOnly) || f.write(bytes) != bytes.size() || !f.commit()) {
                return fail(f.errorString());
            }
            return true;
        }
        if (t == A::XLS_Create) {
            Workbook fresh;
            if (!fresh.add(tab)) return fail(QStringLiteral("Invalid sheet name"));
            context.books[id] = fresh;
            return true;
        }
        if (!context.books.contains(id)) return fail(QStringLiteral("Unknown workbook"));
        auto& book = context.books[id];
        if (t == A::XLS_AddSheet) return book.add(tab) || fail(QStringLiteral("Invalid or duplicate sheet"));
        const auto sheetName = tab.isEmpty() ? book.order.first() : tab;
        if (!book.sheets.contains(sheetName)) return fail(QStringLiteral("Unknown sheet"));
        if (t == A::XLS_DelSheet) {
            if (book.order.size() == 1) return fail(QStringLiteral("Cannot delete the last sheet"));
            book.order.removeAll(sheetName);
            book.sheets.remove(sheetName);
            return true;
        }
        auto& sheet = book.sheets[sheetName];
        const int r = val("row", QStringLiteral("1")).toInt();
        const int c = val("col", QStringLiteral("1")).toInt();
        if (r < 1 || r > 1048576 || c < 1 || c > 16384) return fail(QStringLiteral("Invalid cell"));
        if (t == A::XLS_GetCell) return output(sheet.value({r, c}));
        if (t == A::XLS_SetCell) {
            sheet.insert({r, c}, value);
            return true;
        }
        const bool byRow = (t == A::XLS_DelRow || t == A::XLS_GetRow || t == A::XLS_SetRow);
        if (t == A::XLS_DelRow || t == A::XLS_DelColumn) {
            Workbook::Sheet next;
            for (auto it = sheet.cbegin(); it != sheet.cend(); ++it) {
                auto pos = it.key();
                int& axis = byRow ? pos.first : pos.second;
                if (axis == (byRow ? r : c)) continue;
                if (axis > (byRow ? r : c)) --axis;
                next.insert(pos, it.value());
            }
            sheet = std::move(next);
            return true;
        }
        auto pos = [&](int i) { return byRow ? qMakePair(r, i) : qMakePair(i, c); };
        if (t == A::XLS_SetRow || t == A::XLS_SetColumn) {
            const auto arrIt = m_arrays.constFind(name);
            if (arrIt == m_arrays.constEnd() || arrIt->size() > (byRow ? 16384 : 1048576)) {
                return fail(QStringLiteral("Missing or oversized array"));
            }
            int i = 0;
            for (const auto& item : *arrIt) sheet.insert(pos(++i), item);
            return true;
        }
        int rows = 0, cols = 0;
        for (auto it = sheet.cbegin(); it != sheet.cend(); ++it) {
            rows = qMax(rows, it.key().first);
            cols = qMax(cols, it.key().second);
        }
        if (t == A::XLS_SheetRowCount) return count(rows);
        if (t == A::XLS_SheetColumnCount) return count(cols);
        QStringList items;
        for (int i = 1; i <= (byRow ? cols : rows); ++i) items.append(sheet.value(pos(i)));
        m_arrays[name] = items;
        setVariable(name + QStringLiteral("_len"), QString::number(items.size()));
        return true;
    }

    return fail(QStringLiteral("Unsupported SQL/XLSX action"));
}

} // namespace openamk
