#include "core/RecordText.hpp"
#include "core/Localization.hpp"
#include <optional>
#include <QFile>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTextStream>

namespace openamk::record {
using E = RecordedEventType;

QStringList lines(const QVector<RecordedEvent>& events) {
    QStringList rows;
    std::optional<QPoint> pos;
    for (const auto& event : events) {
        if (event.delayMs > 0) rows << QString("Delay : %1 ms").arg(event.delayMs);
        const auto type = event.type;
        if (type == E::KeyDown || type == E::KeyUp) {
            rows << QString("Keyboard Event : %1 %2").arg(event.keyName, type == E::KeyDown ? "Down" : "Up");
            continue;
        }
        QPoint pt(event.x, event.y);
        if (type == E::MouseMove || !pos || *pos != pt) {
            rows << QString("Mouse Position : X:%1 Y:%2").arg(event.x).arg(event.y);
            pos = pt;
        }
        if (type == E::MouseWheel) rows << QString("Mouse Wheel : %1").arg(event.wheelDelta);
        if (type == E::MouseDown || type == E::MouseUp) {
            QString button = mouseButtonToString(event.button);
            button[0] = button.at(0).toUpper();
            rows << QString("Mouse Event : %1 %2").arg(button, type == E::MouseDown ? "Down" : "Up");
        }
    }
    return rows;
}

bool parse(const QStringList& rows, QVector<RecordedEvent>& result, int& badLine) {
    using R = QRegularExpression;
    static const R delay(R"(^Delay\s*:\s*(\d{1,8})\s*(?:ms)?$)", R::CaseInsensitiveOption);
    static const R move(R"(^Mouse Position\s*:\s*X:\s*(-?\d{1,6})\s+Y:\s*(-?\d{1,6})$)", R::CaseInsensitiveOption);
    static const R click(R"(^Mouse Event\s*:\s*(Left|Right|Middle)\s+(Down|Up)$)", R::CaseInsensitiveOption);
    static const R wheel(R"(^Mouse Wheel\s*:\s*(-?\d{1,5})$)", R::CaseInsensitiveOption);
    static const R key(R"(^Keyboard Event\s*:\s*(\S{1,32})\s+(Down|Up)$)", R::CaseInsensitiveOption);
    QVector<RecordedEvent> events;
    std::optional<QPoint> pos;
    qint64 ms = 0;
    badLine = 0;
    for (const auto& raw : rows) {
        ++badLine;
        const QString line = raw.trimmed();
        if (line.isEmpty()) continue;
        if (line.size() > 150 || events.size() >= 500000) return false;
        RecordedEvent ev;
        ev.delayMs = ms;
        if (auto t = delay.match(line); t.hasMatch()) {
            ms += t.captured(1).toInt();
            if (ms > 86400000) return false;
            continue;
        } else if (auto m = move.match(line); m.hasMatch()) {
            pos = QPoint(m.captured(1).toInt(), m.captured(2).toInt());
            ev.type = E::MouseMove;
        } else if (auto c = click.match(line); c.hasMatch() && pos) {
            ev.type = c.captured(2).toLower() == "down" ? E::MouseDown : E::MouseUp;
            ev.button = mouseButtonFromString(c.captured(1));
        } else if (auto w = wheel.match(line); w.hasMatch() && pos) {
            ev.type = E::MouseWheel;
            ev.wheelDelta = w.captured(1).toInt();
        } else if (auto k = key.match(line); k.hasMatch()) {
            ev.type = k.captured(2).toLower() == "down" ? E::KeyDown : E::KeyUp;
            ev.keyName = k.captured(1);
        } else return false;
        if (pos && ev.type != E::KeyDown && ev.type != E::KeyUp) {
            ev.x = pos->x();
            ev.y = pos->y();
        }
        events.append(ev);
        ms = 0;
    }
    if (ms || events.isEmpty()) return false;
    result = std::move(events);
    return true;
}

bool read(const QString& path, QVector<RecordedEvent>& result, QString& error) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) { error = f.errorString(); return false; }
    if (f.size() > 64*1024*1024) { error = T("File exceeds 64 MB","Файл больше 64 МБ","Datei über 64 MB"); return false; }
    QTextStream in(&f); // BOM detection supports UTF-16 from Notepad and UTF-8.
    QStringList rows;
    while (!in.atEnd() && rows.size() <= 1000000) rows << in.readLine();
    int badLine = 0;
    if (rows.size() > 1000000 || !parse(rows, result, badLine)) {
        error = T("Invalid recording at line %1", "Ошибка записи в строке %1", "Ungültige Aufnahme in Zeile %1")
                    .arg(rows.size() > 1000000 ? 1000001 : badLine);
        return false;
    }
    return true;
}

bool write(const QString& path, const QVector<RecordedEvent>& events, QString& error) {
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) { error = f.errorString(); return false; }
    QTextStream out(&f);
#ifdef Q_OS_WIN
    out.setEncoding(QStringConverter::Utf16LE);
    out.setGenerateByteOrderMark(true);
    const QLatin1String eol("\r\n");
#else
    out.setEncoding(QStringConverter::Utf8);
    out.setGenerateByteOrderMark(false);
    const QLatin1String eol("\n");
#endif
    for (const auto& row : lines(events)) out << row << eol;
    out.flush();
    if (out.status() != QTextStream::Ok || !f.commit()) { error = f.errorString(); return false; }
    return true;
}

QVector<Action> expand(const Action& recordAction) {
    QVector<Action> steps;
    if (recordAction.type != ActionType::PlayRecord || recordAction.recordedEvents.isEmpty()) return steps;
    const bool relative = recordAction.params.value(QStringLiteral("mode"), QStringLiteral("fixed")).toString() == QStringLiteral("relative");
    const int speedPct = std::clamp(recordAction.params.value(QStringLiteral("speedPercent"), 100).toInt(), 10, 1000);
    auto scaleMs = [speedPct](qint64 ms) -> int {
        if (ms <= 0) return 0;
        const qint64 scaled = std::max<qint64>(1, (ms * 100) / speedPct);
        return static_cast<int>(std::clamp<qint64>(scaled, 1, 86400000));
    };

    std::optional<QPoint> prevPos;
    for (const auto& ev : recordAction.recordedEvents) {
        const int waitMs = scaleMs(ev.delayMs);
        if (waitMs > 0) {
            Action d;
            d.type = ActionType::Delay;
            d.delayMs = waitMs;
            d.params = {{QStringLiteral("ms"), waitMs}};
            steps.append(d);
        }
        Action step;
        step.delayMs = 0;
        if (ev.type == E::KeyDown || ev.type == E::KeyUp) {
            step.type = ev.type == E::KeyDown ? ActionType::KeyDown : ActionType::KeyUp;
            step.params = {{QStringLiteral("key"), ev.keyName}};
            steps.append(step);
            continue;
        }
        const QPoint pt(ev.x, ev.y);
        if (relative && !prevPos) {
            prevPos = pt;
        } else if (ev.type == E::MouseMove || !prevPos || *prevPos != pt) {
            Action mv;
            mv.delayMs = 0;
            if (relative) {
                mv.type = ActionType::MouseMoveRelative;
                mv.params = {{QStringLiteral("dx"), pt.x() - prevPos->x()}, {QStringLiteral("dy"), pt.y() - prevPos->y()}};
            } else {
                mv.type = ActionType::MouseMove;
                mv.params = {{QStringLiteral("x"), pt.x()}, {QStringLiteral("y"), pt.y()}};
            }
            steps.append(mv);
            prevPos = pt;
        }
        if (ev.type == E::MouseMove) continue;
        if (ev.type == E::MouseWheel) {
            step.type = ActionType::MouseScroll;
            step.params = {{QStringLiteral("delta"), ev.wheelDelta}};
        } else if (ev.type == E::MouseDown || ev.type == E::MouseUp) {
            step.type = ev.type == E::MouseDown ? ActionType::MouseDown : ActionType::MouseUp;
            step.params = {{QStringLiteral("button"), mouseButtonToString(ev.button)}};
        }
        steps.append(step);
    }
    if (!steps.isEmpty() && recordAction.delayMs > 0) {
        if (steps.last().type == ActionType::Delay) {
            const int prevAfter = steps.last().params.value(QStringLiteral("afterMs"), 0).toInt();
            steps.last().params.insert(QStringLiteral("afterMs"),
                                       static_cast<int>(std::min<qint64>(86400000, qint64(prevAfter) + recordAction.delayMs)));
        } else {
            steps.last().delayMs = recordAction.delayMs;
        }
    }
    return steps;
}
}
