#include "core/Engine.hpp"
#include "core/Expression.hpp"
#include "core/OcrEngine.hpp"
#include "core/ScriptIO.hpp"
#include "core/SecretsStore.hpp"
#include "core/UiAutomation.hpp"
#include "core/Vision.hpp"
#include "core/TargetFinder.hpp"

#include <QClipboard>
#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QEventLoop>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSaveFile>
#include <QScopedValueRollback>
#include <QDateTime>
#include <QDesktopServices>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QProcess>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QThread>
#include <QUrl>
#include <algorithm>
#include <cmath>

namespace openamk {

namespace {

int scaleDelay(int baseMs, int speedPercent) {
    if (baseMs <= 0) return 0;
    const int sp = std::clamp(speedPercent, 10, 1000);
    return static_cast<int>(std::min<qint64>((qint64(baseMs) * 100 + sp / 2) / sp, INT_MAX));
}

QString formatNumber(double v) {
    if (std::abs(v) < 9e18 && std::abs(v - std::round(v)) < 1e-9) {
        return QString::number(static_cast<qint64>(std::llround(v)));
    }
    return QString::number(v, 'g', 12);
}

QString randomString(int len) {
    static const char kChars[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789";
    constexpr int kCount = static_cast<int>(sizeof(kChars) - 1);
    QString out;
    out.reserve(std::max(0, len));
    for (int i = 0; i < len; ++i) {
        const int idx = QRandomGenerator::global()->bounded(kCount);
        out.append(QLatin1Char(kChars[idx]));
    }
    return out;
}

struct JsonStep {
    QString key;
    int index = -1; // >= 0 for array element step
};

bool parseJsonPath(const QString& rawPath, QVector<JsonStep>& outSteps) {
    outSteps.clear();
    const QString path = rawPath.trimmed();
    if (path.isEmpty()) return false;
    qsizetype i = 0;
    while (i < path.size()) {
        if (path.at(i) == QLatin1Char('.')) { ++i; continue; }
        if (path.at(i) == QLatin1Char('[')) {
            const qsizetype close = path.indexOf(QLatin1Char(']'), i + 1);
            if (close < 0) return false;
            bool ok = false;
            const int idx = path.mid(i + 1, close - i - 1).trimmed().toInt(&ok);
            if (!ok || idx < 0 || idx > 1000000) return false;
            outSteps.append(JsonStep{{}, idx});
            i = close + 1;
        } else {
            qsizetype end = i;
            while (end < path.size() && path.at(end) != QLatin1Char('.') && path.at(end) != QLatin1Char('[')) ++end;
            const QString key = path.mid(i, end - i).trimmed();
            if (key.isEmpty()) return false;
            outSteps.append(JsonStep{key, -1});
            i = end;
        }
    }
    return !outSteps.isEmpty();
}

bool resolveJsonValue(const QJsonValue& root, const QVector<JsonStep>& steps, QJsonValue& out) {
    QJsonValue cur = root;
    for (const auto& s : steps) {
        if (s.index >= 0) {
            if (!cur.isArray()) return false;
            const QJsonArray arr = cur.toArray();
            if (s.index >= arr.size()) return false;
            cur = arr.at(s.index);
        } else {
            if (!cur.isObject()) return false;
            const QJsonObject obj = cur.toObject();
            if (!obj.contains(s.key)) return false;
            cur = obj.value(s.key);
        }
    }
    out = cur;
    return true;
}

QJsonValue assignJsonRecursive(const QJsonValue& current, const QVector<JsonStep>& steps, int depth,
                               const QJsonValue& newVal, bool& ok) {
    if (depth >= steps.size()) return newVal;
    const JsonStep& s = steps.at(depth);
    if (s.index >= 0) {
        if (s.index > 65536) { ok = false; return {}; }
        QJsonArray arr = current.isArray() ? current.toArray() : QJsonArray{};
        while (arr.size() <= s.index) arr.append(QJsonValue::Null);
        arr[s.index] = assignJsonRecursive(arr.at(s.index), steps, depth + 1, newVal, ok);
        return arr;
    }
    QJsonObject obj = current.isObject() ? current.toObject() : QJsonObject{};
    obj.insert(s.key, assignJsonRecursive(obj.value(s.key), steps, depth + 1, newVal, ok));
    return obj;
}

QJsonValue parseJsonScalarOrDoc(const QString& raw) {
    const QString t = raw.trimmed();
    if (t == QStringLiteral("true")) return true;
    if (t == QStringLiteral("false")) return false;
    if (t == QStringLiteral("null")) return QJsonValue::Null;
    if (!t.isEmpty()) {
        bool intOk = false;
        const qint64 i64 = t.toLongLong(&intOk);
        if (intOk) return QJsonValue(i64);
    }
    bool numOk = false;
    const double d = t.toDouble(&numOk);
    if (numOk && std::isfinite(d) && !t.isEmpty()) return d;
    if ((t.startsWith(QLatin1Char('{')) && t.endsWith(QLatin1Char('}'))) ||
        (t.startsWith(QLatin1Char('[')) && t.endsWith(QLatin1Char(']')))) {
        QJsonParseError err;
        const QJsonDocument doc = QJsonDocument::fromJson(t.toUtf8(), &err);
        if (err.error == QJsonParseError::NoError) {
            return doc.isArray() ? QJsonValue(doc.array()) : QJsonValue(doc.object());
        }
    }
    return raw;
}

QChar resolveDelimiterChar(const QString& delimSpec) {
    if (delimSpec.isEmpty()) return QLatin1Char(',');
    if (delimSpec == QStringLiteral("\\t") || delimSpec.compare(QStringLiteral("tab"), Qt::CaseInsensitive) == 0)
        return QLatin1Char('\t');
    return delimSpec.at(0);
}

QVector<QStringList> parseCsvTable(const QString& text, QChar delim) {
    QVector<QStringList> rows;
    if (text.isEmpty()) return rows;
    QStringList currentRow;
    QString cell;
    bool inQuotes = false;
    bool cellStarted = false;
    qsizetype i = (text.at(0) == QChar(0xFEFF)) ? 1 : 0;
    for (; i < text.size(); ++i) {
        const QChar c = text.at(i);
        if (inQuotes) {
            if (c == QLatin1Char('"')) {
                if (i + 1 < text.size() && text.at(i + 1) == QLatin1Char('"')) {
                    cell.append(QLatin1Char('"'));
                    ++i;
                } else {
                    inQuotes = false;
                }
            } else {
                cell.append(c);
            }
        } else {
            if (c == QLatin1Char('"') && cell.isEmpty() && !cellStarted) {
                inQuotes = true;
                cellStarted = true;
            } else if (c == delim) {
                currentRow.append(cell);
                cell.clear();
                cellStarted = false;
            } else if (c == QLatin1Char('\r') || c == QLatin1Char('\n')) {
                if (c == QLatin1Char('\r') && i + 1 < text.size() && text.at(i + 1) == QLatin1Char('\n')) ++i;
                currentRow.append(cell);
                cell.clear();
                cellStarted = false;
                rows.append(currentRow);
                currentRow.clear();
            } else {
                cell.append(c);
                cellStarted = true;
            }
        }
    }
    if (cellStarted || !cell.isEmpty() || !currentRow.isEmpty()) {
        currentRow.append(cell);
        rows.append(currentRow);
    }
    return rows;
}

QString serializeCsvTable(const QVector<QStringList>& rows, QChar delim) {
    QStringList lines;
    lines.reserve(rows.size());
    for (const auto& r : rows) {
        if (r.isEmpty() || (r.size() == 1 && r.first().isEmpty())) {
            lines.append(QStringLiteral("\"\""));
            continue;
        }
        QStringList encoded;
        encoded.reserve(r.size());
        for (const QString& cell : r) {
            if (cell.contains(delim) || cell.contains(QLatin1Char('"')) ||
                cell.contains(QLatin1Char('\n')) || cell.contains(QLatin1Char('\r'))) {
                QString esc = cell;
                esc.replace(QStringLiteral("\""), QStringLiteral("\"\""));
                encoded.append(QLatin1Char('"') + esc + QLatin1Char('"'));
            } else {
                encoded.append(cell);
            }
        }
        lines.append(encoded.join(delim));
    }
    return lines.join(QStringLiteral("\n"));
}

bool switchKey(QString& value, const QString& mode) {
    if (mode == "integer") {
        bool ok = false;
        const qlonglong number = value.toLongLong(&ok);
        if (!ok) return false;
        value = QString::number(number);
    } else if (mode == "folded") {
        value = value.toCaseFolded();
    }
    return true;
}

void secureWipeString(QString& s) {
    if (s.isEmpty()) return;
    secureZeroMemory(s.data(), static_cast<size_t>(s.size()) * sizeof(QChar));
    s.clear();
}

bool isStructuralControlFlowAction(ActionType t) {
    if (isIfAction(t)) return true;
    switch (t) {
        case ActionType::WhileLoop:
        case ActionType::ForLoop:
        case ActionType::ForEach:
        case ActionType::EndWhile:
        case ActionType::EndFor:
        case ActionType::EndIf:
        case ActionType::Else:
        case ActionType::Switch:
        case ActionType::Case:
        case ActionType::Default:
        case ActionType::EndSwitch:
        case ActionType::Try:
        case ActionType::Catch:
        case ActionType::EndTry:
        case ActionType::Goto:
        case ActionType::Label:
        case ActionType::ExitLoop:
        case ActionType::ContinueLoop:
            return true;
        default:
            return false;
    }
}

} // namespace

QString formatRemainingClock(qint64 remainingMs) {
    const qint64 totalSec = remainingMs <= 0 ? 0 : (remainingMs + 999) / 1000;
    const qint64 hrs = totalSec / 3600;
    const qint64 mins = (totalSec % 3600) / 60;
    const qint64 secs = totalSec % 60;
    if (hrs > 0) {
        return QStringLiteral("%1:%2:%3")
            .arg(hrs, 2, 10, QLatin1Char('0'))
            .arg(mins, 2, 10, QLatin1Char('0'))
            .arg(secs, 2, 10, QLatin1Char('0'));
    }
    return QStringLiteral("%1:%2")
        .arg(mins, 2, 10, QLatin1Char('0'))
        .arg(secs, 2, 10, QLatin1Char('0'));
}

ScriptEngine::ScriptEngine(PlatformBackend platform, QObject* parent)
    : QObject(parent), m_platform(std::move(platform)) {}

ScriptEngine::~ScriptEngine() {
    releaseInputs();
    clearSecrets();
}

void ScriptEngine::setPlatform(PlatformBackend platform) {
    if (m_busy) return;
    releaseInputs();
    m_platform = std::move(platform);
}

bool ScriptEngine::mouseButton(MouseButton button, bool down) {
    if (!m_platform.input) return false;
    if (down) {
        if (!m_platform.input->mouseDown(button)) return false;
        m_heldButtons.insert(button);
    } else {
        if (!m_platform.input->mouseUp(button)) return false;
        m_heldButtons.remove(button);
    }
    return true;
}

bool ScriptEngine::key(const QString& name, bool down) {
    const QString token = name.trimmed().toUpper();
    if (!m_platform.input || token.isEmpty()) return false;
    if (down) {
        if (!m_platform.input->keyDown(token)) return false;
        m_heldKeys.insert(token);
    } else {
        if (!m_platform.input->keyUp(token)) return false;
        m_heldKeys.remove(token);
    }
    return true;
}

void ScriptEngine::releaseInputs() {
    if (m_platform.input) {
        for (auto button : std::as_const(m_heldButtons)) m_platform.input->mouseUp(button);
        for (const auto& name : std::as_const(m_scanKeys)) m_platform.input->scanKey(name,false);
        for (const auto& name : std::as_const(m_heldKeys)) m_platform.input->keyUp(name);
        m_platform.input->releaseHeldInputs();
    }
    m_heldButtons.clear();
    m_heldKeys.clear();
    m_scanKeys.clear();
}

void ScriptEngine::setVariable(const QString& name, const QString& value) {
    m_vars.insert(name, value);
    if (m_subEngine) {
        m_subEngine->setVariable(name, value);
        return;
    }
    emit variablesChanged(m_vars);
}

qint64 ScriptEngine::activeTimeMs() const {
    // A synchronous child waits inside the caller's pause loop.
    if (m_caller) return m_caller->activeTimeMs();
    return (m_pauseStartMs >= 0 ? m_pauseStartMs : m_runTimer.elapsed()) - m_pausedMs;
}

qint64 ScriptEngine::elapsedActiveMs() const {
    return m_runTimer.isValid() ? std::max<qint64>(0, activeTimeMs()) : 0;
}

qint64 ScriptEngine::remainingTimeMs() const {
    const qint64 limit = m_options.repeatSeconds > 0
        ? qint64(m_options.repeatSeconds) * 1000
        : qint64(m_options.repeatMinutes) * 60000;
    if (limit <= 0) return -1;
    if (!m_runTimer.isValid()) return limit;
    return std::max<qint64>(0, limit - std::max<qint64>(0, activeTimeMs()));
}

int ScriptEngine::remainingIterations() const {
    if (m_options.repeatSeconds > 0 || m_options.repeatMinutes > 0) return -1;
    if (m_options.repeatCount <= 0) return -1;
    const int iter = std::max(1, m_iteration);
    return std::max(0, m_options.repeatCount - iter + 1);
}

void ScriptEngine::setState(EngineState st) {
    if (st == EngineState::Stopped || st == EngineState::Error || st == EngineState::Completed)
        releaseInputs();
    if (m_state != st) {
        if (st == EngineState::Paused) {
            ++m_pauseEpoch;
            m_pauseStartMs = m_runTimer.elapsed();
        } else if (m_pauseStartMs >= 0) {
            m_pausedMs += m_runTimer.elapsed() - m_pauseStartMs;
            m_pauseStartMs = -1;
        }
        m_state = st;
        emit stateChanged(st);
    }
}

void ScriptEngine::emitLog(const QString& msg) {
    if (m_options.logExecution) {
        emit logMessage(redactSecrets(msg));
    }
}

void ScriptEngine::rememberSecret(const QString& value) const {
    if (value.isEmpty() || m_secretValues.contains(value)) return;
    m_secretValues.append(value);
    std::sort(m_secretValues.begin(), m_secretValues.end(),
              [](const QString& a, const QString& b) { return a.size() > b.size(); });
}

void ScriptEngine::clearSecrets() {
    for (auto it = m_secretCache.begin(); it != m_secretCache.end(); ++it) {
        secureWipeString(it.value());
    }
    m_secretCache.clear();
    m_secretMissing.clear();
    for (QString& val : m_secretValues) {
        secureWipeString(val);
    }
    m_secretValues.clear();
}

void ScriptEngine::mergeSecretsFrom(const ScriptEngine& other) {
    for (auto it = other.m_secretCache.cbegin(); it != other.m_secretCache.cend(); ++it) {
        if (!m_secretCache.contains(it.key())) {
            m_secretCache.insert(it.key(), it.value());
        }
    }
    for (const QString& val : other.m_secretValues) {
        rememberSecret(val);
    }
}

QString ScriptEngine::redactSecrets(const QString& text) const {
    if (text.isEmpty() || m_secretValues.isEmpty()) return text;
    QString out = text;
    for (const QString& secret : m_secretValues) {
        if (secret.isEmpty()) continue;
        out.replace(secret, QStringLiteral("***"));
        const QString pct = QString::fromLatin1(QUrl::toPercentEncoding(secret));
        if (!pct.isEmpty() && pct != secret) {
            out.replace(pct, QStringLiteral("***"));
        }
    }
    return out;
}

void ScriptEngine::stop() {
    m_stopRequested.store(true);
    m_pauseRequested.store(false);
    if (m_subEngine) m_subEngine->stop();
    setState(EngineState::Stopped);
    if (!m_busy) clearSecrets();
}

void ScriptEngine::setPaused(bool paused) {
    if (m_state != EngineState::Running && m_state != EngineState::Stepping && m_state != EngineState::Paused)
        return;
    m_pauseRequested.store(paused);
    if (paused) {
        setState(EngineState::Paused);
    } else {
        setState(EngineState::Running);
    }
    if (m_subEngine) {
        m_subEngine->setPaused(paused);
    }
}

double ScriptEngine::toDoubleOrZero(const QString& val) const {
    bool ok = false;
    const double d = val.trimmed().toDouble(&ok);
    return ok && std::isfinite(d) ? d : 0.0;
}

QString ScriptEngine::expandVariables(const QString& input) const {
    if (!input.contains(QLatin1Char('$')) && !input.contains(QLatin1Char('%'))) {
        return input;
    }
    // Dynamic values are resolved lazily so a call that does not reference a
    // particular token never touches the corresponding platform backend.
    QDateTime now;
    bool nowLoaded = false;
    QPoint cursor;
    bool cursorLoaded = false;
    QRect screenGeom;
    bool screenLoaded = false;
    QString activeWindow;
    bool activeWindowLoaded = false;
    auto builtin = [&](const QString& name, QString& value) -> bool {
        auto timestamp = [&]() -> const QDateTime& {
            if (!nowLoaded) { now = QDateTime::currentDateTime(); nowLoaded = true; }
            return now;
        };
        if (name == QLatin1String("DATE")) { value = timestamp().toString(QStringLiteral("yyyy-MM-dd")); return true; }
        if (name == QLatin1String("TIME")) { value = timestamp().toString(QStringLiteral("HH:mm:ss")); return true; }
        if (name == QLatin1String("DATETIME")) { value = timestamp().toString(Qt::ISODate); return true; }
        if (name == QLatin1String("TIMESTAMP_MS")) { value = QString::number(timestamp().toMSecsSinceEpoch()); return true; }
        if (name == QLatin1String("ITERATION")) { value = QString::number(m_iteration); return true; }
        if (name == QLatin1String("CURSOR_X") || name == QLatin1String("CURSOR_Y")) {
            if (!m_platform.input) return false;
            if (!cursorLoaded) { cursor = m_platform.input->cursorPos(); cursorLoaded = true; }
            value = QString::number(name == QLatin1String("CURSOR_X") ? cursor.x() : cursor.y());
            return true;
        }
        if (name == QLatin1String("SCREEN_W") || name == QLatin1String("SCREEN_H")) {
            if (!m_platform.screen) return false;
            if (!screenLoaded) { screenGeom = m_platform.screen->virtualScreenGeometry(); screenLoaded = true; }
            value = QString::number(name == QLatin1String("SCREEN_W") ? screenGeom.width() : screenGeom.height());
            return true;
        }
        if (name == QLatin1String("ACTIVE_WINDOW")) {
            if (!m_platform.windows) return false;
            if (!activeWindowLoaded) { activeWindow = m_platform.windows->foregroundWindowTitle(); activeWindowLoaded = true; }
            value = activeWindow;
            return true;
        }
        return false;
    };
    const auto isNameChar = [](QChar c) { return c.isLetterOrNumber() || c == QLatin1Char('_'); };
    // Single left-to-right pass: substituted values are appended verbatim and
    // never rescanned, so untrusted data cannot inject %name% or ${= ...}.
    const auto expand = [&](auto&& self, const QString& text, int depth) -> QString {
        QString out;
        out.reserve(text.size());
        const qsizetype n = text.size();
        qsizetype i = 0;
        while (i < n) {
            const QChar ch = text.at(i);
            if (ch == QLatin1Char('$') && i + 1 < n && text.at(i + 1) == QLatin1Char('{')) {
                if (i + 2 < n && text.at(i + 2) == QLatin1Char('=')) {
                    // Find the outer closing brace, allowing ${name} tokens in
                    // the expression body (e.g. ${= ${a} + ${b} * 10 }).
                    qsizetype close = i + 3;
                    int braces = 1;
                    while (close < n) {
                        if (text.at(close) == QLatin1Char('{')) ++braces;
                        else if (text.at(close) == QLatin1Char('}') && --braces == 0) break;
                        ++close;
                    }
                    if (close < n && depth < 32) {
                        const QString body = text.mid(i + 3, close - i - 3);
                        const QString expanded = self(self, body, depth + 1);
                        if (auto val = ExpressionEvaluator::evaluate(expanded)) {
                            out += ExpressionEvaluator::formatNumber(*val);
                        } else {
                            out += QStringLiteral("${=");
                            out += redactSecrets(expanded);
                            out += QLatin1Char('}');
                        }
                        i = close + 1;
                        continue;
                    }
                } else if (text.mid(i + 2, 7) == QLatin1String("SECRET:")) {
                    qsizetype end = i + 9;
                    while (end < n) {
                        const QChar sc = text.at(end);
                        if (sc.isLetterOrNumber() || sc == QLatin1Char('_') || sc == QLatin1Char('-') || sc == QLatin1Char('.')) {
                            ++end;
                        } else {
                            break;
                        }
                    }
                    if (end > i + 9 && end < n && text.at(end) == QLatin1Char('}')) {
                        const QString secretName = text.mid(i + 9, end - (i + 9));
                        if (m_platform.isDryRun) {
                            const QString mockKey = QStringLiteral("secret://") + secretName;
                            if (m_mockFiles.contains(mockKey)) {
                                const QString mockVal = m_mockFiles.value(mockKey);
                                rememberSecret(mockVal);
                                out += mockVal;
                            } else {
                                out += QStringLiteral("<dry-secret:%1>").arg(secretName);
                            }
                            i = end + 1;
                            continue;
                        }
                        const auto cached = m_secretCache.constFind(secretName);
                        if (cached != m_secretCache.constEnd()) {
                            out += cached.value();
                            i = end + 1;
                            continue;
                        }
                        if (!m_secretMissing.contains(secretName)) {
                            if (auto val = SecretsStore::get(secretName)) {
                                m_secretCache.insert(secretName, *val);
                                rememberSecret(*val);
                                out += *val;
                                i = end + 1;
                                continue;
                            }
                            m_secretMissing.insert(secretName);
                        }
                        out += text.mid(i, end + 1 - i);
                        i = end + 1;
                        continue;
                    }
                } else {
                    qsizetype end = i + 2;
                    while (end < n && isNameChar(text.at(end))) ++end;
                    if (end > i + 2 && end < n && text.at(end) == QLatin1Char('}')) {
                        const QString name = text.mid(i + 2, end - i - 2);
                        QString value;
                        if (builtin(name, value)) {
                            out += value;
                            i = end + 1;
                            continue;
                        }
                        const auto it = m_vars.constFind(name);
                        if (it != m_vars.constEnd()) {
                            out += it.value();
                            i = end + 1;
                            continue;
                        }
                        out += text.mid(i, end + 1 - i);
                        i = end + 1;
                        continue;
                    }
                }
            } else if (ch == QLatin1Char('%')) {
                qsizetype end = i + 1;
                while (end < n && isNameChar(text.at(end))) ++end;
                if (end > i + 1 && end < n && text.at(end) == QLatin1Char('%')) {
                    const QString name = text.mid(i + 1, end - i - 1);
                    const auto it = m_vars.constFind(name);
                    if (it != m_vars.constEnd()) {
                        out += it.value();
                        i = end + 1;
                        continue;
                    }
                }
            }
            out += ch;
            ++i;
        }
        return out;
    };
    return expand(expand, input, 0);
}

bool ScriptEngine::playbackExpired() const {
    const qint64 limit = m_options.repeatSeconds > 0
        ? qint64(m_options.repeatSeconds)*1000 : qint64(m_options.repeatMinutes)*60000;
    // Paused time must not count against the playback time limit.
    return limit > 0 && m_runTimer.isValid() && activeTimeMs() >= limit;
}

bool ScriptEngine::serviceEvents() {
    // The interactive engine and native hotkey service run on the GUI thread.
    // Yield frequently during long waits, even when playback is paused.
    do {
        if (m_caller) {
            if (!m_caller->serviceEvents()) { stop(); return false; }
        } else {
            if (m_platform.hotkeys) m_platform.hotkeys->poll();
            QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
        }
        if (m_stopRequested.load()) return false;
        if (playbackExpired()) {
            setState(EngineState::Completed);
            return false;
        }
        if (!m_pauseRequested.load()) return true;
        QThread::msleep(10);
    } while (true);
}

bool ScriptEngine::waitScaled(int baseMs) {
    int ms = scaleDelay(baseMs, m_options.speedPercent);
    if (!m_platform.isDryRun && m_options.delayJitterPercent > 0 && ms > 10) {
        const int pct = std::clamp(m_options.delayJitterPercent, 0, 80);
        const double factor = 1.0 + (QRandomGenerator::global()->generateDouble() * 2.0 - 1.0) * (pct / 100.0);
        ms = std::max(1, int(std::lround(ms * factor)));
    }
    return waitInterval(ms);
}

QPoint ScriptEngine::applyClickJitter(QPoint pt, const QRect& clampRect) const {
    const int r = std::clamp(m_options.clickJitterPx, 0, 50);
    if (r <= 0) return pt;
    const int jx = QRandomGenerator::global()->bounded(-r, r + 1);
    const int jy = QRandomGenerator::global()->bounded(-r, r + 1);
    QPoint out(pt.x() + jx, pt.y() + jy);
    if (!clampRect.isEmpty()) {
        out.setX(std::clamp(out.x(), clampRect.left(), clampRect.right()));
        out.setY(std::clamp(out.y(), clampRect.top(), clampRect.bottom()));
    }
    return out;
}

bool ScriptEngine::moveMouseHumanized(QPoint target, int durationMs) {
    if (!m_platform.input) return false;
    if (m_platform.isDryRun || !m_options.humanizeMouse) {
        return m_platform.input->moveMouse(target.x(), target.y());
    }
    const QPoint from = m_platform.input->cursorPos();
    const double dx = double(target.x() - from.x());
    const double dy = double(target.y() - from.y());
    const double dist = std::hypot(dx, dy);
    if (dist < 3.0) {
        return m_platform.input->moveMouse(target.x(), target.y());
    }
    const int dur = durationMs > 0
        ? std::clamp(durationMs, 10, 60000)
        : std::clamp(int(std::lround(110.0 + dist * 0.28)), 90, 650);
    const int steps = std::clamp(dur / 10, 6, 200);
    const int stepDelay = std::max(1, dur / steps);

    // Perpendicular unit vector for natural lateral Bézier curvature
    const double nx = -dy / dist;
    const double ny = dx / dist;
    const double maxSpread = std::min(dist * 0.18, 65.0);
    const auto randSpread = [&] {
        return (QRandomGenerator::global()->generateDouble() * 2.0 - 1.0) * maxSpread;
    };
    const double s1 = randSpread();
    const double s2 = randSpread();
    const QPointF p0(from);
    const QPointF p3(target);
    const QPointF p1(from.x() + dx * 0.30 + nx * s1, from.y() + dy * 0.30 + ny * s1);
    const QPointF p2(from.x() + dx * 0.72 + nx * s2, from.y() + dy * 0.72 + ny * s2);

    for (int s = 1; s <= steps; ++s) {
        const double t = double(s) / double(steps);
        const double u = t * t * (3.0 - 2.0 * t); // smoothstep ease-in-out
        const double omt = 1.0 - u;
        double bx = omt * omt * omt * p0.x() + 3.0 * omt * omt * u * p1.x()
                  + 3.0 * omt * u * u * p2.x() + u * u * u * p3.x();
        double by = omt * omt * omt * p0.y() + 3.0 * omt * omt * u * p1.y()
                  + 3.0 * omt * u * u * p2.y() + u * u * u * p3.y();
        if (s < steps) {
            bx += (QRandomGenerator::global()->generateDouble() - 0.5) * 1.4;
            by += (QRandomGenerator::global()->generateDouble() - 0.5) * 1.4;
        }
        if (!m_platform.input->moveMouse(int(std::lround(bx)), int(std::lround(by)))) return false;
        if (s < steps && !waitScaled(stepDelay)) return false;
    }
    return true;
}

QRect ScriptEngine::resolveCaptureBounds(const Action& act, QString* errorOut) const {
    if (!m_platform.screen) {
        if (errorOut) *errorOut = QStringLiteral("No screen backend");
        return {};
    }
    const QRect full = m_platform.screen->virtualScreenGeometry();
    const auto& p = act.params;
    const int rx = p.value(QStringLiteral("roiX"), 0).toInt();
    const int ry = p.value(QStringLiteral("roiY"), 0).toInt();
    const int rw = p.value(QStringLiteral("roiW"), 0).toInt();
    const int rh = p.value(QStringLiteral("roiH"), 0).toInt();
    const bool hasRoi = (rw > 0 && rh > 0);
    const QString winTitle = expandVariables(p.value(QStringLiteral("windowTitle")).toString()).trimmed();
    if (!winTitle.isEmpty() && m_platform.windows) {
        const uint64_t hwnd = windowTarget(act, winTitle);
        QRect winGeom;
        if (hwnd != 0) {
            for (const auto& w : m_platform.windows->listWindows()) {
                if (w.handle == hwnd) { winGeom = w.geometry; break; }
            }
        }
        if (winGeom.isEmpty()) {
            if (errorOut) *errorOut = QStringLiteral("Target window not found: %1").arg(winTitle);
            return {};
        }
        const QRect clippedWin = winGeom.intersected(full);
        if (!hasRoi) return clippedWin;
        return QRect(winGeom.left() + rx, winGeom.top() + ry, rw, rh).intersected(clippedWin);
    }
    return hasRoi ? QRect(rx, ry, rw, rh).intersected(full) : full;
}

bool ScriptEngine::tryCatchFailure(const QString& errText) {
    if (m_tryStack.isEmpty()) return false;
    releaseInputs();
    m_lastError = redactSecrets(errText);
    const TryFrame tf = m_tryStack.takeLast();
    if (m_loopStack.size() > tf.loopDepth) {
        m_loopStack.resize(tf.loopDepth);
    }
    if (tf.catchIndex >= 0 && tf.catchIndex < m_script.actions.size()) {
        const QString errVar = m_script.actions.at(tf.catchIndex).params.value(QStringLiteral("var"), QStringLiteral("lastError")).toString().trimmed();
        if (!errVar.isEmpty()) setVariable(errVar, m_lastError);
        emitLog(QStringLiteral("[CATCH] Caught error -> %1").arg(m_lastError));
        m_pc = tf.catchIndex + 1;
    } else {
        emitLog(QStringLiteral("[TRY] Ignored error -> %1").arg(m_lastError));
        m_pc = tf.endIndex + 1;
    }
    return true;
}

bool ScriptEngine::waitInterval(int ms) {
    if (m_platform.isDryRun) ms = std::min(ms, 2);
    while (ms > 0) {
        if (!serviceEvents()) return false;
        const int slice = std::min(ms, 10);
        QElapsedTimer slept;
        slept.start();
        QThread::msleep(static_cast<unsigned long>(slice));
        ms -= int(std::clamp<qint64>(slept.elapsed(), 1, ms));
    }
    return serviceEvents();
}

bool ScriptEngine::buildJumpMaps(QString* errorOut) {
    m_ifToElse.clear();
    m_ifToEndIf.clear();
    m_elseToEndIf.clear();
    m_switchBranches.clear();
    m_switchEnd.clear();
    m_forToEndFor.clear();
    m_endForToFor.clear();
    m_tryToCatch.clear();
    m_tryToEndTry.clear();
    m_catchToEndTry.clear();
    m_labels.clear();

    QVector<int> ifStack;
    QVector<int> elseStack;
    QVector<int> tryStack;
    QVector<int> catchStack;
    struct OpenLoop { int index; bool isWhile; };
    QVector<OpenLoop> forStack;
    struct OpenSwitch {
        int index;
        QString mode;
        bool hasDefault = false;
        QSet<QString> literals;
    };
    QVector<OpenSwitch> switches;

    const int n = int(m_script.actions.size());
    m_parentLoop.fill(-1, n);
    for (int i = 0; i < n; ++i) {
        const Action& act = m_script.actions.at(i);
        m_parentLoop[i] = forStack.isEmpty() ? -1 : forStack.last().index;
        const int switchIndex = switches.isEmpty() ? -1 : switches.last().index;
        const int inner = std::max({switchIndex,
                                    ifStack.isEmpty() ? -1 : ifStack.last(),
                                    tryStack.isEmpty() ? -1 : tryStack.last(),
                                    forStack.isEmpty() ? -1 : forStack.last().index});
        // Even a disabled CASE ends the preceding branch. Its own body must
        // never be executed as a continuation of that preceding branch.
        if (!act.enabled && !(isSwitchBranch(act.type) && switchIndex >= 0 && inner == switchIndex)) continue;
        if (switchIndex >= 0 && inner == switchIndex && m_switchBranches.value(switchIndex).isEmpty() &&
            !isSwitchBranch(act.type) && act.type != ActionType::EndSwitch && act.type != ActionType::Comment) {
            if (errorOut) *errorOut = QStringLiteral("Expected CASE or DEFAULT at step %1").arg(i + 1);
            return false;
        }
        if (act.type == ActionType::ContinueLoop || act.type == ActionType::ExitLoop) {
            if (forStack.isEmpty()) {
                if (errorOut) *errorOut = QStringLiteral("Loop action outside FOR/WHILE at step %1").arg(i + 1);
                return false;
            }
        }
        switch (act.type) {
            case ActionType::IfVariableEquals:
            case ActionType::IfVariableNotEquals:
            case ActionType::IfVariableGreater:
            case ActionType::IfVariableLess:
            case ActionType::IfFileExists:
            case ActionType::IfWindowExists:
            case ActionType::IfPictureExists:
            case ActionType::IfStringContains:
            case ActionType::IfPixelColor:
            case ActionType::IfTextOnScreen:
                ifStack.append(i);
                elseStack.append(-1);
                break;
            case ActionType::Try:
                tryStack.append(i);
                catchStack.append(-1);
                break;
            case ActionType::Catch:
                if (tryStack.isEmpty() || inner != tryStack.last()) {
                    if (errorOut) *errorOut = QStringLiteral("CATCH without matching TRY at step %1").arg(i + 1);
                    return false;
                }
                if (catchStack.last() != -1) {
                    if (errorOut) *errorOut = QStringLiteral("Duplicate CATCH at step %1").arg(i + 1);
                    return false;
                }
                m_tryToCatch.insert(tryStack.last(), i);
                catchStack.last() = i;
                break;
            case ActionType::EndTry: {
                if (tryStack.isEmpty() || inner != tryStack.last()) {
                    if (errorOut) *errorOut = QStringLiteral("END TRY without matching TRY at step %1").arg(i + 1);
                    return false;
                }
                const int tryIdx = tryStack.takeLast();
                const int catchIdx = catchStack.takeLast();
                m_tryToEndTry.insert(tryIdx, i);
                if (catchIdx >= 0) m_catchToEndTry.insert(catchIdx, i);
                break;
            }
            case ActionType::Else:
                if (ifStack.isEmpty() || inner != ifStack.last()) {
                    if (errorOut) *errorOut = QStringLiteral("ELSE without matching IF at step %1").arg(i + 1);
                    return false;
                }
                if (elseStack.last() != -1) {
                    if (errorOut) *errorOut = QStringLiteral("Duplicate ELSE at step %1").arg(i + 1);
                    return false;
                }
                m_ifToElse.insert(ifStack.last(), i);
                elseStack.last() = i;
                break;
            case ActionType::EndIf: {
                if (ifStack.isEmpty() || inner != ifStack.last()) {
                    if (errorOut) *errorOut = QStringLiteral("END IF without matching IF at step %1").arg(i + 1);
                    return false;
                }
                const int ifIdx = ifStack.takeLast();
                const int elseIdx = elseStack.takeLast();
                m_ifToEndIf.insert(ifIdx, i);
                if (elseIdx >= 0) m_elseToEndIf.insert(elseIdx, i);
                break;
            }
            case ActionType::Switch: {
                const auto mode = act.params.value("comparison", "text").toString();
                if (!act.params.contains("value") || (mode != "integer" && mode != "text" && mode != "folded")) {
                    if (errorOut) *errorOut = QStringLiteral("Invalid SWITCH expression or mode at step %1").arg(i + 1);
                    return false;
                }
                switches.append(OpenSwitch{i, mode, false, {}});
                break;
            }
            case ActionType::Case:
            case ActionType::Default: {
                if (switchIndex < 0 || inner != switchIndex) {
                    if (errorOut) *errorOut = QStringLiteral("CASE or DEFAULT outside SWITCH at step %1").arg(i + 1);
                    return false;
                }
                auto& open = switches.last();
                m_switchBranches[switchIndex].append(i);
                if (!act.enabled) break;
                if (open.hasDefault) {
                    if (errorOut) *errorOut = QStringLiteral("DEFAULT must be the last branch at step %1").arg(i + 1);
                    return false;
                }
                if (act.type == ActionType::Default) {
                    open.hasDefault = true;
                    break;
                }
                QString key = act.params.value("value").toString();
                if (!act.params.contains("value")) {
                    if (errorOut) *errorOut = QStringLiteral("Missing CASE value at step %1").arg(i + 1);
                    return false;
                }
                if (!key.contains("${") && !key.contains('%')) {
                    if (!switchKey(key, open.mode) || open.literals.contains(key)) {
                        if (errorOut) *errorOut = QStringLiteral("Invalid or duplicate CASE value at step %1").arg(i + 1);
                        return false;
                    }
                    open.literals.insert(key);
                }
                break;
            }
            case ActionType::EndSwitch: {
                if (switchIndex < 0 || inner != switchIndex) {
                    if (errorOut) *errorOut = QStringLiteral("END SWITCH without matching SWITCH at step %1").arg(i + 1);
                    return false;
                }
                const auto branches = m_switchBranches.value(switchIndex);
                if (branches.isEmpty()) {
                    if (errorOut) *errorOut = QStringLiteral("SWITCH has no branches at step %1").arg(switchIndex + 1);
                    return false;
                }
                m_switchEnd.insert(switchIndex, i);
                for (int branch : branches) m_switchEnd.insert(branch, i);
                switches.removeLast();
                break;
            }
            case ActionType::ForEach:
            case ActionType::ForLoop:
                forStack.append({i, false});
                break;
            case ActionType::EndFor: {
                if (forStack.isEmpty() || forStack.last().isWhile || inner != forStack.last().index) {
                    if (errorOut) *errorOut = QStringLiteral("END FOR without matching FOR at step %1").arg(i + 1);
                    return false;
                }
                const int fIdx = forStack.takeLast().index;
                m_forToEndFor.insert(fIdx, i);
                m_endForToFor.insert(i, fIdx);
                break;
            }
            case ActionType::WhileLoop:
                forStack.append({i, true});
                break;
            case ActionType::EndWhile: {
                if (forStack.isEmpty() || !forStack.last().isWhile || inner != forStack.last().index) {
                    if (errorOut) *errorOut = QStringLiteral("END WHILE without matching WHILE at step %1").arg(i + 1);
                    return false;
                }
                const int wIdx = forStack.takeLast().index;
                m_forToEndFor.insert(wIdx, i);
                m_endForToFor.insert(i, wIdx);
                break;
            }
            case ActionType::Label: {
                const QString lbl = act.params.value(QStringLiteral("name")).toString().trimmed();
                if (lbl.isEmpty() || m_labels.contains(lbl)) {
                    if (errorOut) *errorOut = QStringLiteral("Missing or duplicate label at step %1").arg(i + 1);
                    return false;
                }
                m_labels.insert(lbl, i);
                break;
            }
            default:
                break;
        }
    }

    if (!switches.isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("Unclosed SWITCH at step %1").arg(switches.last().index + 1);
        return false;
    }
    if (!ifStack.isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("Unclosed IF block at step %1").arg(ifStack.last() + 1);
        return false;
    }
    if (!tryStack.isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("Unclosed TRY block at step %1").arg(tryStack.last() + 1);
        return false;
    }
    if (!forStack.isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("Unclosed %1 loop at step %2")
                                      .arg(forStack.last().isWhile ? QStringLiteral("WHILE") : QStringLiteral("FOR"))
                                      .arg(forStack.last().index + 1);
        return false;
    }
    return true;
}

void ScriptEngine::prepare(const Script& script, const PlayOptions& options, bool debugMode, int startIndex) {
    if (m_busy) return;
    QScopedValueRollback guard(m_busy, true);
    releaseInputs();
    if (!m_preserveStateOnPrepare) {
        clearSecrets();
        m_mockFiles.clear();
        m_mockClipboard.clear();
        m_data.reset();
        m_lastBmpRegion={};
        m_vars.clear();
        m_arrays.clear();
    }
    m_breakpointPc = -1;
    m_script = script;
    m_options = options;
    if (m_options.repeatMode == 2 && m_options.repeatCount == 1 &&
        (m_options.repeatSeconds > 0 || m_options.repeatMinutes > 0)) {
        m_options.repeatCount = 0;
    }
    m_subEngine.reset();
    m_subReturnVar.clear();
    m_subScriptName.clear();
    m_subCallPc = -1;
    m_debugMode = debugMode;
    m_pc = 0;
    m_startPc = 0;
    m_iteration = 1;
    m_returnValue.clear();
    m_stepsExecuted = 0;
    m_lastError.clear();
    m_loopStack.clear();
    m_tryStack.clear();
    m_stopRequested.store(false);
    m_pauseRequested.store(false);
    m_pauseStartMs = -1;
    m_pausedMs = 0;
    m_runTimer.start();

    QString mapErr;
    if (options.repeatCount < 0 || options.repeatMinutes < 0 || options.repeatSeconds < 0 ||
        options.speedPercent < 10 || options.speedPercent > 1000)
        mapErr = QStringLiteral("Invalid playback options");
    if (!mapErr.isEmpty() || !buildJumpMaps(&mapErr)) {
        m_lastError = mapErr;
        setState(EngineState::Error);
        emitLog(QStringLiteral("[ERROR] %1").arg(mapErr));
        return;
    }
    if (startIndex < 0 || (!m_script.actions.isEmpty() && startIndex >= m_script.actions.size()) ||
        (m_script.actions.isEmpty() && startIndex > 0)) {
        m_lastError = QStringLiteral("Invalid start step index");
        setState(EngineState::Error);
        emitLog(QStringLiteral("[ERROR] %1").arg(m_lastError));
        return;
    }
    if (startIndex > 0 && m_parentLoop.value(startIndex, -1) >= 0) {
        m_lastError = QStringLiteral("Cannot start execution inside a FOR/WHILE loop");
        setState(EngineState::Error);
        emitLog(QStringLiteral("[ERROR] %1").arg(m_lastError));
        return;
    }
    m_startPc = startIndex;
    m_pc = startIndex;
    if (std::none_of(m_script.actions.cbegin() + m_startPc, m_script.actions.cend(), [](const Action& action) {
            return action.enabled;
        })) {
        setState(EngineState::Completed);
        return;
    }
    setState(debugMode ? EngineState::Stepping : EngineState::Running);
    emit variablesChanged(m_vars);
}

bool ScriptEngine::evaluateComparison(const QString& lhs, const QString& op, const QString& rhs,
                                      bool caseSensitive, bool& outResult, QString* errorDetail) const {
    const Qt::CaseSensitivity cs = caseSensitive ? Qt::CaseSensitive : Qt::CaseInsensitive;
    if (op == QStringLiteral("==")) { outResult = (lhs.compare(rhs, cs) == 0); return true; }
    if (op == QStringLiteral("!=")) { outResult = (lhs.compare(rhs, cs) != 0); return true; }
    if (op == QStringLiteral("contains")) { outResult = lhs.contains(rhs, cs); return true; }
    if (op == QStringLiteral("not_contains")) { outResult = !lhs.contains(rhs, cs); return true; }
    if (op == QStringLiteral("regex")) {
        QRegularExpression re(rhs, caseSensitive ? QRegularExpression::NoPatternOption : QRegularExpression::CaseInsensitiveOption);
        if (!re.isValid()) {
            if (errorDetail) *errorDetail = QStringLiteral("Invalid regex: %1").arg(re.errorString());
            return false;
        }
        outResult = re.match(lhs).hasMatch();
        return true;
    }
    const double l = toDoubleOrZero(lhs);
    const double r = toDoubleOrZero(rhs);
    if (op == QStringLiteral(">"))  { outResult = (l > r); return true; }
    if (op == QStringLiteral(">=")) { outResult = (l >= r); return true; }
    if (op == QStringLiteral("<"))  { outResult = (l < r); return true; }
    if (op == QStringLiteral("<=")) { outResult = (l <= r); return true; }
    if (errorDetail) *errorDetail = QStringLiteral("Unknown comparison operator '%1'").arg(op);
    return false;
}

uint64_t ScriptEngine::windowTarget(const Action& act,const QString& title) const {
    if(!m_platform.windows || title.trimmed().isEmpty())return 0;
    if(!act.params.value("exactTitle").toBool() && !title.contains('*') && !title.contains('?'))
        return m_platform.windows->findWindowByTitle(title);
    QString pattern=QRegularExpression::escape(title);
    pattern.replace("\\*",".*").replace("\\?",".");
    QRegularExpression re(QRegularExpression::anchoredPattern(pattern),QRegularExpression::CaseInsensitiveOption);
    for(const auto& w:m_platform.windows->listWindows())if(w.visible && re.match(w.title).hasMatch())return w.handle;
    return 0;
}
bool ScriptEngine::waitWindow(const Action& act,bool& matched,QString* error){
    const auto& p=act.params;
    const auto title=expandVariables(p.value("title").toString());
    bool valid=false;
    const int limit=expandVariables(p.value("timeoutMs",act.type==ActionType::IfWindowExists?0:5000).toString()).toInt(&valid);
    const bool untilGone=p.value("disappear").toBool(),unlimited=p.value("neverTimeout").toBool();
    matched=false;
    if(!m_platform.windows || title.trimmed().isEmpty() || (!unlimited && (!valid || limit<0))){
        if(error)*error="Invalid window or timeout";
        return false;
    }
    const auto start=activeTimeMs();
    do{
        auto h=windowTarget(act,title);
        if((h!=0)!=untilGone){
            if(h && p.value("activate").toBool() && !m_platform.windows->activateWindow(h)){
                if(error)*error="Unable to activate target window";
                return false;
            }
            matched=true;return true;
        }
        auto elapsed=activeTimeMs()-start;
        if(m_platform.isDryRun || (!unlimited && elapsed>=limit))break;
        if(!waitInterval(unlimited?80:int(qMin<qint64>(80,limit-elapsed))))return false;
    }while(true);
    if(act.type==ActionType::IfWindowExists)return true;
    if(error)*error=QString("Window timeout: %1").arg(title);
    return false;
}

bool ScriptEngine::evaluateCondition(const Action& act, bool& outResult, QString* errorDetail) {
    outResult = false;
    auto strParam = [this, &act](const char* k) {
        return expandVariables(act.params.value(QString::fromLatin1(k)).toString());
    };

    switch (act.type) {
        case ActionType::IfVariableEquals:
            outResult = (m_vars.value(act.params.value("var").toString()) == strParam("value"));
            return true;
        case ActionType::IfVariableNotEquals:
            outResult = (m_vars.value(act.params.value("var").toString()) != strParam("value"));
            return true;
        case ActionType::IfVariableGreater:
            outResult = toDoubleOrZero(m_vars.value(act.params.value("var").toString())) > toDoubleOrZero(strParam("value"));
            return true;
        case ActionType::IfVariableLess:
            outResult = toDoubleOrZero(m_vars.value(act.params.value("var").toString())) < toDoubleOrZero(strParam("value"));
            return true;
        case ActionType::IfFileExists:
            outResult = m_platform.isDryRun ? m_mockFiles.contains(strParam("path")) : QFileInfo::exists(strParam("path"));
            return true;
        case ActionType::IfWindowExists:
            return waitWindow(act,outResult,errorDetail);
        case ActionType::IfPictureExists: {
            QString detail;
            bool found = false;
            if (!executeSearchPicture(act, act.params.value("conditionClick").toBool(), found, detail)) {
                if (errorDetail) *errorDetail = detail;
                return false;
            }
            if (found && errorDetail && !detail.isEmpty()) *errorDetail = detail;
            outResult = found;
            return true;
        }
        case ActionType::IfStringContains: {
            const QString text = strParam("value");
            const QString search = strParam("search");
            const bool useRegex = act.params.value("useRegex", false).toBool();
            const bool caseSens = act.params.value("caseSensitive", true).toBool();
            return evaluateComparison(text, useRegex ? QStringLiteral("regex") : QStringLiteral("contains"),
                                      search, caseSens, outResult, errorDetail);
        }
        case ActionType::IfPixelColor: {
            if (!m_platform.screen) return false;
            bool xOk = false, yOk = false;
            const int px = strParam("x").toInt(&xOk);
            const int py = strParam("y").toInt(&yOk);
            const QColor target(strParam("color"));
            if (!xOk || !yOk || !target.isValid()) {
                if (errorDetail) *errorDetail = QStringLiteral("Invalid pixel coordinates or color");
                return false;
            }
            const QImage sample = m_platform.screen->capture(QRect(px, py, 1, 1));
            if (sample.isNull()) return false;
            const int tol = act.params.value("colorTolerance", 10).toInt();
            outResult = VisionEngine::matchColor(sample.pixelColor(0, 0), target, tol);
            return true;
        }
        case ActionType::IfTextOnScreen: {
            QString detail;
            const bool ok = executeOcrAction(act, outResult, detail);
            if (!ok && errorDetail) *errorDetail = detail;
            else if (ok && outResult && errorDetail && !detail.isEmpty()) *errorDetail = detail;
            return ok;
        }
        default:
            return false;
    }
}

bool ScriptEngine::executeSearchPicture(const Action& act, bool clickIfFound, bool& outFound, QString& outDetail) {
    outFound = false;
    const auto& p = act.params;
    const auto query = TargetQuery::fromParams(p);
    const auto imageId = p.value("imageId").toString();
    const auto image = VisionEngine::decodePng(m_script.embeddedImages.value(imageId));
    if (image.isNull() || !m_platform.screen) {
        outDetail = QStringLiteral("Missing screen or template '%1'").arg(imageId);
        return false;
    }
    const auto mode = p.value("neighborMode").toString();
    if (!mode.isEmpty() && mode != "none" && mode != "required" && mode != "excluded") {
        outDetail = QStringLiteral("Invalid neighbor mode");
        return false;
    }
    QImage marker;
    if (query.neighbor != TargetQuery::Neighbor::None) {
        marker = VisionEngine::decodePng(m_script.embeddedImages.value(p.value("neighborImageId").toString()));
        if (!query.acceptsMarker(marker)) {
            outDetail = QStringLiteral("Missing or fully masked neighbor template");
            return false;
        }
    }

    const bool condition = act.type == ActionType::IfPictureExists;
    const bool waitDisappear = p.value("disappear").toBool();
    const bool allowClick = !waitDisappear && clickIfFound && (!condition || p.value("conditionClick").toBool());
    const int trackMs = (condition || waitDisappear) ? 0 : std::clamp(p.value("trackMs").toInt(),0,60000);
    const bool point = allowClick || (!condition && !waitDisappear && (trackMs>0 || p.value("moveOnFound").toBool()));
    if(m_options.backgroundMode && point){
        outDetail="Pointer movement is unavailable in background mode";
        return false;
    }
    const bool waitForever=p.value("neverTimeout").toBool();
    const int timeout = waitForever ? 0 : std::clamp(p.value("timeoutMs",3000).toInt(),0,86400000);
    const int interval = std::clamp(p.value("trackIntervalMs",50).toInt(),10,1000);
    const int dx = p.value("offsetX").toInt(), dy = p.value("offsetY").toInt();
    auto target = [&](const TemplateMatch& m) {
        return QPoint(int(std::clamp<qint64>(qint64(m.center.x())+dx,INT_MIN,INT_MAX)),
                      int(std::clamp<qint64>(qint64(m.center.y())+dy,INT_MIN,INT_MAX)));
    };
    auto setOutput = [&](const char* name, int value) {
        const auto key = p.value(name).toString().trimmed();
        if (!key.isEmpty()) m_vars.insert(key,QString::number(value));
    };
    const QRect full = m_platform.screen->virtualScreenGeometry();
    if (point && !m_platform.input) {
        outDetail = QStringLiteral("No visible search area or input device");
        return false;
    }
    const auto started = activeTimeMs();
    const ScriptEngine* owner = this;
    while (owner->m_caller) owner = owner->m_caller;
    quint64 sampleEpoch = owner->m_pauseEpoch;
    auto expired = [&]{ return timeout && activeTimeMs()-started >= timeout; };
    auto freshSample = [&]{ return sampleEpoch == owner->m_pauseEpoch; };
    // A short timeout still allows a complete scan of the captured frame.
    auto keep = [&]{ return serviceEvents() && freshSample(); };
    auto miss = [&](const QString& reason, int count = 0) {
        setOutput("varCount",count);
        emit variablesChanged(m_vars);
        outDetail = reason;
        return condition || p.value("onNotFound").toString() != "stop";
    };
    auto moveToPoint = [&](const QPoint& pos) {
        if (!full.contains(pos)) {
            outDetail = QStringLiteral("Target offset is outside the virtual screen");
            return false;
        }
        if (!serviceEvents() || !freshSample() || !moveMouseHumanized(pos)) {
            outDetail = QStringLiteral("Failed to move cursor to target");
            return false;
        }
        return true;
    };
    auto move = [&](const TemplateMatch& m) { return moveToPoint(target(m)); };
    // Only the acquisition stage may temporarily move a cursor out of the way.
    // Park once for the entire retry loop instead of bouncing back and forth on every frame.
    const bool park = !m_options.backgroundMode && (!condition || allowClick) && m_platform.input && !m_platform.isDryRun &&
        p.value("moveCursorTopLeft",m_options.moveCursorTopLeftOnSearch).toBool();
    const auto original = park ? m_platform.input->cursorPos() : QPoint();
    bool parked = false;
    auto restoreCursor = [&]() {
        if (parked && !original.isNull() && m_platform.input->cursorPos().isNull()) {
            m_platform.input->moveMouse(original.x(), original.y());
        }
        parked = false;
    };
    if (park) {
        if (!original.isNull()) {
            m_platform.input->moveMouse(0, 0);
            QThread::msleep(25);
        }
        parked = true;
    }
    QRect bounds;
    QString winErr;
    int dryRunAttempts = 0;
    TargetResult result;
    do {
        if (!serviceEvents()) { restoreCursor(); return false; }
        winErr.clear();
        bounds = resolveCaptureBounds(act, &winErr);
        if (bounds.isEmpty()) {
            if (!winErr.isEmpty() && waitDisappear) {
                restoreCursor();
                outFound = true;
                setOutput("varCount", 0);
                emit variablesChanged(m_vars);
                outDetail = QStringLiteral("Target window absent; template '%1' considered gone").arg(imageId);
                return true;
            }
            if (winErr.isEmpty()) {
                restoreCursor();
                outDetail = QStringLiteral("No visible search area or input device");
                return false;
            }
            if ((!timeout && !waitForever) || expired() || m_platform.isDryRun) {
                restoreCursor();
                return miss(winErr, 0);
            }
            if (!waitInterval(80)) { restoreCursor(); return false; }
            continue;
        }
        if (sampleEpoch != owner->m_pauseEpoch && park && !m_platform.input->cursorPos().isNull()) {
            m_platform.input->moveMouse(0, 0);
            QThread::msleep(25);
        }
        sampleEpoch = owner->m_pauseEpoch;
        QImage previous;
        if (query.onlyMoving) {
            previous = m_platform.screen->captureFrame(bounds).image;
            if (!waitInterval(interval)) {
                restoreCursor();
                return false;
            }
        }
        const auto captured = m_platform.screen->captureFrame(bounds);
        if (captured.image.isNull()) {
            restoreCursor();
            outDetail = QStringLiteral("Screen capture failed");
            return false;
        }
        const QRect effectiveBounds = captured.screenBounds.isEmpty() ? bounds : captured.screenBounds;
        result = locateTarget(captured.image,effectiveBounds,image,marker,query,{},previous,keep);
        if (m_state == EngineState::Completed || m_stopRequested.load()) { restoreCursor(); return false; }
        if (!freshSample()) result = {};
        const bool goalMet = waitDisappear ? !result.match.found : result.match.found;
        if (goalMet || (!timeout && !waitForever) || expired()) break;
        ++dryRunAttempts;
        if (m_platform.isDryRun && (!waitDisappear || dryRunAttempts >= 16)) break;
        if (!waitInterval(80)) { restoreCursor(); return false; }
    } while (!expired());

    if (waitDisappear) {
        restoreCursor();
        if (!result.match.found) {
            outFound = true;
            setOutput("varCount", 0);
            emit variablesChanged(m_vars);
            outDetail = QStringLiteral("Template '%1' disappeared").arg(imageId);
            return true;
        }
        return miss(QStringLiteral("Template '%1' did not disappear").arg(imageId), result.count);
    }

    if (!result.match.found) {
        restoreCursor();
        return miss(QStringLiteral("Template '%1' not found").arg(imageId),result.count);
    }
    if (!point) restoreCursor();
    auto match = result.match;
    const QRect hitRect(match.topLeft, match.matchSize);
    emit visualHighlight(hitRect, imageId);
    QPoint finalPos = target(match);
    if (trackMs > 0) {
        // Reconfirm in a small area before moving or clicking. The acquisition
        // frame can already be stale after a large or multi-angle search.
        const auto tracking = activeTimeMs();
        int elapsed = 0;
        do {
            const int delay = std::min(interval,trackMs-elapsed);
            if (!waitInterval(delay)) return false;
            if (!freshSample()) return miss(QStringLiteral("Tracking interrupted by pause"));
            const auto area = query.trackingArea(match.center,image.size(),marker.size(),bounds);
            if (area.isEmpty()) return miss(QStringLiteral("Target left search area"));
            const auto captured = m_platform.screen->captureFrame(area);
            const QRect effectiveArea = captured.screenBounds.isEmpty() ? area : captured.screenBounds;
            auto fresh = locateTarget(captured.image,effectiveArea,image,marker,query,match.center,{},[&]{return serviceEvents();});
            if (m_state == EngineState::Completed || m_stopRequested.load()) return false;
            if (!fresh.match.found) return miss(QStringLiteral("Target or neighbor condition lost during tracking"));
            match = fresh.match;
            finalPos = target(match);
            if (!move(match)) return false;
            elapsed = m_platform.isDryRun ? elapsed+delay : int(activeTimeMs()-tracking);
        } while (elapsed < trackMs);
    } else if (point) {
        if (allowClick && m_options.clickJitterPx > 0) {
            const QRect jitterBounds = hitRect.translated(dx, dy).intersected(full);
            finalPos = applyClickJitter(finalPos, jitterBounds.isEmpty() ? full : jitterBounds);
        }
        if (!moveToPoint(finalPos)) return false;
    }

    if (allowClick) {
        const auto button = mouseButtonFromString(p.value("button","left").toString());
        if (!serviceEvents() || (!trackMs && !waitInterval(25))) return false;
        if (!freshSample() || m_platform.input->cursorPos()!=finalPos)
            return miss(QStringLiteral("Click cancelled after pause or cursor displacement"));
        if (!m_platform.input->mouseClick(button,p.value("doubleClick").toBool())) {
            outDetail = QStringLiteral("Failed to click target");
            return false;
        }
    }
    outFound = true;
    setOutput("varX",finalPos.x());
    setOutput("varY",finalPos.y());
    setOutput("varCount",result.count);
    m_lastBmpRegion=QRect(match.topLeft,match.matchSize);
    setOutput("varAngle",match.angle);
    emit variablesChanged(m_vars);
    outDetail = QStringLiteral("Found '%1' at (%2,%3) sim=%4% angle=%5°")
                    .arg(imageId).arg(finalPos.x()).arg(finalPos.y()).arg(match.similarity*100.,0,'f',1).arg(match.angle);
    return true;
}

bool ScriptEngine::executeSearchPixelColor(const Action& act, QString& outDetail) {
    if (!m_platform.screen) {
        outDetail = QStringLiteral("No screen backend");
        return false;
    }
    const QColor target(expandVariables(act.params.value(QStringLiteral("color"), QStringLiteral("#FF0000")).toString()));
    if (!target.isValid()) {
        outDetail = QStringLiteral("Invalid target color");
        return false;
    }
    const int tol = std::clamp(act.params.value(QStringLiteral("colorTolerance"), 10).toInt(), 0, 255);
    const int rx = act.params.value(QStringLiteral("roiX"), 0).toInt();
    const int ry = act.params.value(QStringLiteral("roiY"), 0).toInt();
    const int rw = act.params.value(QStringLiteral("roiW"), 0).toInt();
    const int rh = act.params.value(QStringLiteral("roiH"), 0).toInt();
    const QRect fullGeom = m_platform.screen->virtualScreenGeometry();
    const QRect captureRect = (rw > 0 && rh > 0) ? QRect(rx, ry, rw, rh).intersected(fullGeom) : fullGeom;
    if (captureRect.isEmpty()) {
        outDetail = QStringLiteral("Empty pixel search region");
        return false;
    }

    const int timeoutMs = std::max(0, act.params.value(QStringLiteral("timeoutMs"), 0).toInt());
    const bool clickOnFound = act.params.value(QStringLiteral("clickOnFound"), false).toBool();
    const MouseButton btn = mouseButtonFromString(act.params.value(QStringLiteral("button"), QStringLiteral("left")).toString());
    const QString varX = act.params.value(QStringLiteral("varX")).toString().trimmed();
    const QString varY = act.params.value(QStringLiteral("varY")).toString().trimmed();

    const qint64 started = activeTimeMs();
    auto elapsed = [&] { return activeTimeMs() - started; };
    std::optional<QPoint> found;
    QRect matchedBounds = captureRect;
    double scaleX = 1.0;
    double scaleY = 1.0;
    do {
        if (!serviceEvents()) return false;
        const auto captured = m_platform.screen->captureFrame(captureRect);
        if (!captured.image.isNull()) {
            matchedBounds = captured.screenBounds.isEmpty() ? captureRect : captured.screenBounds;
            scaleX = std::max(1e-6, captured.scaleX);
            scaleY = std::max(1e-6, captured.scaleY);
            found = VisionEngine::findPixelColor(captured.image, target, tol);
            if (found) break;
        }
        if (timeoutMs == 0 || elapsed() >= timeoutMs || m_platform.isDryRun) break;
        // Polling cadence must not slow down with playback speed, and paused
        // time must not consume the search timeout.
        if (!waitInterval(80)) return false;
    } while (elapsed() < timeoutMs);

    if (found) {
        const int lx = matchedBounds.x() + int(std::lround(found->x() / scaleX));
        const int ly = matchedBounds.y() + int(std::lround(found->y() / scaleY));
        if (!varX.isEmpty()) m_vars.insert(varX, QString::number(lx));
        if (!varY.isEmpty()) m_vars.insert(varY, QString::number(ly));
        if (!varX.isEmpty() || !varY.isEmpty()) emit variablesChanged(m_vars);
        if (clickOnFound) {
            if (!m_platform.input || !m_platform.input->moveMouse(lx, ly) || !waitScaled(20) ||
                !m_platform.input->mouseClick(btn, false)) return false;
        }
        outDetail = QStringLiteral("Pixel %1 found at (%2, %3)").arg(target.name().toUpper()).arg(lx).arg(ly);
        return true;
    }
    outDetail = QStringLiteral("Pixel %1 not found").arg(target.name().toUpper());
    return act.params.value(QStringLiteral("onNotFound"), QStringLiteral("stop")).toString() != QStringLiteral("stop");
}

bool ScriptEngine::executePlayRecord(const Action& act, QString& outDetail) {
    if (!m_platform.input) {
        outDetail = QStringLiteral("No input backend");
        return false;
    }
    const bool relative = act.params.value(QStringLiteral("mode"), QStringLiteral("fixed")).toString() == QStringLiteral("relative");
    const int recSpeed = std::clamp(act.params.value(QStringLiteral("speedPercent"), 100).toInt(), 10, 1000);
    const QPoint origin = m_platform.input->cursorPos();
    bool hasFirst = false;
    QPoint firstPt;

    for (const auto& ev : act.recordedEvents) {
        if (m_stopRequested.load()) return false;
        const int scaled = scaleDelay(int(std::clamp<qint64>(ev.delayMs, 0, INT_MAX)), recSpeed);
        if (!waitScaled(scaled)) return false;

        int tx = ev.x;
        int ty = ev.y;
        if (relative && (ev.type == RecordedEventType::MouseMove ||
                         ev.type == RecordedEventType::MouseDown ||
                         ev.type == RecordedEventType::MouseWheel || ev.type == RecordedEventType::MouseUp)) {
            if (!hasFirst) {
                firstPt = QPoint(ev.x, ev.y);
                hasFirst = true;
            }
            tx = int(std::clamp<qint64>(qint64(origin.x()) + ev.x - firstPt.x(), INT_MIN, INT_MAX));
            ty = int(std::clamp<qint64>(qint64(origin.y()) + ev.y - firstPt.y(), INT_MIN, INT_MAX));
        }

        bool ok = false;
        switch (ev.type) {
            case RecordedEventType::MouseMove:
                ok = m_platform.input->moveMouse(tx, ty);
                break;
            case RecordedEventType::MouseDown:
            case RecordedEventType::MouseUp:
                ok = m_platform.input->moveMouse(tx, ty) &&
                     mouseButton(ev.button, ev.type == RecordedEventType::MouseDown);
                break;
            case RecordedEventType::MouseWheel:
                ok = m_platform.input->moveMouse(tx, ty) && m_platform.input->mouseScroll(ev.wheelDelta);
                break;
            case RecordedEventType::KeyDown:
            case RecordedEventType::KeyUp:
                ok = key(ev.keyName, ev.type == RecordedEventType::KeyDown);
                break;
        }
        if (!ok) {
            outDetail = QStringLiteral("Failed to replay recorded event");
            return false;
        }
    }
    outDetail = QStringLiteral("Replayed %1 recorded events").arg(act.recordedEvents.size());
    return true;
}

bool ScriptEngine::executeOcrAction(const Action& act, bool& outCondResult, QString& outDetail) {
    outCondResult = false;
    const auto& p = act.params;
    const QString language = expandVariables(p.value(QStringLiteral("language")).toString()).trimmed();
    QString boundsErr;
    QRect bounds;

    auto recognizeOnce = [&](const QRect& capBounds, OcrResult& outOcr, double& outScaleX, double& outScaleY, QRect& outEffectiveBounds) -> bool {
        outScaleX = 1.0;
        outScaleY = 1.0;
        outEffectiveBounds = capBounds;
        if (m_platform.isDryRun) {
            outOcr.ok = true;
            outOcr.words.clear();
            if (!m_mockFiles.contains(QStringLiteral("ocr://screen"))) {
                outOcr.fullText.clear();
                return true;
            }
            const QString mockText = m_mockFiles.value(QStringLiteral("ocr://screen"));
            outOcr.fullText = mockText;
            const QStringList tokens = mockText.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
            for (int i = 0; i < tokens.size(); ++i) {
                OcrWord ow;
                ow.text = tokens.at(i);
                ow.bounds = QRect(10 + i * 50, 10, 40, 16);
                outOcr.words.append(ow);
            }
            return true;
        }
        const auto captured = m_platform.screen->captureFrame(capBounds);
        if (captured.image.isNull()) {
            outDetail = QStringLiteral("Screen capture failed for OCR");
            return false;
        }
        outEffectiveBounds = captured.screenBounds.isEmpty() ? capBounds : captured.screenBounds;
        outScaleX = std::max(1e-6, captured.scaleX);
        outScaleY = std::max(1e-6, captured.scaleY);
        outOcr = OcrEngine::recognizeImage(captured.image, language, [this] { return serviceEvents(); });
        if (m_stopRequested.load() || m_state == EngineState::Completed) return false;
        if (!outOcr.ok) {
            outDetail = outOcr.error.isEmpty() ? QStringLiteral("OCR failed") : outOcr.error;
            return false;
        }
        return true;
    };

    if (act.type == ActionType::ReadScreenText) {
        bounds = resolveCaptureBounds(act, &boundsErr);
        if (bounds.isEmpty()) {
            outDetail = boundsErr.isEmpty() ? QStringLiteral("Empty OCR capture area") : boundsErr;
            return false;
        }
        const QString var = p.value(QStringLiteral("var"), QStringLiteral("ocrText")).toString().trimmed();
        if (var.isEmpty()) { outDetail = QStringLiteral("Output variable required"); return false; }
        OcrResult ocr;
        double scaleX = 1.0;
        double scaleY = 1.0;
        QRect effectiveBounds;
        if (!recognizeOnce(bounds, ocr, scaleX, scaleY, effectiveBounds)) return false;
        setVariable(var, ocr.fullText);
        emit visualHighlight(effectiveBounds, QStringLiteral("OCR"));
        outDetail = QStringLiteral("OCR read %1 chars").arg(ocr.fullText.size());
        return true;
    }

    const QString search = expandVariables(p.value(QStringLiteral("search")).toString());
    if (search.trimmed().isEmpty()) {
        outDetail = QStringLiteral("Search text cannot be empty");
        return false;
    }
    const bool caseSens = p.value(QStringLiteral("caseSensitive"), false).toBool();
    const bool useRegex = p.value(QStringLiteral("useRegex"), false).toBool();
    const Qt::CaseSensitivity cs = caseSens ? Qt::CaseSensitive : Qt::CaseInsensitive;

    if (act.type == ActionType::IfTextOnScreen) {
        bounds = resolveCaptureBounds(act, &boundsErr);
        if (bounds.isEmpty()) {
            outDetail = boundsErr.isEmpty() ? QStringLiteral("Empty OCR capture area") : boundsErr;
            return false;
        }
        OcrResult ocr;
        double scaleX = 1.0;
        double scaleY = 1.0;
        QRect effectiveBounds;
        if (!recognizeOnce(bounds, ocr, scaleX, scaleY, effectiveBounds)) return false;
        const QString var = p.value(QStringLiteral("var")).toString().trimmed();
        if (!var.isEmpty()) setVariable(var, ocr.fullText);
        bool matched = false;
        QString cmpErr;
        if (!evaluateComparison(ocr.fullText, useRegex ? QStringLiteral("regex") : QStringLiteral("contains"),
                                search, caseSens, matched, &cmpErr)) {
            outDetail = cmpErr;
            return false;
        }
        outCondResult = matched;
        if (matched) emit visualHighlight(effectiveBounds, QStringLiteral("OCR: ") + search);
        outDetail = matched ? QStringLiteral("OCR text matched") : QStringLiteral("OCR text not found");
        return true;
    }

    // ClickText
    if (!m_platform.input || !m_platform.screen) { outDetail = QStringLiteral("No input or screen backend"); return false; }
    const bool waitForever = p.value(QStringLiteral("neverTimeout")).toBool();
    const int timeoutMs = waitForever ? 0 : std::clamp(p.value(QStringLiteral("timeoutMs"), 3000).toInt(), 0, 86400000);
    const qint64 started = activeTimeMs();
    auto expired = [&] { return timeoutMs > 0 && activeTimeMs() - started >= timeoutMs; };
    const QStringList searchWords = search.trimmed().split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);

    auto findWordsRect = [&](const OcrResult& ocr, QRect& outImgRect) -> bool {
        if (searchWords.isEmpty()) return false;
        if (searchWords.size() == 1) {
            const QString needle = searchWords.first();
            for (const auto& w : ocr.words) {
                if (w.text.contains(needle, cs)) {
                    outImgRect = w.bounds;
                    return true;
                }
            }
            return false;
        }
        const int m = int(searchWords.size());
        for (int i = 0; i + m <= ocr.words.size(); ++i) {
            bool allMatch = true;
            QRect combined;
            for (int j = 0; j < m; ++j) {
                if (!ocr.words.at(i + j).text.contains(searchWords.at(j), cs)) {
                    allMatch = false;
                    break;
                }
                combined = combined.isEmpty() ? ocr.words.at(i + j).bounds : combined.united(ocr.words.at(i + j).bounds);
            }
            if (allMatch) {
                outImgRect = combined;
                return true;
            }
        }
        return false;
    };

    QRect matchedImgRect;
    QRect matchedBounds;
    double matchedScaleX = 1.0;
    double matchedScaleY = 1.0;
    bool found = false;
    do {
        if (!serviceEvents()) return false;
        boundsErr.clear();
        bounds = resolveCaptureBounds(act, &boundsErr);
        if (bounds.isEmpty()) {
            if (boundsErr.isEmpty()) {
                outDetail = QStringLiteral("Empty OCR capture area");
                return false;
            }
            if ((!timeoutMs && !waitForever) || expired() || m_platform.isDryRun) {
                outDetail = boundsErr;
                return p.value(QStringLiteral("onNotFound"), QStringLiteral("stop")).toString() != QStringLiteral("stop");
            }
            if (!waitInterval(150)) return false;
            continue;
        }
        OcrResult ocr;
        if (!recognizeOnce(bounds, ocr, matchedScaleX, matchedScaleY, matchedBounds)) return false;
        if (findWordsRect(ocr, matchedImgRect)) {
            found = true;
            break;
        }
        if ((!timeoutMs && !waitForever) || expired() || m_platform.isDryRun) break;
        if (!waitInterval(150)) return false;
    } while (!expired());

    if (!found) {
        outDetail = QStringLiteral("Text '%1' not found on screen").arg(search);
        return p.value(QStringLiteral("onNotFound"), QStringLiteral("stop")).toString() != QStringLiteral("stop");
    }

    const QRect full = m_platform.screen->virtualScreenGeometry();
    const QRect screenRect(
        matchedBounds.x() + int(std::lround(matchedImgRect.x() / matchedScaleX)),
        matchedBounds.y() + int(std::lround(matchedImgRect.y() / matchedScaleY)),
        std::max(1, int(std::lround(matchedImgRect.width() / matchedScaleX))),
        std::max(1, int(std::lround(matchedImgRect.height() / matchedScaleY))));
    const int ox = p.value(QStringLiteral("offsetX"), 0).toInt();
    const int oy = p.value(QStringLiteral("offsetY"), 0).toInt();
    QPoint clickPt = screenRect.center() + QPoint(ox, oy);
    const QRect jitterBounds = screenRect.translated(ox, oy).intersected(full);
    clickPt = applyClickJitter(clickPt, jitterBounds.isEmpty() ? full : jitterBounds);
    emit visualHighlight(screenRect, QStringLiteral("OCR: ") + search);
    if (!moveMouseHumanized(clickPt) || !waitScaled(20)) return false;
    const MouseButton btn = mouseButtonFromString(p.value(QStringLiteral("button"), QStringLiteral("left")).toString());
    if (!m_platform.input->mouseClick(btn, p.value(QStringLiteral("doubleClick"), false).toBool())) {
        outDetail = QStringLiteral("Failed to click OCR target");
        return false;
    }
    const QString varX = p.value(QStringLiteral("varX")).toString().trimmed();
    const QString varY = p.value(QStringLiteral("varY")).toString().trimmed();
    if (!varX.isEmpty()) m_vars.insert(varX, QString::number(clickPt.x()));
    if (!varY.isEmpty()) m_vars.insert(varY, QString::number(clickPt.y()));
    if (!varX.isEmpty() || !varY.isEmpty()) emit variablesChanged(m_vars);
    outDetail = QStringLiteral("Clicked text '%1' at (%2, %3)").arg(search).arg(clickPt.x()).arg(clickPt.y());
    return true;
}

bool ScriptEngine::executeUiAutomationAction(const Action& act, QString& outDetail) {
    const auto& p = act.params;
    const QString winTitle = expandVariables(p.value(QStringLiteral("windowTitle")).toString()).trimmed();
    const QString name = expandVariables(p.value(QStringLiteral("name")).toString()).trimmed();
    const QString autoId = expandVariables(p.value(QStringLiteral("automationId")).toString()).trimmed();
    const QString ctrlType = expandVariables(p.value(QStringLiteral("controlType")).toString()).trimmed();
    if (name.isEmpty() && autoId.isEmpty() && ctrlType.isEmpty()) {
        outDetail = QStringLiteral("Specify at least Name, AutomationId, or ControlType");
        return false;
    }
    const QString mockKey = QStringLiteral("uia://") + (!autoId.isEmpty() ? autoId : name);

    if (m_platform.isDryRun) {
        const bool exists = !m_mockFiles.contains(mockKey + QStringLiteral("::missing"));
        const bool disappear = act.type == ActionType::WaitUiElement && p.value(QStringLiteral("disappear")).toBool();
        if (act.type == ActionType::WaitUiElement) {
            const bool ok = disappear ? !exists : exists;
            outDetail = ok ? QStringLiteral("[dry] UI element condition met") : QStringLiteral("[dry] UI element timeout");
            return ok;
        }
        if (!exists) { outDetail = QStringLiteral("[dry] UI element not found"); return false; }
        const QRect mockRect(100, 100, 80, 28);
        emit visualHighlight(mockRect, QStringLiteral("UI: ") + (!name.isEmpty() ? name : autoId));
        if (act.type == ActionType::GetUiElementText) {
            const QString var = p.value(QStringLiteral("var"), QStringLiteral("uiText")).toString().trimmed();
            if (var.isEmpty()) { outDetail = QStringLiteral("Output variable required"); return false; }
            setVariable(var, m_mockFiles.value(mockKey, name));
            outDetail = QStringLiteral("[dry] UI text read");
            return true;
        }
        outDetail = QStringLiteral("[dry] Invoked UI element '%1'").arg(!name.isEmpty() ? name : autoId);
        return true;
    }

    const bool waitForever = p.value(QStringLiteral("neverTimeout")).toBool();
    const int defaultTimeout = (act.type == ActionType::WaitUiElement) ? 5000 : 3000;
    const int timeoutMs = waitForever ? 0 : std::clamp(p.value(QStringLiteral("timeoutMs"), defaultTimeout).toInt(), 0, 86400000);
    const qint64 started = activeTimeMs();
    auto expired = [&] { return timeoutMs > 0 && activeTimeMs() - started >= timeoutMs; };

    const auto pump = [this] { return serviceEvents(); };

    if (act.type == ActionType::WaitUiElement) {
        const bool disappear = p.value(QStringLiteral("disappear")).toBool();
        do {
            if (!serviceEvents()) return false;
            const UiElementInfo info = UiAutomation::findElement(winTitle, name, autoId, ctrlType, nullptr, pump);
            if (m_stopRequested.load() || m_state == EngineState::Completed) return false;
            if (info.valid != disappear) {
                if (info.valid && !info.bounds.isEmpty()) {
                    emit visualHighlight(info.bounds, QStringLiteral("UI: ") + (!info.name.isEmpty() ? info.name : autoId));
                }
                outDetail = disappear ? QStringLiteral("UI element disappeared") : QStringLiteral("UI element appeared");
                return true;
            }
            if ((!timeoutMs && !waitForever) || expired()) break;
            if (!waitInterval(100)) return false;
        } while (!expired());
        outDetail = QStringLiteral("Timeout waiting for UI element");
        return false;
    }

    if (act.type == ActionType::GetUiElementText) {
        const QString var = p.value(QStringLiteral("var"), QStringLiteral("uiText")).toString().trimmed();
        if (var.isEmpty()) { outDetail = QStringLiteral("Output variable required"); return false; }
        QString err;
        QString text;
        QRect bounds;
        do {
            if (!serviceEvents()) return false;
            if (UiAutomation::getElementText(winTitle, name, autoId, ctrlType, text, &bounds, &err, pump)) {
                if (m_stopRequested.load() || m_state == EngineState::Completed) return false;
                setVariable(var, text);
                if (!bounds.isEmpty()) emit visualHighlight(bounds, QStringLiteral("UI: ") + (!name.isEmpty() ? name : autoId));
                outDetail = QStringLiteral("UI text (%1 chars)").arg(text.size());
                return true;
            }
            if (m_stopRequested.load() || m_state == EngineState::Completed) return false;
            if ((!timeoutMs && !waitForever) || expired()) break;
            if (!waitInterval(100)) return false;
        } while (!expired());
        outDetail = err.isEmpty() ? QStringLiteral("UI element not found") : err;
        return false;
    }

    // ClickUiElement
    const bool useMouseClick = p.value(QStringLiteral("useMouseClick"), false).toBool();
    QString err;
    do {
        if (!serviceEvents()) return false;
        bool invokedByPattern = false;
        QRect bounds;
        bool found = false;
        if (useMouseClick) {
            const UiElementInfo info = UiAutomation::findElement(winTitle, name, autoId, ctrlType, &err, pump);
            found = info.valid;
            bounds = info.bounds;
        } else {
            found = UiAutomation::invokeElement(winTitle, name, autoId, ctrlType, &invokedByPattern, &bounds, &err, pump);
        }
        if (m_stopRequested.load() || m_state == EngineState::Completed) return false;
        if (found) {
            if (!bounds.isEmpty()) emit visualHighlight(bounds, QStringLiteral("UI: ") + (!name.isEmpty() ? name : autoId));
            if (!invokedByPattern) {
                if (m_options.backgroundMode || !m_platform.input || bounds.isEmpty()) {
                    outDetail = QStringLiteral("UI element has no invoke pattern and mouse click is unavailable");
                    return false;
                }
                const QPoint pt = applyClickJitter(bounds.center(), bounds);
                const MouseButton btn = mouseButtonFromString(p.value(QStringLiteral("button"), QStringLiteral("left")).toString());
                if (!moveMouseHumanized(pt) || !waitScaled(20) ||
                    !m_platform.input->mouseClick(btn, p.value(QStringLiteral("doubleClick"), false).toBool())) {
                    outDetail = QStringLiteral("Failed to click UI element bounds");
                    return false;
                }
            }
            outDetail = invokedByPattern
                ? QStringLiteral("Invoked UI element '%1'").arg(!name.isEmpty() ? name : autoId)
                : QStringLiteral("Clicked UI element '%1'").arg(!name.isEmpty() ? name : autoId);
            return true;
        }
        if ((!timeoutMs && !waitForever) || expired()) break;
        if (!waitInterval(100)) return false;
    } while (!expired());
    outDetail = err.isEmpty() ? QStringLiteral("UI element not found") : err;
    return false;
}

bool ScriptEngine::executeHttpRequest(const Action& act, QString& outDetail) {
    const auto& p = act.params;
    const QString method = expandVariables(p.value(QStringLiteral("method"), QStringLiteral("GET")).toString()).trimmed().toUpper();
    if (method != QLatin1String("GET") && method != QLatin1String("POST") && method != QLatin1String("PUT") &&
        method != QLatin1String("DELETE") && method != QLatin1String("PATCH")) {
        outDetail = QStringLiteral("Unsupported HTTP method: %1").arg(method);
        return false;
    }
    const QString urlStr = expandVariables(p.value(QStringLiteral("url")).toString()).trimmed();
    const QUrl url(urlStr);
    if (!url.isValid() ||
        (url.scheme().compare(QLatin1String("http"), Qt::CaseInsensitive) != 0 &&
         url.scheme().compare(QLatin1String("https"), Qt::CaseInsensitive) != 0) ||
        url.host().isEmpty()) {
        outDetail = QStringLiteral("HttpRequest requires a valid http:// or https:// URL");
        return false;
    }
    bool timeoutOk = false;
    const int timeout = expandVariables(p.value(QStringLiteral("timeoutMs"), QStringLiteral("15000")).toString()).toInt(&timeoutOk);
    if (!timeoutOk || timeout < 100 || timeout > 300000) {
        outDetail = QStringLiteral("Invalid HTTP timeout (100..300000 ms)");
        return false;
    }
    const QString outVar = p.value(QStringLiteral("var"), QStringLiteral("httpBody")).toString().trimmed();
    const QString statusVar = p.value(QStringLiteral("statusVar")).toString().trimmed();
    const bool ignoreStatus = p.value(QStringLiteral("ignoreHttpStatus"), false).toBool();

    if (m_platform.isDryRun) {
        const QString mockBody = m_mockFiles.contains(method + QLatin1Char(' ') + urlStr)
            ? m_mockFiles.value(method + QLatin1Char(' ') + urlStr)
            : m_mockFiles.value(urlStr);
        const QString mockStatusStr = m_mockFiles.value(QStringLiteral("status://") + urlStr, QStringLiteral("200")).trimmed();
        bool statusOk = false;
        const int mockStatus = mockStatusStr.toInt(&statusOk);
        if (!outVar.isEmpty()) setVariable(outVar, mockBody);
        if (!statusVar.isEmpty()) setVariable(statusVar, mockStatusStr);
        if (statusOk && mockStatus >= 400 && !ignoreStatus) {
            outDetail = QStringLiteral("[dry] HTTP %1 error (status %2)").arg(method).arg(mockStatus);
            return false;
        }
        outDetail = QStringLiteral("[dry] HTTP %1 -> %2").arg(method, mockStatusStr);
        return true;
    }

    QNetworkAccessManager nam;
    QNetworkRequest req(url);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setTransferTimeout(timeout);
    req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("OpenAMK/" OPENAMK_VERSION));

    bool hasContentType = false;
    const QString rawHeaders = expandVariables(p.value(QStringLiteral("headers")).toString()).trimmed();
    if (!rawHeaders.isEmpty()) {
        const QJsonDocument hDoc = QJsonDocument::fromJson(rawHeaders.toUtf8());
        if (hDoc.isObject()) {
            const QJsonObject obj = hDoc.object();
            for (auto it = obj.constBegin(); it != obj.constEnd(); ++it) {
                if (it.key().compare(QLatin1String("Content-Type"), Qt::CaseInsensitive) == 0) hasContentType = true;
                req.setRawHeader(it.key().toUtf8(), it.value().toVariant().toString().toUtf8());
            }
        } else {
            for (const QString& line : rawHeaders.split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
                const qsizetype colon = line.indexOf(QLatin1Char(':'));
                if (colon <= 0) continue;
                const QString hk = line.left(colon).trimmed();
                const QString hv = line.mid(colon + 1).trimmed();
                if (hk.compare(QLatin1String("Content-Type"), Qt::CaseInsensitive) == 0) hasContentType = true;
                req.setRawHeader(hk.toUtf8(), hv.toUtf8());
            }
        }
    }
    const QString bodyStr = expandVariables(p.value(QStringLiteral("body")).toString());
    const QByteArray bodyBytes = bodyStr.toUtf8();
    const QString ct = expandVariables(p.value(QStringLiteral("contentType")).toString()).trimmed();
    if (!ct.isEmpty()) {
        req.setHeader(QNetworkRequest::ContentTypeHeader, ct);
    } else if (!hasContentType && !bodyBytes.isEmpty()) {
        req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    }

    QNetworkReply* reply = nam.sendCustomRequest(req, method.toUtf8(), bodyBytes);
    constexpr qint64 kMaxBytes = 8LL * 1024 * 1024;
    QByteArray respBody;
    bool tooLarge = false;
    bool interrupted = false;
    const auto drain = [&] {
        if (tooLarge) return;
        const QByteArray chunk = reply->readAll();
        if (chunk.isEmpty()) return;
        if (respBody.size() + chunk.size() > kMaxBytes) { tooLarge = true; return; }
        respBody.append(chunk);
    };
    QObject::connect(reply, &QNetworkReply::readyRead, reply, [&] {
        drain();
        if (tooLarge) reply->abort();
    });
    while (!reply->isFinished() && !tooLarge) {
        drain();
        if (tooLarge) break;
        if (!waitInterval(25)) { interrupted = true; break; }
    }
    QObject::disconnect(reply, &QNetworkReply::readyRead, nullptr, nullptr);
    const auto netErr = reply->error();
    const QString netErrStr = reply->errorString();
    const int httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (!tooLarge) drain();
    if (!reply->isFinished()) reply->abort();
    reply->deleteLater();

    if (interrupted || m_stopRequested.load() || playbackExpired()) return false;
    if (tooLarge) { outDetail = QStringLiteral("HTTP response exceeded 8 MiB limit"); return false; }

    if (!statusVar.isEmpty()) setVariable(statusVar, QString::number(httpStatus));
    if (!outVar.isEmpty()) setVariable(outVar, QString::fromUtf8(respBody));
    outDetail = QStringLiteral("HTTP %1 -> %2 (%3 bytes)").arg(method).arg(httpStatus).arg(respBody.size());
    if (httpStatus >= 400 && !ignoreStatus) {
        outDetail = QStringLiteral("HTTP %1 error (status %2)").arg(method).arg(httpStatus);
        return false;
    }
    const bool isHttpStatusError =
        (netErr >= QNetworkReply::ContentAccessDenied && netErr <= QNetworkReply::UnknownContentError) ||
        (netErr >= QNetworkReply::InternalServerError && netErr <= QNetworkReply::UnknownServerError);
    if (netErr != QNetworkReply::NoError && !(ignoreStatus && httpStatus >= 400 && isHttpStatusError)) {
        const bool urlHasSecret = p.value(QStringLiteral("url")).toString().contains(QStringLiteral("${SECRET:"));
        outDetail = urlHasSecret
            ? QStringLiteral("HTTP %1 failed (network error %2)").arg(method).arg(int(netErr))
            : redactSecrets(QStringLiteral("HTTP %1 failed: %2").arg(method, netErrStr));
        return false;
    }
    return true;
}

bool ScriptEngine::executeSendNotification(const Action& act, QString& outDetail) {
    const auto& p = act.params;
    const QString channel = expandVariables(p.value(QStringLiteral("channel"), QStringLiteral("system")).toString()).trimmed().toLower();
    const QString title = expandVariables(p.value(QStringLiteral("title"), QStringLiteral("OpenAMK")).toString());
    const QString text = expandVariables(p.value(QStringLiteral("text")).toString());
    const QString target = expandVariables(p.value(QStringLiteral("target")).toString()).trimmed();
    const QString token = expandVariables(p.value(QStringLiteral("token")).toString()).trimmed();

    if (channel == QLatin1String("system")) {
        const QString effectiveTitle = title.isEmpty() ? QStringLiteral("OpenAMK") : title;
        if (m_platform.isDryRun) {
            emitLog(QStringLiteral("[DRY RUN] System notification suppressed: %1 — %2").arg(effectiveTitle, text));
            outDetail = QStringLiteral("[dry] System notification: %1").arg(effectiveTitle);
            return true;
        }
        emit notificationRequested(effectiveTitle, text);
        outDetail = QStringLiteral("System notification: %1").arg(effectiveTitle);
        return true;
    }
    auto sendBoundedPost = [&](const QUrl& postUrl, const QByteArray& body, const QByteArray& authHeader,
                               int& outStatus, QNetworkReply::NetworkError& outErr, bool& outTooLarge, bool& outTimedOut) -> bool {
        outStatus = 0;
        outErr = QNetworkReply::NoError;
        outTooLarge = false;
        outTimedOut = false;
        static constexpr int kNotifyTimeoutMs = 15000;
        static constexpr qint64 kMaxNotifyBytes = 1LL * 1024 * 1024;
        QNetworkAccessManager nam;
        QNetworkRequest req(postUrl);
        req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
        req.setTransferTimeout(kNotifyTimeoutMs);
        req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("OpenAMK/" OPENAMK_VERSION));
        req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
        if (!authHeader.isEmpty()) req.setRawHeader("Authorization", authHeader);
        QNetworkReply* reply = nam.post(req, body);
        qint64 bytesRead = 0;
        bool interrupted = false;
        QElapsedTimer wallClock;
        wallClock.start();
        const auto drain = [&] {
            if (outTooLarge) return;
            const QByteArray chunk = reply->readAll();
            if (chunk.isEmpty()) return;
            bytesRead += chunk.size();
            if (bytesRead > kMaxNotifyBytes) outTooLarge = true;
        };
        QObject::connect(reply, &QNetworkReply::readyRead, reply, [&] {
            drain();
            if (outTooLarge) reply->abort();
        });
        while (!reply->isFinished() && !outTooLarge) {
            drain();
            if (outTooLarge) break;
            if (wallClock.elapsed() >= kNotifyTimeoutMs) {
                outTimedOut = true;
                reply->abort();
                break;
            }
            if (!waitInterval(25)) { interrupted = true; break; }
        }
        QObject::disconnect(reply, &QNetworkReply::readyRead, nullptr, nullptr);
        outStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        outErr = reply->error();
        if (!outTooLarge && !outTimedOut) drain();
        if (!reply->isFinished()) reply->abort();
        reply->deleteLater();
        return !(interrupted || m_stopRequested.load() || playbackExpired());
    };
    if (channel == QLatin1String("telegram")) {
        if (token.isEmpty() || target.isEmpty()) {
            outDetail = QStringLiteral("Telegram requires Bot Token and Chat ID");
            return false;
        }
        if (m_platform.isDryRun) {
            outDetail = QStringLiteral("[dry] Telegram notification to chat %1").arg(target);
            return true;
        }
        const QUrl url(QStringLiteral("https://api.telegram.org/bot%1/sendMessage").arg(token));
        QJsonObject payload;
        payload.insert(QStringLiteral("chat_id"), target);
        payload.insert(QStringLiteral("text"), title.isEmpty() ? text : (title + QStringLiteral("\n") + text));
        int status = 0;
        QNetworkReply::NetworkError err = QNetworkReply::NoError;
        bool tooLarge = false;
        bool timedOut = false;
        if (!sendBoundedPost(url, QJsonDocument(payload).toJson(QJsonDocument::Compact), {}, status, err, tooLarge, timedOut)) {
            return false;
        }
        if (tooLarge) { outDetail = QStringLiteral("Telegram response exceeded 1 MiB limit"); return false; }
        if (timedOut) { outDetail = QStringLiteral("Telegram API timed out"); return false; }
        if (err != QNetworkReply::NoError || status >= 400) {
            outDetail = QStringLiteral("Telegram API failed (status %1)").arg(status);
            return false;
        }
        outDetail = QStringLiteral("Telegram sent to chat %1").arg(target);
        return true;
    }
    if (channel == QLatin1String("webhook")) {
        const QUrl url(target);
        if (!url.isValid() ||
            (url.scheme().compare(QLatin1String("http"), Qt::CaseInsensitive) != 0 &&
             url.scheme().compare(QLatin1String("https"), Qt::CaseInsensitive) != 0) ||
            url.host().isEmpty()) {
            outDetail = QStringLiteral("Webhook requires a valid http:// or https:// URL");
            return false;
        }
        if (m_platform.isDryRun) {
            outDetail = QStringLiteral("[dry] Webhook notification to %1").arg(url.host());
            return true;
        }
        const QString combined = title.isEmpty() ? text : (title + QStringLiteral(": ") + text);
        QJsonObject payload;
        payload.insert(QStringLiteral("content"), combined);
        payload.insert(QStringLiteral("text"), combined);
        payload.insert(QStringLiteral("title"), title);
        payload.insert(QStringLiteral("message"), text);
        QByteArray authHeader;
        if (!token.isEmpty()) {
            authHeader = token.contains(QLatin1Char(' ')) ? token.toUtf8() : (QByteArray("Bearer ") + token.toUtf8());
        }
        int status = 0;
        QNetworkReply::NetworkError err = QNetworkReply::NoError;
        bool tooLarge = false;
        bool timedOut = false;
        if (!sendBoundedPost(url, QJsonDocument(payload).toJson(QJsonDocument::Compact), authHeader, status, err, tooLarge, timedOut)) {
            return false;
        }
        if (tooLarge) { outDetail = QStringLiteral("Webhook response exceeded 1 MiB limit"); return false; }
        if (timedOut) { outDetail = QStringLiteral("Webhook timed out"); return false; }
        if (err != QNetworkReply::NoError || status >= 400) {
            outDetail = QStringLiteral("Webhook failed (status %1)").arg(status);
            return false;
        }
        outDetail = QStringLiteral("Webhook sent to %1").arg(url.host());
        return true;
    }
    outDetail = QStringLiteral("Unknown notification channel: %1").arg(channel);
    return false;
}

bool ScriptEngine::executeAction(const Action& act, QString& outDetail, int& nextPcOverride) {
    nextPcOverride = -1;
    auto sp = [this, &act](const char* k, const QString& def = {}) {
        const QString key = QString::fromLatin1(k);
        if((key=="text" || key=="value") && act.params.value("literalText").toBool())return act.params.value(key).toString();
        return expandVariables(act.params.contains(key) ? act.params.value(key).toString() : def);
    };
    auto ip = [this, &act](const char* k, int def = 0) {
        const QString key = QString::fromLatin1(k);
        if (!act.params.contains(key)) return def;
        const QString s = expandVariables(act.params.value(key).toString());
        bool ok = false;
        const int v = s.toInt(&ok);
        return ok ? v : def;
    };

    auto backgroundTarget=[&]()->uint64_t{
        auto title=sp("windowTitle").trimmed();
        if(title.isEmpty() || !m_platform.windows || !m_platform.input)return 0;
        uint64_t match=0;
        for(const auto& w:m_platform.windows->listWindows()){
            if(!w.visible || !w.title.contains(title,Qt::CaseInsensitive))continue;
            if(match){outDetail="Ambiguous background window title";return 0;}
            match=w.handle;
        }
        if(!match){outDetail="Background window not found";return 0;}
        auto target=m_platform.input->childTarget(match,sp("childPath").trimmed());
        if(!target)outDetail="Missing or ambiguous child window";
        return target;
    };
    if (m_options.backgroundMode &&
        ((act.type <= ActionType::PasteText && act.type != ActionType::MouseClick &&
          act.type != ActionType::MouseDoubleClick && act.type != ActionType::KeyPress &&
          act.type != ActionType::TypeText && act.type != ActionType::PasteText) ||
         act.type == ActionType::PlayRecord || act.type == ActionType::ClickText ||
         act.type == ActionType::MouseMoveSmooth ||
         (act.type == ActionType::SearchPixelColor && act.params.value("clickOnFound").toBool()))) {
        outDetail = QStringLiteral("This input action does not support background mode");
        return false;
    }
    if ((act.type >= ActionType::SwitchToWindow && act.type <= ActionType::MoveResizeWindow) ||
        act.type == ActionType::IfWindowExists) {
        if (sp("title").trimmed().isEmpty()) {
            outDetail = QStringLiteral("A window title is required");
            return false;
        }
    }
    if (act.type <= ActionType::MouseDrag || act.type == ActionType::MoveResizeWindow ||
        act.type == ActionType::MouseMoveSmooth || act.type == ActionType::GetPixelColor ||
        act.type == ActionType::IfPixelColor) {
        for (const char* field : {"x", "y", "x1", "y1", "x2", "y2", "dx", "dy", "w", "h", "delta", "durationMs"}) {
            const QString value = sp(field);
            if (value.isEmpty()) continue;
            bool valid = false;
            value.toInt(&valid);
            if (!valid) {
                outDetail = QStringLiteral("Invalid numeric value for %1").arg(QString::fromLatin1(field));
                return false;
            }
        }
    }

    switch (act.type) {
        // Mouse
        case ActionType::MouseMove:
            if (!m_platform.input) return false;
            return m_platform.input->moveMouse(ip("x"), ip("y"));
        case ActionType::MouseMoveRelative:
            if (!m_platform.input) return false;
            return m_platform.input->moveMouseRelative(ip("dx"), ip("dy"));
        case ActionType::MouseMoveRandom: {
            if (!m_platform.input) return false;
            int x1 = ip("x1", 0), x2 = ip("x2", 100);
            int y1 = ip("y1", 0), y2 = ip("y2", 100);
            if (x1 > x2) std::swap(x1, x2);
            if (y1 > y2) std::swap(y1, y2);
            const int rx = int(QRandomGenerator::global()->bounded(qint64(x1), qint64(x2) + 1));
            const int ry = int(QRandomGenerator::global()->bounded(qint64(y1), qint64(y2) + 1));
            outDetail = QStringLiteral("(%1, %2)").arg(rx).arg(ry);
            return m_platform.input->moveMouse(rx, ry);
        }
        case ActionType::MouseClick:
        case ActionType::MouseDoubleClick: {
            if (!m_platform.input) return false;
            const bool dbl = (act.type == ActionType::MouseDoubleClick);
            const MouseButton btn = mouseButtonFromString(sp("button", QStringLiteral("left")));
            const QString sx = sp("x"), sy = sp("y");
            if (sx.isEmpty() != sy.isEmpty()) {
                outDetail = QStringLiteral("Both click coordinates are required");
                return false;
            }
            if (m_options.backgroundMode) {
                const QString winTitle = sp("windowTitle").trimmed();
                if (winTitle.isEmpty() || !m_platform.windows || sx.isEmpty()) return false;
                const uint64_t hwnd = backgroundTarget();
                if (!hwnd) return false;
                return m_platform.input->postBackgroundClick(hwnd, ip("x"), ip("y"), btn)
                    && (!dbl || m_platform.input->postBackgroundClick(hwnd, ip("x"), ip("y"), btn));
            }
            if (!sx.isEmpty()) {
                const QPoint pt = applyClickJitter(QPoint(ip("x"), ip("y")));
                if (!moveMouseHumanized(pt) || !waitScaled(10)) return false;
                emit visualHighlight(QRect(pt.x() - 14, pt.y() - 14, 28, 28), dbl ? QStringLiteral("DblClick") : QStringLiteral("Click"));
            } else {
                const QPoint cur = m_platform.input->cursorPos();
                emit visualHighlight(QRect(cur.x() - 14, cur.y() - 14, 28, 28), dbl ? QStringLiteral("DblClick") : QStringLiteral("Click"));
            }
            return m_platform.input->mouseClick(btn, dbl);
        }
        case ActionType::MouseDown:
            return mouseButton(mouseButtonFromString(sp("button", QStringLiteral("left"))), true);
        case ActionType::MouseUp:
            return mouseButton(mouseButtonFromString(sp("button", QStringLiteral("left"))), false);
        case ActionType::MouseScroll:
            return m_platform.input && m_platform.input->mouseScroll(ip("delta", -120));
        case ActionType::MouseDrag: {
            if (!m_platform.input) return false;
            const MouseButton btn = mouseButtonFromString(sp("button", QStringLiteral("left")));
            if (act.params.value(QStringLiteral("relative")).toBool()) {
                const QPoint start = m_platform.input->cursorPos();
                const int dx = act.params.contains(QStringLiteral("dx")) ? ip("dx") : ip("x2");
                const int dy = act.params.contains(QStringLiteral("dy")) ? ip("dy") : ip("y2");
                if (!mouseButton(btn, true) || !waitScaled(25)) return false;
                const bool moved = m_platform.input->moveMouse(start.x() + dx, start.y() + dy);
                if (!waitScaled(25)) return false;
                return mouseButton(btn, false) && moved;
            }
            if (!m_platform.input->moveMouse(ip("x1"), ip("y1")) || !waitScaled(15)
                || !mouseButton(btn, true) || !waitScaled(25)) return false;
            const bool moved = m_platform.input->moveMouse(ip("x2"), ip("y2"));
            if (!waitScaled(25)) return false;
            return mouseButton(btn, false) && moved;
        }

        // Keyboard
        case ActionType::KeyPress: {
            if (!m_platform.input) return false;
            const QString key = sp("key", QStringLiteral("Enter"));
            if (m_options.backgroundMode) {
                const QString title = sp("windowTitle").trimmed();
                if (!m_platform.windows || title.isEmpty() || act.params.value("ctrl").toBool() ||
                    act.params.value("alt").toBool() || act.params.value("shift").toBool()) return false;
                if(act.params.value("win").toBool() || act.params.value("scanCode").toBool())return false;
                const uint64_t hwnd = backgroundTarget();
                return hwnd && m_platform.input->postBackgroundKey(hwnd, key);
            }
            if(act.params.value("scanCode").toBool() || act.params.value("win").toBool())
                return m_platform.input->scanPress(key,act.params.value("alt").toBool(),act.params.value("ctrl").toBool(),
                    act.params.value("shift").toBool(),act.params.value("win").toBool());
            return m_platform.input->keyPress(key,
                                              act.params.value("alt").toBool(),
                                              act.params.value("ctrl").toBool(),
                                              act.params.value("shift").toBool());
        }
        case ActionType::KeyDown:
        case ActionType::KeyUp:{
            const bool down=act.type==ActionType::KeyDown;
            const auto name=sp("key","Shift");
            const auto token=name.trimmed().toUpper();
            if(m_scanKeys.contains(token) || (act.params.value("scanCode").toBool() && !m_heldKeys.contains(token))){
                if(!m_platform.input || !m_platform.input->scanKey(token,down))return false;
                if(down)m_scanKeys.insert(token);else m_scanKeys.remove(token);
                return true;
            }
            return key(token,down);
        }
        case ActionType::TypeText:
        case ActionType::PasteText: {
            const QString txt = sp("text");
            if(m_options.backgroundMode){
                const auto hwnd=backgroundTarget();
                if(!hwnd)return false;
                for(int pos=0;pos<txt.size();){
                    int len=std::min(128,int(txt.size())-pos);
                    if(pos+len<txt.size() && (txt[pos+len-1]=='\r' || txt.at(pos+len-1).isHighSurrogate()))--len;
                    if(!serviceEvents() || !m_platform.input->postBackgroundText(hwnd,txt.mid(pos,len)))return false;
                    pos+=len;
                }
                return true;
            }
            if(act.type==ActionType::TypeText)return m_platform.input && m_platform.input->typeText(txt);
            if (!m_platform.isDryRun && QGuiApplication::clipboard()) {
                QGuiApplication::clipboard()->setText(txt);
            }
#ifdef Q_OS_MACOS
            if (!key(QStringLiteral("Meta"), true)) return false;
            const bool pasted = m_platform.input->keyPress(QStringLiteral("V"));
            return key(QStringLiteral("Meta"), false) && pasted;
#else
            return m_platform.input && m_platform.input->keyPress(QStringLiteral("V"), false, true, false);
#endif
        }

        // Picture / Smart Click
        case ActionType::SearchPicture: {
            bool found = false;
            const bool click = act.params.value(QStringLiteral("clickOnFound"), true).toBool();
            const bool ok = executeSearchPicture(act, click, found, outDetail);
            if (!found) m_skipStepDelay = true;
            return ok;
        }

        // String / Text functions
        case ActionType::StringUppercase: {
            const QString var = act.params.value("var").toString();
            setVariable(var, sp("value").toUpper());
            return true;
        }
        case ActionType::StringLowercase: {
            const QString var = act.params.value("var").toString();
            setVariable(var, sp("value").toLower());
            return true;
        }
        case ActionType::StringRandom: {
            const QString var = act.params.value("var").toString();
            const int length = ip("length", 8);
            if (length < 0 || length > 1024 * 1024) {
                outDetail = QStringLiteral("Invalid random string length");
                return false;
            }
            setVariable(var, randomString(length));
            return true;
        }
        case ActionType::StringReplace: {
            const QString var = act.params.value("var").toString();
            QString val = sp("value");
            const QString search = sp("search");
            const QString replacement = sp("replace");
            if (search.isEmpty()) {
                outDetail = QStringLiteral("Search string cannot be empty");
                return false;
            }
            val.replace(search, replacement);
            setVariable(var, val);
            return true;
        }
        case ActionType::StringSubstring: {
            const QString var = act.params.value("var").toString();
            const std::u32string u32 = sp("value").toStdU32String();
            const int rawLen = ip("length", 4);
            int start = ip("start", 0);
            int len = rawLen;
            if (start < 0) {
                if (rawLen >= 0) len = std::max(0, rawLen + start);
                start = 0;
            }
            if (size_t(start) >= u32.size() || (rawLen >= 0 && len <= 0)) {
                setVariable(var, QString());
            } else if (rawLen < 0) {
                setVariable(var, QString::fromStdU32String(u32.substr(size_t(start))));
            } else {
                setVariable(var, QString::fromStdU32String(u32.substr(size_t(start), size_t(len))));
            }
            return true;
        }
        case ActionType::StringLength: {
            const QString var = act.params.value("var").toString();
            setVariable(var, QString::number(sp("value").toStdU32String().size()));
            return true;
        }
        case ActionType::StringRegexMatch: {
            const auto var = act.params.value("var").toString().trimmed();
            const auto pattern = sp("pattern");
            bool validGroup = false;
            const int group = sp("group", "0").toInt(&validGroup);
            QRegularExpression::PatternOptions options = QRegularExpression::UseUnicodePropertiesOption;
            if (!act.params.value("caseSensitive").toBool()) options |= QRegularExpression::CaseInsensitiveOption;
            const QRegularExpression regex(pattern, options);
            if (var.isEmpty() || pattern.isEmpty() || !regex.isValid() ||
                !validGroup || group < 0 || group > regex.captureCount()) {
                outDetail = !regex.isValid() ? regex.errorString() : QStringLiteral("Invalid regex parameters or group");
                return false;
            }
            const auto text = sp("value");
            const auto match = regex.match(text);
            if (!match.isValid()) {
                outDetail = QStringLiteral("Regular expression evaluation failed");
                return false;
            }
            setVariable(var, match.hasMatch() ? match.captured(group) : QString());
            return true;
        }

        // Control Flow
        case ActionType::IfVariableEquals:
        case ActionType::IfVariableNotEquals:
        case ActionType::IfVariableGreater:
        case ActionType::IfVariableLess:
        case ActionType::IfFileExists:
        case ActionType::IfWindowExists:
        case ActionType::IfPictureExists:
        case ActionType::IfStringContains:
        case ActionType::IfPixelColor:
        case ActionType::IfTextOnScreen: {
            bool cond = false;
            QString condErr;
            if (!evaluateCondition(act, cond, &condErr)) {
                outDetail = condErr.isEmpty() ? QStringLiteral("Failed to evaluate condition") : condErr;
                nextPcOverride = m_ifToEndIf.value(m_pc, m_pc) + 1;
                return false;
            }
            outDetail = cond ? QStringLiteral("true") : QStringLiteral("false");
            if (cond && !condErr.isEmpty()) {
                outDetail += QStringLiteral(" (") + condErr + QStringLiteral(")");
            }
            if (!cond) {
                if (m_ifToElse.contains(m_pc)) {
                    nextPcOverride = m_ifToElse.value(m_pc) + 1;
                } else {
                    nextPcOverride = m_ifToEndIf.value(m_pc, m_pc) + 1;
                }
            }
            return true;
        }
        case ActionType::Else:
            // Only reached when the IF branch executed; jump past END IF
            nextPcOverride = m_elseToEndIf.value(m_pc, m_pc) + 1;
            return true;
        case ActionType::Try: {
            TryFrame tf;
            tf.tryIndex = m_pc;
            tf.catchIndex = m_tryToCatch.value(m_pc, -1);
            tf.endIndex = m_tryToEndTry.value(m_pc, m_pc);
            tf.loopDepth = int(m_loopStack.size());
            m_tryStack.append(tf);
            return true;
        }
        case ActionType::Catch:
            // Only reached when TRY body succeeded without error; jump past END TRY
            if (!m_tryStack.isEmpty() && m_tryStack.last().catchIndex == m_pc) {
                m_tryStack.removeLast();
            }
            nextPcOverride = m_catchToEndTry.value(m_pc, m_pc) + 1;
            return true;
        case ActionType::EndTry:
            if (!m_tryStack.isEmpty() && m_tryStack.last().endIndex == m_pc) {
                m_tryStack.removeLast();
            }
            return true;
        case ActionType::Switch: {
            // A failed conversion also skips the entire block in continue-on-error mode.
            nextPcOverride = m_switchEnd.value(m_pc);
            const auto mode = act.params.value("comparison", "text").toString();
            auto selector = sp("value");
            if (!switchKey(selector, mode)) {
                outDetail = QStringLiteral("SWITCH expects an integer at step %1").arg(m_pc + 1);
                return false;
            }
            const auto branches = m_switchBranches.value(m_pc);
            for (int index : branches) {
                const auto& branch = m_script.actions.at(index);
                if (!branch.enabled) continue;
                if (branch.type == ActionType::Case) {
                    auto key = expandVariables(branch.params.value("value").toString());
                    if (!switchKey(key, mode)) {
                        outDetail = QStringLiteral("CASE expects an integer at step %1").arg(index + 1);
                        return false;
                    }
                    if (selector != key) continue;
                }
                nextPcOverride = index;
                break;
            }
            return true;
        }
        case ActionType::Case:
        case ActionType::Default:
        case ActionType::EndSwitch:
        case ActionType::EndIf:
        case ActionType::Label:
        case ActionType::Comment:
            return true;
        case ActionType::ForEach: {
            const QString name = sp("name", QStringLiteral("files")).trimmed();
            LoopFrame frame;
            frame.startIndex = m_pc;
            frame.endIndex = m_forToEndFor.value(m_pc, m_pc);
            frame.varName = act.params.value("var", "item").toString().trimmed();
            frame.indexVar = act.params.value("varIndex", "index").toString().trimmed();
            if (name.isEmpty() || frame.varName.isEmpty() || frame.indexVar == frame.varName ||
                !m_arrays.contains(name)) {
                nextPcOverride = frame.endIndex + 1;
                outDetail = !m_arrays.contains(name) ? QStringLiteral("Unknown array '%1'").arg(name)
                                                     : QStringLiteral("Invalid FOR EACH variables");
                return false;
            }
            frame.items = m_arrays.value(name);
            if (frame.items.isEmpty()) {
                nextPcOverride = frame.endIndex + 1;
                return true;
            }
            m_loopStack.append(frame);
            setVariable(frame.varName, frame.items.first());
            if (!frame.indexVar.isEmpty()) setVariable(frame.indexVar, QStringLiteral("0"));
            return true;
        }
        case ActionType::ForLoop: {
            const QString var = act.params.value("var", QStringLiteral("i")).toString();
            const auto mode = act.params.value("loopMode", "range").toString();
            const bool timed = mode == "time";
            const int duration = timed ? ip("durationMs") : 0;
            if ((mode != "range" && !timed) || (timed && duration <= 0)) {
                outDetail = QStringLiteral("Invalid FOR mode or duration (positive milliseconds required)");
                nextPcOverride = m_forToEndFor.value(m_pc, m_pc) + 1;
                return false;
            }
            bool startOk, endOk = true, stepOk;
            const double start = sp("start", QStringLiteral("1")).toDouble(&startOk);
            const double end = timed ? 0.0 : sp("end", QStringLiteral("5")).toDouble(&endOk);
            const double stepVal = sp("step", QStringLiteral("1")).toDouble(&stepOk);
            if (!startOk || !endOk || !stepOk || !std::isfinite(start) || !std::isfinite(end) ||
                !std::isfinite(stepVal) || start + stepVal == start) {
                outDetail = QStringLiteral("Invalid FOR range or increment");
                nextPcOverride = m_forToEndFor.value(m_pc, m_pc) + 1;
                return false;
            }

            const bool enter = (stepVal > 0) ? (start <= end) : (start >= end);
            if (!timed && !enter) {
                nextPcOverride = m_forToEndFor.value(m_pc, m_pc) + 1;
                return true;
            }
            LoopFrame frame;
            frame.startIndex = m_pc;
            frame.endIndex = m_forToEndFor.value(m_pc, m_pc);
            frame.varName = var;
            frame.current = start;
            frame.target = end;
            frame.step = stepVal;
            frame.durationMs = duration;
            m_loopStack.append(frame);
            setVariable(var, formatNumber(start));
            outDetail = QStringLiteral("%1=%2").arg(var, formatNumber(start));
            return true;
        }
        case ActionType::EndFor: {
            if (m_loopStack.isEmpty()) return true;
            LoopFrame& f = m_loopStack.last();
            if (!f.items.isEmpty()) {
                if (++f.iterationsDone >= f.items.size()) {
                    m_loopStack.removeLast();
                } else {
                    setVariable(f.varName, f.items.at(f.iterationsDone));
                    if (!f.indexVar.isEmpty()) setVariable(f.indexVar, QString::number(f.iterationsDone));
                    nextPcOverride = f.startIndex + 1;
                }
                return true;
            }
            // Finish an iteration as a unit (including any key/button release).
            // ContinueLoop reaches this same boundary, ExitLoop pops it directly.
            if (f.durationMs && activeTimeMs() - f.startedMs >= f.durationMs) {
                m_loopStack.removeLast();
                return true;
            }
            if (!std::isfinite(f.current + f.step) || f.current + f.step == f.current) {
                outDetail = QStringLiteral("FOR increment too small to advance the counter");
                m_loopStack.removeLast();
                return false;
            }
            f.current += f.step;
            const double tolerance = std::min(1e-9, std::abs(f.step) * 1e-6);
            const bool keepGoing = f.durationMs ||
                ((f.step > 0) ? (f.current <= f.target + tolerance) : (f.current >= f.target - tolerance));
            if (keepGoing) {
                setVariable(f.varName, formatNumber(f.current));
                nextPcOverride = f.startIndex + 1;
            } else {
                m_loopStack.removeLast();
            }
            return true;
        }
        case ActionType::ExitLoop: {
            if (m_loopStack.isEmpty()) return true;
            const LoopFrame f = m_loopStack.takeLast();
            while (!m_tryStack.isEmpty() && m_tryStack.last().tryIndex > f.startIndex) {
                m_tryStack.removeLast();
            }
            nextPcOverride = f.endIndex + 1;
            return true;
        }
        case ActionType::ContinueLoop: {
            if (m_loopStack.isEmpty()) return true;
            const LoopFrame& f = m_loopStack.last();
            while (!m_tryStack.isEmpty() && m_tryStack.last().tryIndex > f.startIndex) {
                m_tryStack.removeLast();
            }
            nextPcOverride = f.endIndex;
            return true;
        }
        case ActionType::Goto: {
            const QString target = sp("name").trimmed();
            if (!m_labels.contains(target)) {
                outDetail = QStringLiteral("Unknown label '%1'").arg(target);
                return false;
            }
            const int dest = m_labels.value(target);
            const int parent = m_parentLoop.at(dest);
            // Jumping into an inactive loop cannot establish its counter.
            int depth = int(m_loopStack.size());
            while (depth > 0 && m_loopStack.at(depth - 1).startIndex != parent) --depth;
            if (parent >= 0 && !depth) {
                outDetail = QStringLiteral("Cannot jump into an inactive loop");
                return false;
            }
            m_loopStack.resize(depth);
            while (!m_tryStack.isEmpty()) {
                const TryFrame& tf = m_tryStack.last();
                const int bodyEnd = (tf.catchIndex >= 0) ? tf.catchIndex : tf.endIndex;
                if (dest <= tf.tryIndex || dest >= bodyEnd) {
                    m_tryStack.removeLast();
                } else {
                    break;
                }
            }
            nextPcOverride = dest;
            return true;
        }

        // Variables & Math
        case ActionType::SetVariable:
            setVariable(act.params.value("var").toString(), sp("value"));
            return true;
        case ActionType::AddVariable: {
            const QString var = act.params.value("var").toString();
            const double cur = toDoubleOrZero(m_vars.value(var));
            const double rhs = toDoubleOrZero(sp("value", QStringLiteral("1")));
            setVariable(var, formatNumber(cur + rhs));
            return true;
        }
        case ActionType::SubVariable: {
            const QString var = act.params.value("var").toString();
            const double cur = toDoubleOrZero(m_vars.value(var));
            const double rhs = toDoubleOrZero(sp("value", QStringLiteral("1")));
            setVariable(var, formatNumber(cur - rhs));
            return true;
        }
        case ActionType::MulVariable: {
            const QString var = act.params.value("var").toString();
            const double cur = toDoubleOrZero(m_vars.value(var));
            const double rhs = toDoubleOrZero(sp("value", QStringLiteral("2")));
            setVariable(var, formatNumber(cur * rhs));
            return true;
        }
        case ActionType::DivVariable: {
            const QString var = act.params.value("var").toString();
            const double cur = toDoubleOrZero(m_vars.value(var));
            const double rhs = toDoubleOrZero(sp("value", QStringLiteral("2")));
            if (std::abs(rhs) < 1e-12) {
                outDetail = QStringLiteral("Division by zero");
                return false;
            }
            setVariable(var, formatNumber(cur / rhs));
            return true;
        }
        case ActionType::RandomNumber: {
            int mn = ip("min", 0), mx = ip("max", 100);
            if (mn > mx) std::swap(mn, mx);
            const int v = int(QRandomGenerator::global()->bounded(qint64(mn), qint64(mx) + 1));
            setVariable(act.params.value("var").toString(), QString::number(v));
            return true;
        }
        case ActionType::RemoveVariable:
            m_vars.remove(act.params.value("var").toString());
            emit variablesChanged(m_vars);
            return true;

        // Window
        case ActionType::SwitchToWindow: {
            if (!m_platform.windows) return false;
            const uint64_t hwnd = windowTarget(act,sp("title"));
            return hwnd != 0 && m_platform.windows->activateWindow(hwnd);
        }
        case ActionType::WaitForWindow: {
            bool matched=false;
            return waitWindow(act,matched,&outDetail);
        }
        case ActionType::CloseWindow: {
            if (!m_platform.windows) return false;
            const uint64_t hwnd = windowTarget(act,sp("title"));
            return hwnd != 0 && m_platform.windows->closeWindow(hwnd);
        }
        case ActionType::MinimizeWindow: {
            if (!m_platform.windows) return false;
            const uint64_t hwnd = windowTarget(act,sp("title"));
            return hwnd != 0 && m_platform.windows->minimizeWindow(hwnd);
        }
        case ActionType::MaximizeWindow: {
            if (!m_platform.windows) return false;
            const uint64_t hwnd = windowTarget(act,sp("title"));
            return hwnd != 0 && m_platform.windows->maximizeWindow(hwnd);
        }
        case ActionType::MoveResizeWindow: {
            if (!m_platform.windows) return false;
            const uint64_t hwnd = windowTarget(act,sp("title"));
            return hwnd != 0 && m_platform.windows->moveResizeWindow(hwnd, QRect(ip("x"), ip("y"), ip("w", 800), ip("h", 600)));
        }

        // File & Web
        case ActionType::OpenFileOrProgram: {
            const QString target = sp("path").trimmed();
            const bool waitClose = act.params.value("waitUntilClose", false).toBool();
            if (m_platform.isDryRun) {
                outDetail = QStringLiteral("[dry] open %1%2").arg(target, waitClose ? QStringLiteral(" (wait)") : QString());
                return true;
            }
            if (waitClose) {
                QProcess proc;
                proc.start(target, QStringList{});
                if (!proc.waitForStarted(5000)) {
                    outDetail = QStringLiteral("Cannot start program: %1").arg(proc.errorString());
                    return false;
                }
                while (proc.state() != QProcess::NotRunning) {
                    if (!serviceEvents()) {
                        proc.terminate();
                        if (!proc.waitForFinished(1000)) {
                            proc.kill();
                            proc.waitForFinished(1000);
                        }
                        return false;
                    }
                    if (proc.waitForFinished(50)) break;
                }
                outDetail = QStringLiteral("Exited with code %1").arg(proc.exitCode());
                return true;
            }
            return QDesktopServices::openUrl(QUrl::fromLocalFile(target));
        }
        case ActionType::OpenWebsite: {
            if (m_platform.isDryRun) { outDetail = QStringLiteral("[dry] url %1").arg(sp("url")); return true; }
            const QUrl url = QUrl::fromUserInput(sp("url"));
            if ((url.scheme() != "https" && url.scheme() != "http") || url.host().isEmpty()) return false;
            return QDesktopServices::openUrl(url);
        }
        case ActionType::CopyFile: {
            const QString src = sp("src"), dst = sp("dst");
            if (src.isEmpty() || dst.isEmpty()) return false;
            if (m_platform.isDryRun) {
                if (m_mockFiles.contains(dst)) return false;
                m_mockFiles.insert(dst, m_mockFiles.value(src));
                return true;
            }
            // Never remove an existing destination before attempting a copy.
            QFile file(src);
            if (file.copy(dst)) return true;
            outDetail = file.errorString();
            return false;
        }
        case ActionType::DeleteFile: {
            const QString path = sp("path");
            if (path.isEmpty()) return false;
            if (m_platform.isDryRun) {
                m_mockFiles.remove(path);
                return true;
            }
            QFile file(path);
            if (QFileInfo(file).isFile() && file.moveToTrash()) return true;
            outDetail = QStringLiteral("Cannot move file to trash: %1").arg(path);
            return false;
        }
        case ActionType::WriteFile: {
            const QString path = sp("path");
            if (path.isEmpty()) return false;
            const bool append = act.params.value("append", false).toBool();
            const QString text = sp("text");
            if (m_platform.isDryRun) {
                if (append) m_mockFiles[path] += text;
                else m_mockFiles.insert(path, text);
                return true;
            }
            const QByteArray data = text.toUtf8();
            if (append) {
                QFile f(path);
                if (f.open(QIODevice::WriteOnly | QIODevice::Append) &&
                    f.write(data) == data.size() && f.flush()) return true;
                outDetail = f.errorString();
                return false;
            }
            QSaveFile f(path);
            if (f.open(QIODevice::WriteOnly) && f.write(data) == data.size() && f.commit()) return true;
            outDetail = f.errorString();
            return false;
        }
        case ActionType::WaitForFile: {
            const QString path = sp("path");
            const bool disappear = act.params.value("disappear").toBool();
            bool timeoutOk = false, stableOk = false;
            const int timeout = sp("timeoutMs", QStringLiteral("10000")).toInt(&timeoutOk);
            const int stable = sp("stableMs", QStringLiteral("0")).toInt(&stableOk);
            if (path.trimmed().isEmpty() || path.contains(QChar::Null) || !timeoutOk || timeout < 0 ||
                (!disappear && (!stableOk || stable < 0 || stable > timeout))) {
                outDetail = QStringLiteral("Invalid file path, timeout or stability interval");
                return false;
            }
            if (m_platform.isDryRun) {
                if (m_mockFiles.contains(path) != disappear) return true;
                outDetail = QStringLiteral("Mock file condition not met: %1").arg(path);
                return false;
            }
            qint64 start = -1, unchangedSince = -1, size = -1;
            QDateTime modified;
            for (;;) {
                const QFileInfo file(path);
                const qint64 now = activeTimeMs();
                if (start < 0) start = now;
                if (disappear) {
                    if (!file.exists()) return true;
                } else if (file.isFile()) {
                    if (unchangedSince < 0 || size != file.size() || modified != file.lastModified()) {
                        unchangedSince = now;
                        size = file.size();
                        modified = file.lastModified();
                    }
                    if (now - unchangedSince >= stable) return true;
                } else {
                    unchangedSince = -1;
                }
                const qint64 remaining = timeout - (now - start);
                if (remaining <= 0) {
                    outDetail = QStringLiteral("File wait timed out: %1").arg(path);
                    return false;
                }
                if (!waitInterval(int(qMin<qint64>(50, remaining)))) return false;
            }
        }
        case ActionType::GetFileInfo: {
            const QString path = sp("path");
            const QString var = act.params.value("var", "fileName").toString().trimmed();
            const QString property = act.params.value("property", "name").toString();
            const QFileInfo file(path);
            if (path.trimmed().isEmpty() || path.contains(QChar::Null) || var.isEmpty() ||
                !(m_platform.isDryRun ? m_mockFiles.contains(path) : file.isFile())) {
                outDetail = QStringLiteral("Missing file or invalid output variable: %1").arg(path);
                return false;
            }
            QString value;
            if (property == "name") value = file.fileName();
            else if (property == "stem") value = file.completeBaseName();
            else if (property == "extension") value = file.suffix();
            else if (property == "folder") value = file.path();
            else if (property == "size")
                value = QString::number(m_platform.isDryRun ? m_mockFiles.value(path).toUtf8().size() : file.size());
            else {
                outDetail = QStringLiteral("Unknown file property '%1'").arg(property);
                return false;
            }
            setVariable(var, value);
            return true;
        }
        case ActionType::FindFiles: {
            const auto path = sp("path");
            const auto mask = sp("mask", "*");
            const auto name = sp("name").trimmed();
            if (path.trimmed().isEmpty() || path.contains(QChar::Null) || mask.trimmed().isEmpty() ||
                mask.contains('/') || mask.contains('\\') || name.isEmpty()) {
                outDetail = QStringLiteral("A folder, filename mask and array name are required");
                return false;
            }
            const auto sensitivity = act.params.value("caseSensitive").toBool() ? Qt::CaseSensitive : Qt::CaseInsensitive;
            const auto filter = QRegularExpression::fromWildcard(mask, sensitivity);
            if (!filter.isValid()) {
                outDetail = QStringLiteral("Invalid file mask");
                return false;
            }
            const auto folder = QDir::cleanPath(QDir::fromNativeSeparators(path));
            const bool recursive = act.params.value("recursive", false).toBool();
            QStringList result;
            if (m_platform.isDryRun) {
                // Compare paths lexically. Preserve the exact key for subsequent
                // operations on this simulated file, including native separators.
                for (auto it=m_mockFiles.cbegin(); it!=m_mockFiles.cend(); ++it) {
                    const QFileInfo info(QDir::cleanPath(QDir::fromNativeSeparators(it.key())));
                    const bool inDir = (info.path() == folder) || (recursive && info.path().startsWith(folder + QLatin1Char('/')));
                    if (inDir && filter.match(info.fileName()).hasMatch())
                        result.append(it.key());
                }
            } else {
                const QDir directory(folder);
                if (!directory.exists() || !directory.isReadable()) {
                    outDetail = QStringLiteral("Cannot read directory: %1").arg(path);
                    return false;
                }
                if (recursive) {
                    QDirIterator it(folder, QDir::Files | QDir::Hidden | QDir::NoSymLinks, QDirIterator::Subdirectories);
                    while (it.hasNext()) {
                        const QString fp = it.next();
                        if (filter.match(QFileInfo(fp).fileName()).hasMatch()) result.append(fp);
                    }
                } else {
                    const auto files = directory.entryList(QDir::Files | QDir::Hidden | QDir::NoSymLinks, QDir::NoSort);
                    for (const auto& file : files)
                        if (filter.match(file).hasMatch()) result.append(directory.filePath(file));
                }
            }
            result.sort(Qt::CaseSensitive);
            m_arrays.insert(name, result);
            const auto lenVar = act.params.value("varLen").toString().trimmed();
            setVariable(lenVar.isEmpty() ? name + "_len" : lenVar, QString::number(result.size()));
            outDetail = QStringLiteral("%1 files").arg(result.size());
            return true;
        }
        case ActionType::ReadFileToVar: {
            const QString path = sp("path");
            const QString varName = act.params.value("var").toString();
            if (path.isEmpty()) return false;
            if (m_platform.isDryRun) {
                setVariable(varName, m_mockFiles.value(path));
                return true;
            }
            QFile f(path);
            if (!f.open(QIODevice::ReadOnly)) { outDetail = f.errorString(); return false; }
            const QByteArray data = f.readAll();
            if (f.error() != QFileDevice::NoError) { outDetail = f.errorString(); return false; }
            setVariable(varName, QString::fromUtf8(data));
            return true;
        }

        // System
        case ActionType::Delay: {
            bool valid=false;
            int ms=sp("ms",QString::number(act.delayMs)).toInt(&valid);
            if(!valid || ms<0){outDetail="Invalid delay";return false;}
            if(act.params.value("randomDelay").toBool())ms=int(QRandomGenerator::global()->bounded(qint64(0),qint64(ms)+1));
            const int after=ip("afterMs",0);
            if(after<0)return false;
            return waitScaled(ms) && (!after || waitScaled(after));
        }
        case ActionType::MessageBox: {
            const QString txt = sp("text");
            emitLog(QStringLiteral("[MSG] %1").arg(txt));
            if (m_messageHandler && !m_platform.isDryRun) m_messageHandler(txt, std::clamp(ip("timeoutMs",0),0,86400000));
            return true;
        }
        case ActionType::Beep:
            if (!m_platform.isDryRun) emit beepRequested();
            return true;
        case ActionType::RunCommand: {
            const QString cmd = sp("command");
            auto output=act.params.value("var").toString().trimmed();
            if (m_platform.isDryRun) {
                if(!output.isEmpty())setVariable(output,{});
                outDetail = QStringLiteral("[dry] cmd: %1").arg(cmd);
                return true;
            }
            auto args = QProcess::splitCommand(cmd);
            if (args.isEmpty()) return false;
            const QString executable = args.takeFirst();
            if(output.isEmpty())return QProcess::startDetached(executable, args);
            const int limit=ip("timeoutMs",30000);
            if(limit<0 || limit>86400000)return false;
            QProcess child;
            child.setProcessChannelMode(QProcess::MergedChannels);
            child.start(executable,args,QIODevice::ReadOnly);
            if(!child.waitForStarted(3000)){outDetail=child.errorString();return false;}
            const auto start=activeTimeMs();
            QByteArray bytes;
            while(true){
                const bool done=child.waitForFinished(25) || child.state()==QProcess::NotRunning;
                bytes+=child.readAll();
                if(bytes.size()>8*1024*1024 || !serviceEvents() || (limit && activeTimeMs()-start>=limit)){
                    child.kill();
                    child.waitForFinished(1000);
                    outDetail="Command stopped, timed out or exceeded 8 MiB";
                    return false;
                }
                if(done)break;
            }
            setVariable(output,QString::fromUtf8(bytes));
            outDetail=QStringLiteral("Exit code %1").arg(child.exitCode());
            return child.exitStatus()==QProcess::NormalExit && child.exitCode()==0;
        }
        case ActionType::SetClipboard:
            if (m_platform.isDryRun) m_mockClipboard = sp("text");
            else if (auto* cb = QGuiApplication::clipboard()) cb->setText(sp("text"));
            else return false;
            return true;
        case ActionType::GetClipboard:
            if (m_platform.isDryRun) setVariable(act.params.value("var").toString(), m_mockClipboard);
            else if (auto* cb = QGuiApplication::clipboard()) setVariable(act.params.value("var").toString(), cb->text());
            else return false;
            return true;
        case ActionType::StopScript:
            for(auto* frame=this;frame;frame=frame->m_caller)frame->stop();
            return true;

        // Extended Mouse & Pixel Vision
        case ActionType::MouseMoveSmooth: {
            if (!m_platform.input) return false;
            const QPoint to(ip("x"), ip("y"));
            const int dur = std::clamp(ip("durationMs", 250), 0, 60000);
            if (m_options.humanizeMouse && !m_platform.isDryRun) {
                return moveMouseHumanized(to, dur);
            }
            const QPoint from = m_platform.input->cursorPos();
            const int steps = m_platform.isDryRun ? 4 : std::clamp(dur / 12, 1, 240);
            const int stepDelay = steps > 0 ? (dur / steps) : 0;
            for (int s = 1; s <= steps; ++s) {
                const double t = double(s) / double(steps);
                // Cubic smoothstep ease-in-out
                const double u = t * t * (3.0 - 2.0 * t);
                const int cx = int(std::lround(from.x() + (to.x() - from.x()) * u));
                const int cy = int(std::lround(from.y() + (to.y() - from.y()) * u));
                if (!m_platform.input->moveMouse(cx, cy)) return false;
                if (s < steps && stepDelay > 0 && !waitScaled(stepDelay)) return false;
            }
            return true;
        }
        case ActionType::GetCursorPos: {
            if (!m_platform.input) return false;
            const QPoint pos = m_platform.input->cursorPos();
            const QString vx = act.params.value("varX", QStringLiteral("cx")).toString().trimmed();
            const QString vy = act.params.value("varY", QStringLiteral("cy")).toString().trimmed();
            if (!vx.isEmpty()) m_vars.insert(vx, QString::number(pos.x()));
            if (!vy.isEmpty()) m_vars.insert(vy, QString::number(pos.y()));
            emit variablesChanged(m_vars);
            outDetail = QStringLiteral("(%1, %2)").arg(pos.x()).arg(pos.y());
            return true;
        }
        case ActionType::SaveScreenshot: {
            const auto path = sp("path");
            if (!path.endsWith(".png", Qt::CaseInsensitive) || path.contains(QChar::Null)) {
                outDetail = QStringLiteral("A PNG screenshot path is required");
                return false;
            }
            const auto replace = act.params.value("overwrite");
            const bool overwrite = replace.typeId() == QMetaType::Bool && replace.toBool();
            if (m_platform.isDryRun && !overwrite && m_mockFiles.contains(path)) {
                outDetail = QStringLiteral("Screenshot file already exists: %1").arg(path);
                return false;
            }
            QRect area = m_platform.screen ? m_platform.screen->virtualScreenGeometry() : QRect();
            if (area.isEmpty()) {
                outDetail = QStringLiteral("No screen available for screenshot");
                return false;
            }
            if (act.params.value("useRegion").toBool()) {
                bool xOk, yOk, wOk, hOk;
                const int x = sp("x").toInt(&xOk), y = sp("y").toInt(&yOk);
                const int w = sp("w").toInt(&wOk), h = sp("h").toInt(&hOk);
                // Empty rectangles implicitly request the whole desktop on
                // several backends. Validate before constructing the rectangle.
                if (!xOk || !yOk || !wOk || !hOk || w <= 0 || h <= 0 ||
                    x < area.left() || y < area.top() || qint64(x) + w - 1 > area.right() ||
                    qint64(y) + h - 1 > area.bottom()) {
                    outDetail = QStringLiteral("Invalid screenshot region or region outside desktop");
                    return false;
                }
                area = QRect(x, y, w, h);
            }
            const auto image = m_platform.screen->capture(area);
            const auto png = VisionEngine::encodePng(image);
            if (png.isEmpty()) {
                outDetail = QStringLiteral("Could not capture or encode screenshot");
                return false;
            }
            if (!serviceEvents()) return false;
            if (m_platform.isDryRun) {
                // The in-memory file map holds strings. Latin-1 maps all byte
                // values one-to-one, including embedded zeros in PNG chunks.
                m_mockFiles.insert(path, QString::fromLatin1(png));
            } else if (overwrite) {
                QSaveFile file(path);
                if (!file.open(QIODevice::WriteOnly) || file.write(png) != png.size() || !file.commit()) {
                    outDetail = file.errorString();
                    return false;
                }
            } else {
                QFile file(path);
                if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
                    outDetail = file.errorString();
                    return false;
                }
                if (file.write(png) != png.size() || !file.flush()) {
                    outDetail = file.errorString();
                    file.remove();
                    return false;
                }
            }
            outDetail = QStringLiteral("Screenshot %1x%2 -> %3").arg(image.width()).arg(image.height()).arg(path);
            return true;
        }
        case ActionType::GetPixelColor: {
            if (!m_platform.screen) return false;
            const QString var = act.params.value("var").toString().trimmed();
            if (var.isEmpty()) return false;
            const QImage px = m_platform.screen->capture(QRect(ip("x"), ip("y"), 1, 1));
            if (px.isNull()) return false;
            const QString hex = px.pixelColor(0, 0).name().toUpper();
            setVariable(var, hex);
            outDetail = hex;
            return true;
        }
        case ActionType::SearchPixelColor:
            return executeSearchPixelColor(act, outDetail);

        // WHILE Loop
        case ActionType::WhileLoop: {
            const QString var = act.params.value("var").toString();
            const QString lhs = var.isEmpty() ? sp("lhs") : m_vars.value(var);
            const QString op = act.params.value("op", QStringLiteral("==")).toString().trimmed();
            const QString rhs = sp("value");
            const bool cs = act.params.value("caseSensitive", true).toBool();
            const int maxIter = std::max(0, ip("maxIterations", 100000));

            const bool alreadyOnTop = !m_loopStack.isEmpty() && m_loopStack.last().isWhile &&
                                      m_loopStack.last().startIndex == m_pc;
            bool cond = false;
            QString err;
            if (!evaluateComparison(lhs, op, rhs, cs, cond, &err)) {
                if (alreadyOnTop) m_loopStack.removeLast();
                outDetail = err;
                nextPcOverride = m_forToEndFor.value(m_pc, m_pc) + 1;
                return false;
            }
            outDetail = cond ? QStringLiteral("true") : QStringLiteral("false");
            if (!cond) {
                if (alreadyOnTop) m_loopStack.removeLast();
                nextPcOverride = m_forToEndFor.value(m_pc, m_pc) + 1;
                return true;
            }
            if (alreadyOnTop) {
                const LoopFrame& cur = m_loopStack.last();
                if (cur.maxIterations > 0 && cur.iterationsDone >= cur.maxIterations) {
                    outDetail = QStringLiteral("WHILE loop exceeded maxIterations (%1)").arg(cur.maxIterations);
                    m_loopStack.removeLast();
                    nextPcOverride = m_forToEndFor.value(m_pc, m_pc) + 1;
                    return false;
                }
            } else {
                LoopFrame frame;
                frame.startIndex = m_pc;
                frame.endIndex = m_forToEndFor.value(m_pc, m_pc);
                frame.isWhile = true;
                frame.maxIterations = maxIter;
                frame.iterationsDone = 0;
                m_loopStack.append(frame);
            }
            return true;
        }
        case ActionType::EndWhile: {
            if (m_loopStack.isEmpty() || !m_loopStack.last().isWhile) return true;
            LoopFrame& f = m_loopStack.last();
            ++f.iterationsDone;
            nextPcOverride = f.startIndex;
            return true;
        }

        // Expressions, Arrays, JSON, CSV & Sub-scripts
        case ActionType::EvalExpression: {
            const QString var = act.params.value("var").toString().trimmed();
            if (var.isEmpty()) { outDetail = QStringLiteral("Target variable required"); return false; }
            const QString expr = sp("expr");
            QString err;
            const auto res = ExpressionEvaluator::evaluate(expr, &err);
            if (!res) {
                outDetail = err;
                return false;
            }
            const QString formatted = ExpressionEvaluator::formatNumber(*res);
            setVariable(var, formatted);
            outDetail = QStringLiteral("%1 = %2").arg(var, formatted);
            return true;
        }
        case ActionType::ArraySplit: {
            const QString arrName = sp("name").trimmed();
            if (arrName.isEmpty()) { outDetail = QStringLiteral("Array name required"); return false; }
            const QString text = sp("value");
            QString delim = sp("delimiter", QStringLiteral(","));
            if (delim == QStringLiteral("\\n")) delim = QStringLiteral("\n");
            else if (delim == QStringLiteral("\\t")) delim = QStringLiteral("\t");
            if (delim.isEmpty()) { outDetail = QStringLiteral("Delimiter cannot be empty"); return false; }
            const bool skipEmpty = act.params.value("skipEmpty", false).toBool();
            const QStringList parts = text.split(delim, skipEmpty ? Qt::SkipEmptyParts : Qt::KeepEmptyParts);
            m_arrays.insert(arrName, parts);
            const QString lenVar = act.params.value("varLen").toString().trimmed();
            setVariable(lenVar.isEmpty() ? (arrName + QStringLiteral("_len")) : lenVar, QString::number(parts.size()));
            outDetail = QStringLiteral("%1 items").arg(parts.size());
            return true;
        }
        case ActionType::ArrayJoin: {
            const QString arrName = sp("name").trimmed();
            const QString var = act.params.value("var").toString().trimmed();
            if (arrName.isEmpty() || var.isEmpty()) return false;
            QString delim = sp("delimiter", QStringLiteral(","));
            if (delim == QStringLiteral("\\n")) delim = QStringLiteral("\n");
            else if (delim == QStringLiteral("\\t")) delim = QStringLiteral("\t");
            setVariable(var, m_arrays.value(arrName).join(delim));
            return true;
        }
        case ActionType::ArrayGet: {
            const QString arrName = sp("name").trimmed();
            const QString var = act.params.value("var").toString().trimmed();
            if (arrName.isEmpty() || var.isEmpty()) return false;
            bool idxOk = false;
            const int idx = sp("index", QStringLiteral("0")).toInt(&idxOk);
            const auto arrIt = m_arrays.constFind(arrName);
            const int arrSize = (arrIt == m_arrays.constEnd()) ? 0 : int(arrIt->size());
            if (!idxOk || idx < 0 || idx >= arrSize) {
                outDetail = QStringLiteral("Array '%1' index %2 out of bounds (size %3)").arg(arrName).arg(idx).arg(arrSize);
                return false;
            }
            setVariable(var, arrIt->at(idx));
            return true;
        }
        case ActionType::ArraySet: {
            const QString arrName = sp("name").trimmed();
            if (arrName.isEmpty()) return false;
            const QString val = sp("value");
            const QString rawIdx = sp("index", QStringLiteral("-1")).trimmed();
            QStringList& list = m_arrays[arrName];
            if (rawIdx.isEmpty() || rawIdx.compare(QStringLiteral("append"), Qt::CaseInsensitive) == 0) {
                list.append(val);
            } else {
                bool idxOk = false;
                const int idx = rawIdx.toInt(&idxOk);
                if (!idxOk || idx < -1 || idx > 1000000) {
                    outDetail = QStringLiteral("Invalid array index '%1'").arg(rawIdx);
                    return false;
                }
                if (idx == -1 || idx == list.size()) {
                    list.append(val);
                } else {
                    while (list.size() <= idx) list.append(QString());
                    list[idx] = val;
                }
            }
            setVariable(arrName + QStringLiteral("_len"), QString::number(list.size()));
            return true;
        }
        case ActionType::JsonGet: {
            const QString var = act.params.value("var").toString().trimmed();
            const QString jsonSrc = sp("json");
            const QString jpath = sp("path");
            if (var.isEmpty()) return false;
            QJsonParseError perr;
            const QJsonDocument doc = QJsonDocument::fromJson(jsonSrc.toUtf8(), &perr);
            if (perr.error != QJsonParseError::NoError) {
                outDetail = QStringLiteral("Invalid JSON: %1").arg(perr.errorString());
                return false;
            }
            QVector<JsonStep> steps;
            if (!parseJsonPath(jpath, steps)) {
                outDetail = QStringLiteral("Invalid JSON path '%1'").arg(jpath);
                return false;
            }
            const QJsonValue rootVal = doc.isArray() ? QJsonValue(doc.array()) : QJsonValue(doc.object());
            QJsonValue extracted;
            if (!resolveJsonValue(rootVal, steps, extracted)) {
                outDetail = QStringLiteral("JSON path '%1' not found").arg(jpath);
                return false;
            }
            if (extracted.isString()) setVariable(var, extracted.toString());
            else if (extracted.isBool()) setVariable(var, extracted.toBool() ? QStringLiteral("true") : QStringLiteral("false"));
            else if (extracted.isDouble()) {
                const QVariant varVal = extracted.toVariant();
                if (varVal.typeId() == QMetaType::LongLong) {
                    setVariable(var, QString::number(varVal.toLongLong()));
                } else if (varVal.typeId() == QMetaType::ULongLong) {
                    setVariable(var, QString::number(varVal.toULongLong()));
                } else {
                    setVariable(var, formatNumber(extracted.toDouble()));
                }
            }
            else if (extracted.isNull() || extracted.isUndefined()) setVariable(var, QString());
            else if (extracted.isArray()) setVariable(var, QString::fromUtf8(QJsonDocument(extracted.toArray()).toJson(QJsonDocument::Compact)));
            else setVariable(var, QString::fromUtf8(QJsonDocument(extracted.toObject()).toJson(QJsonDocument::Compact)));
            return true;
        }
        case ActionType::JsonSet: {
            const QString var = act.params.value("var").toString().trimmed();
            const QString jpath = sp("path");
            if (var.isEmpty()) return false;
            QVector<JsonStep> steps;
            if (!parseJsonPath(jpath, steps)) {
                outDetail = QStringLiteral("Invalid JSON path '%1'").arg(jpath);
                return false;
            }
            QJsonValue rootVal = QJsonObject{};
            const QString existing = m_vars.value(var).trimmed();
            if (!existing.isEmpty()) {
                QJsonParseError perr;
                const QJsonDocument doc = QJsonDocument::fromJson(existing.toUtf8(), &perr);
                if (perr.error != QJsonParseError::NoError) {
                    outDetail = QStringLiteral("Variable '%1' does not contain valid JSON").arg(var);
                    return false;
                }
                rootVal = doc.isArray() ? QJsonValue(doc.array()) : QJsonValue(doc.object());
            } else if (steps.first().index >= 0) {
                rootVal = QJsonArray{};
            }
            bool ok = true;
            const QJsonValue updated = assignJsonRecursive(rootVal, steps, 0, parseJsonScalarOrDoc(sp("value")), ok);
            if (!ok) {
                outDetail = QStringLiteral("JSON assignment out of bounds");
                return false;
            }
            const QByteArray encoded = updated.isArray()
                ? QJsonDocument(updated.toArray()).toJson(QJsonDocument::Compact)
                : QJsonDocument(updated.toObject()).toJson(QJsonDocument::Compact);
            setVariable(var, QString::fromUtf8(encoded));
            return true;
        }
        case ActionType::CsvReadColumn:
        case ActionType::CsvReadCell: {
            const bool column = act.type == ActionType::CsvReadColumn;
            const QString path = sp("path");
            const QString var = column ? sp("name", QStringLiteral("items")).trimmed()
                                       : act.params.value("var").toString().trimmed();
            bool rOk = true, cOk = false;
            const int row = column ? 0 : sp("row", QStringLiteral("0")).toInt(&rOk);
            const int col = sp("col", QStringLiteral("0")).toInt(&cOk);
            if (path.isEmpty() || path.contains(QChar::Null) || var.isEmpty() || !rOk || !cOk || row < 0 || col < 0) {
                outDetail = QStringLiteral("Invalid CSV read parameters");
                return false;
            }
            QString raw;
            if (m_platform.isDryRun) {
                if (!m_mockFiles.contains(path)) {
                    outDetail = QStringLiteral("Mock CSV '%1' not found").arg(path);
                    return false;
                }
                raw = m_mockFiles.value(path);
            } else {
                if (!QFileInfo(path).isFile()) {
                    outDetail = QStringLiteral("CSV file not found: %1").arg(path);
                    return false;
                }
                QFile f(path);
                if (!f.open(QIODevice::ReadOnly)) { outDetail = f.errorString(); return false; }
                raw = QString::fromUtf8(f.readAll());
            }
            const QChar delim = resolveDelimiterChar(sp("delimiter", QStringLiteral(",")));
            const auto table = parseCsvTable(raw, delim);
            if (column) {
                const bool skipEmpty = act.params.value("skipEmpty").toBool();
                QStringList values;
                for (qsizetype i = act.params.value("skipHeader").toBool() ? 1 : 0; i < table.size(); ++i) {
                    const auto& cells = table.at(i);
                    if (col >= cells.size()) {
                        outDetail = QStringLiteral("CSV row %1 has no column %2").arg(i).arg(col);
                        return false;
                    }
                    if (!skipEmpty || !cells.at(col).isEmpty()) values.append(cells.at(col));
                }
                m_arrays.insert(var, values);
                setVariable(var + "_len", QString::number(values.size()));
                return true;
            }
            if (row >= table.size() || col >= table.at(row).size()) {
                outDetail = QStringLiteral("CSV cell [%1, %2] out of bounds").arg(row).arg(col);
                return false;
            }
            setVariable(var, table.at(row).at(col));
            return true;
        }
        case ActionType::CsvWriteCell: {
            const QString path = sp("path");
            bool rOk = false, cOk = false;
            const int row = sp("row", QStringLiteral("0")).toInt(&rOk);
            const int col = sp("col", QStringLiteral("0")).toInt(&cOk);
            if (path.isEmpty() || !rOk || !cOk || row < 0 || col < 0 || row > 100000 || col > 10000) {
                outDetail = QStringLiteral("Invalid CSV write parameters");
                return false;
            }
            QString raw;
            if (m_platform.isDryRun) {
                raw = m_mockFiles.value(path);
            } else if (QFile::exists(path)) {
                QFile f(path);
                if (!f.open(QIODevice::ReadOnly)) { outDetail = f.errorString(); return false; }
                raw = QString::fromUtf8(f.readAll());
            }
            const QChar delim = resolveDelimiterChar(sp("delimiter", QStringLiteral(",")));
            auto table = parseCsvTable(raw, delim);
            while (table.size() <= row) table.append(QStringList{});
            while (table[row].size() <= col) table[row].append(QString());
            table[row][col] = sp("value");
            const QString serialized = serializeCsvTable(table, delim);
            if (m_platform.isDryRun) {
                m_mockFiles.insert(path, serialized);
                return true;
            }
            QSaveFile out(path);
            const QByteArray utf8 = serialized.toUtf8();
            if (out.open(QIODevice::WriteOnly) && out.write(utf8) == utf8.size() && out.commit()) return true;
            outDetail = out.errorString();
            return false;
        }
        case ActionType::CallScript: {
            return runSubscript(sp("path").trimmed(), sp("argument"),
                                act.params.value("var").toString().trimmed(),
                                m_debugMode && m_stepIntoRequested, outDetail);
        }

        case ActionType::ReadScreenText:
        case ActionType::ClickText: {
            bool ignoredCond = false;
            return executeOcrAction(act, ignoredCond, outDetail);
        }
        case ActionType::ClickUiElement:
        case ActionType::GetUiElementText:
        case ActionType::WaitUiElement:
            return executeUiAutomationAction(act, outDetail);
        case ActionType::HttpRequest:
            return executeHttpRequest(act, outDetail);
        case ActionType::SendNotification:
            return executeSendNotification(act, outDetail);

#define AMK_ACTION(id, schema) case ActionType::id:
#include "core/DataActions.inc"
#undef AMK_ACTION
            return executeData(act,outDetail);
        case ActionType::PlayRecord:
            return executePlayRecord(act, outDetail);
    }
    outDetail = QStringLiteral("Unsupported action");
    return false;
}

bool ScriptEngine::runSubscript(const QString& rawPath, const QString& argument, const QString& returnVar,
                                bool allowStepInto, QString& outDetail) {
    if (m_callDepth >= 16) {
        outDetail = QStringLiteral("Maximum CallScript recursion depth (16) exceeded");
        return false;
    }
    QString path = rawPath.trimmed();
    if (path.isEmpty()) {
        outDetail = QStringLiteral("Sub-script path required");
        return false;
    }
    if (!m_baseDir.isEmpty() && QFileInfo(path).isRelative()) {
        const QString candidate = QDir(m_baseDir).filePath(path);
        if ((m_platform.isDryRun && m_mockFiles.contains(candidate)) || QFileInfo::exists(candidate)) {
            path = candidate;
        }
    }
    Script subScript;
    QString loadErr;
    if (m_platform.isDryRun && m_mockFiles.contains(path)) {
        if (!ScriptIO::deserializeFromJson(m_mockFiles.value(path).toUtf8(), subScript, &loadErr)) {
            outDetail = loadErr;
            return false;
        }
    } else if (!ScriptIO::loadFromFile(path, subScript, &loadErr)) {
        outDetail = loadErr;
        return false;
    }

    PlayOptions subOpts = m_options;
    subOpts.repeatCount = 1;
    subOpts.repeatMinutes = 0;
    subOpts.repeatSeconds = 0; // serviceEvents checks the caller's deadline.
    auto configureSub = [&](ScriptEngine& sub) {
        sub.m_callDepth = m_callDepth + 1;
        sub.m_caller = this;
        sub.setScriptArgument(argument);
        sub.m_preserveStateOnPrepare = true;
        sub.m_vars = m_vars;
        sub.m_arrays = m_arrays;
        sub.m_mockFiles = m_mockFiles;
        sub.m_mockClipboard = m_mockClipboard;
        sub.m_secretCache = m_secretCache;
        sub.m_secretMissing = m_secretMissing;
        sub.m_secretValues = m_secretValues;
        sub.m_formHandler = m_formHandler;
        sub.m_inputHandler = m_inputHandler;
        sub.m_data = m_data;
        sub.m_lastBmpRegion = m_lastBmpRegion;
        sub.m_baseDir = QFileInfo(path).absolutePath();
        sub.setMessageHandler(m_messageHandler);
    };
    const QString subName = QFileInfo(path).fileName();
    if (allowStepInto) {
        auto subPtr = std::make_unique<ScriptEngine>(m_platform);
        configureSub(*subPtr);
        connect(subPtr.get(), &ScriptEngine::logMessage, this, [this, subName](const QString& msg) {
            emitLog(QStringLiteral("[%1] %2").arg(subName, msg));
        });
        connect(subPtr.get(), &ScriptEngine::beepRequested, this, &ScriptEngine::beepRequested);
        connect(subPtr.get(), &ScriptEngine::visualHighlight, this, &ScriptEngine::visualHighlight);
        connect(subPtr.get(), &ScriptEngine::notificationRequested, this, &ScriptEngine::notificationRequested);
        connect(subPtr.get(), &ScriptEngine::variablesChanged, this, [this](const QMap<QString, QString>& vars) {
            m_vars = vars;
            emit variablesChanged(m_vars);
        });
        connect(subPtr.get(), &ScriptEngine::breakpointHit, this, [this](int) {
            setPaused(true);
            emit breakpointHit(m_subCallPc);
        });
        subPtr->prepare(subScript, subOpts, true);
        if (subPtr->state() == EngineState::Error) {
            outDetail = QStringLiteral("Sub-script '%1' failed: %2").arg(subName, subPtr->lastError());
            return false;
        }
        m_subEngine = std::move(subPtr);
        m_subReturnVar = returnVar.trimmed();
        m_subScriptName = subName;
        m_subCallPc = m_pc;
        m_skipStepDelay = true;
        outDetail = QStringLiteral("Stepping into %1").arg(subName);
        return true;
    }
    ScriptEngine sub(m_platform);
    configureSub(sub);
    connect(&sub, &ScriptEngine::logMessage, this, &ScriptEngine::logMessage);
    connect(&sub, &ScriptEngine::beepRequested, this, &ScriptEngine::beepRequested);
    connect(&sub, &ScriptEngine::visualHighlight, this, &ScriptEngine::visualHighlight);
    connect(&sub, &ScriptEngine::notificationRequested, this, &ScriptEngine::notificationRequested);
    const ExecutionResult subRes = sub.executeSync(subScript, subOpts);

    m_vars = sub.m_vars;
    m_arrays = sub.m_arrays;
    m_mockFiles = sub.m_mockFiles;
    m_mockClipboard = sub.m_mockClipboard;
    mergeSecretsFrom(sub);
    m_data = sub.m_data;
    m_lastBmpRegion = sub.m_lastBmpRegion;
    emit variablesChanged(m_vars);

    if (!subRes.success) {
        outDetail = QStringLiteral("Sub-script '%1' failed: %2").arg(subName, subRes.errorMessage);
        return false;
    }
    const QString destination = returnVar.trimmed();
    if (!destination.isEmpty()) setVariable(destination, subRes.returnValue);
    outDetail = QStringLiteral("Executed %1 sub-step(s)").arg(subRes.stepsExecuted);
    return true;
}

bool ScriptEngine::stepOnce(bool manual, bool stepInto) {
    if (m_busy || m_state == EngineState::Idle || m_state == EngineState::Error ||
        m_state == EngineState::Completed || m_state == EngineState::Stopped) return false;
    QScopedValueRollback guard(m_busy, true);
    if (m_stopRequested.load()) {
        if (m_subEngine) m_subEngine->stop();
        m_subEngine.reset();
        setState(EngineState::Stopped);
        clearSecrets();
        return false;
    }
    if (manual) {
        m_pauseRequested.store(false);
        setState(EngineState::Stepping);
    } else if (m_state == EngineState::Paused) {
        return true;
    }
    const auto advance = [this](int next) {
        // Enter a branch only by dispatch from its SWITCH. Normal progression
        // past the end of a branch must skip every remaining CASE, including
        // its delay and breakpoint. This also handles a nested IF jumping out.
        if (next < m_script.actions.size() && isSwitchBranch(m_script.actions.at(next).type) &&
            m_switchEnd.contains(next) && (!m_script.actions.at(m_pc).enabled ||
                                            m_script.actions.at(m_pc).type != ActionType::Switch)) {
            next = m_switchEnd.value(next);
        }
        m_pc = next;
        if (m_pc >= m_script.actions.size() && m_options.repeatCount != 0 && m_iteration >= m_options.repeatCount) {
            setState(EngineState::Completed);
            emitLog(QStringLiteral("[DONE] Completed %1 step(s).").arg(m_stepsExecuted));
            return false;
        }
        return true;
    };
    if (m_subEngine) {
        const bool subMore = m_subEngine->stepOnce(manual, stepInto);
        m_vars = m_subEngine->m_vars;
        m_arrays = m_subEngine->m_arrays;
        m_mockFiles = m_subEngine->m_mockFiles;
        m_mockClipboard = m_subEngine->m_mockClipboard;
        mergeSecretsFrom(*m_subEngine);
        m_data = m_subEngine->m_data;
        m_lastBmpRegion = m_subEngine->m_lastBmpRegion;
        emit variablesChanged(m_vars);
        if (subMore) return true;
        const EngineState subState = m_subEngine->state();
        const bool subOk = (subState != EngineState::Error);
        const QString subErr = m_subEngine->lastError();
        const QString subRet = m_subEngine->m_returnValue;
        const int callPc = m_subCallPc;
        const QString retVar = m_subReturnVar;
        const QString subName = m_subScriptName;
        m_subEngine.reset();
        m_subCallPc = -1;
        m_subReturnVar.clear();
        m_subScriptName.clear();
        if (m_stopRequested.load() || m_state == EngineState::Stopped ||
            m_state == EngineState::Completed || subState == EngineState::Stopped) {
            if (subState == EngineState::Stopped && m_state != EngineState::Stopped && m_state != EngineState::Completed) {
                setState(EngineState::Stopped);
            }
            if (m_stopRequested.load() || m_state == EngineState::Stopped) clearSecrets();
            return false;
        }
        if (!subOk) {
            const QString errMsg = redactSecrets(QStringLiteral("Sub-script '%1' failed: %2").arg(subName, subErr));
            if (tryCatchFailure(errMsg)) {
                return advance(m_pc);
            }
            m_lastError = errMsg;
            if (m_options.stopOnError) {
                setState(EngineState::Error);
                emitLog(QStringLiteral("[ERROR] %1").arg(m_lastError));
                return false;
            }
        } else if (!retVar.isEmpty()) {
            setVariable(retVar, subRet);
        }
        if (callPc >= 0 && callPc < m_script.actions.size()) {
            const int callDelay = m_script.actions.at(callPc).delayMs;
            if (callDelay > 0 && !waitScaled(callDelay)) {
                if (m_stopRequested.load()) clearSecrets();
                return false;
            }
        }
        // Finish the CallScript through the same advance path as a normal
        // step so a branch ending in a stepped sub-script cannot fall through.
        return advance(callPc >= 0 ? callPc + 1 : m_pc + 1);
    }
    m_stepIntoRequested = stepInto;
    if (playbackExpired()) {
        setState(EngineState::Completed);
        emitLog(QStringLiteral("[DONE] Max duration reached."));
        return false;
    }

    if (m_pc >= m_script.actions.size()) {
        // A recording may have ended while a button was still down.
        releaseInputs();
        ++m_iteration;
        m_pc = m_startPc;
        m_loopStack.clear();
        m_tryStack.clear();
        emitLog(QStringLiteral("[LOOP] Iteration #%1").arg(m_iteration));
    }

    const int curIdx = m_pc;
    const Action& act = m_script.actions.at(curIdx);
    if (!act.enabled) return advance(curIdx + 1);

    if (m_debugMode && act.breakpoint && m_state == EngineState::Running && m_breakpointPc != curIdx) {
        m_breakpointPc = curIdx;
        setPaused(true);
        emit breakpointHit(curIdx);
        return true;
    }

    m_breakpointPc = -1;
    const QString desc = act.formatDescription();
    emit stepStarted(curIdx, desc);
    emitLog(QStringLiteral("[#%1] %2").arg(curIdx + 1).arg(desc));

    if (!serviceEvents()) {
        if (m_stopRequested.load()) clearSecrets();
        return false;
    }
    QString detail;
    int nextPcOverride = -1;
    m_skipStepDelay = false;
    const int maxRetries = isStructuralControlFlowAction(act.type) ? 0 : std::clamp(act.retryCount, 0, 100);
    int attempt = 0;
    bool ok = false;
    while (true) {
        detail.clear();
        nextPcOverride = -1;
        m_skipStepDelay = false;
        ok = executeAction(act, detail, nextPcOverride);
        if (ok || attempt >= maxRetries || m_stopRequested.load() || m_state == EngineState::Completed) break;
        releaseInputs();
        ++attempt;
        emitLog(QStringLiteral("   [RETRY %1/%2] %3").arg(attempt).arg(maxRetries).arg(detail));
        if (act.retryDelayMs > 0 && !waitScaled(act.retryDelayMs)) {
            ok = false;
            break;
        }
    }
    ++m_stepsExecuted;
    detail = redactSecrets(detail);
    emit stepFinished(curIdx, ok, detail);

    if (!detail.isEmpty()) {
        emitLog(QStringLiteral("   -> %1").arg(detail));
    }

    if (m_stopRequested.load() || m_state == EngineState::Completed) {
        if (m_stopRequested.load()) clearSecrets();
        return false;
    }
    if (!ok) {
        releaseInputs();
        const QString errMsg = detail.isEmpty() ? QStringLiteral("Action failed at step %1").arg(curIdx + 1) : detail;
        if (tryCatchFailure(errMsg)) {
            return advance(m_pc);
        }
        m_lastError = errMsg;
        // A failed IF is not a successful match. Never run its body simply
        // because "continue on error" was selected.
        if (m_ifToEndIf.contains(curIdx)) nextPcOverride = m_ifToEndIf.value(curIdx) + 1;
        const bool stopOnMiss = (act.type == ActionType::SearchPicture ||
                                 act.type == ActionType::SearchPixelColor ||
                                 act.type == ActionType::ClickText) &&
                                act.params.value("onNotFound").toString() == "stop";
        if (m_options.stopOnError || stopOnMiss) {
            setState(EngineState::Error);
            emitLog(QStringLiteral("[ERROR] %1").arg(m_lastError));
            return false;
        }
    }

    if (!m_skipStepDelay && act.delayMs > 0 && act.type != ActionType::Delay && !waitScaled(act.delayMs)) {
        if (m_stopRequested.load()) clearSecrets();
        return false;
    }
    // Start measuring the body only after the header's one-off post-step delay.
    if (act.type == ActionType::ForLoop && !m_loopStack.isEmpty() &&
        m_loopStack.last().startIndex == curIdx && m_loopStack.last().durationMs)
        m_loopStack.last().startedMs = activeTimeMs();

    if (m_subEngine) {
        // Defer advancing caller PC until sub-script stepping finishes.
        return true;
    }
    return advance(nextPcOverride >= 0 ? nextPcOverride : curIdx + 1);
}

ExecutionResult ScriptEngine::executeSync(const Script& script, const PlayOptions& options) {
    ExecutionResult res;
    if (m_busy) {
        res.success = false;
        res.errorMessage = QStringLiteral("Engine is busy");
        return res;
    }
    prepare(script, options, false);
    if (m_state == EngineState::Error) {
        res.success = false;
        res.errorMessage = m_lastError;
        return res;
    }
    while (stepOnce()) {
        if (m_state == EngineState::Paused && !serviceEvents()) break;
    }
    res.success = (m_state != EngineState::Error);
    res.stepsExecuted = m_stepsExecuted;
    res.errorMessage = m_lastError;
    res.returnValue=m_returnValue;
    res.finalVariables = m_vars;
    res.finalArrays = m_arrays;
    return res;
}

} // namespace openamk
