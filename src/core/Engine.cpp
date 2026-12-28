#include "core/Engine.hpp"
#include "core/Expression.hpp"
#include "core/ScriptIO.hpp"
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
    if (!m_platform.input || name.trimmed().isEmpty()) return false;
    if (down) {
        if (!m_platform.input->keyDown(name)) return false;
        m_heldKeys.insert(name);
    } else {
        if (!m_platform.input->keyUp(name)) return false;
        m_heldKeys.remove(name);
    }
    return true;
}

void ScriptEngine::releaseInputs() {
    if (m_platform.input) {
        for (auto button : std::as_const(m_heldButtons)) m_platform.input->mouseUp(button);
        for (const auto& name : std::as_const(m_scanKeys)) m_platform.input->scanKey(name,false);
        for (const auto& name : std::as_const(m_heldKeys)) m_platform.input->keyUp(name);
    }
    m_heldButtons.clear();
    m_heldKeys.clear();
    m_scanKeys.clear();
}

void ScriptEngine::setVariable(const QString& name, const QString& value) {
    m_vars.insert(name, value);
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
        emit logMessage(msg);
    }
}

void ScriptEngine::stop() {
    m_stopRequested.store(true);
    m_pauseRequested.store(false);
    if (m_subEngine) m_subEngine->stop();
    setState(EngineState::Stopped);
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
                            out += expanded;
                            out += QLatin1Char('}');
                        }
                        i = close + 1;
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
                    out += text.mid(i, end + 1 - i);
                    i = end + 1;
                    continue;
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
    return waitInterval(scaleDelay(baseMs, m_options.speedPercent));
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
    m_labels.clear();

    QVector<int> ifStack;
    QVector<int> elseStack;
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
        const int switchIndex = switches.isEmpty() ? -1 : switches.last().index;
        const int inner = std::max({switchIndex, ifStack.isEmpty() ? -1 : ifStack.last(),
                                   forStack.isEmpty() ? -1 : forStack.last().index});
        // Even a disabled CASE ends the preceding branch. Its own body must
        // never be executed as a continuation of that preceding branch.
        if (!act.enabled && !(isSwitchBranch(act.type) && switchIndex >= 0 && inner == switchIndex)) continue;
        if (switchIndex >= 0 && inner == switchIndex && m_switchBranches.value(switchIndex).isEmpty() &&
            !isSwitchBranch(act.type) && act.type != ActionType::EndSwitch && act.type != ActionType::Comment) {
            if (errorOut) *errorOut = QStringLiteral("Expected CASE or DEFAULT at step %1").arg(i + 1);
            return false;
        }
        m_parentLoop[i] = forStack.isEmpty() ? -1 : forStack.last().index;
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
                ifStack.append(i);
                elseStack.append(-1);
                break;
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
    if (!forStack.isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("Unclosed %1 loop at step %2")
                                      .arg(forStack.last().isWhile ? QStringLiteral("WHILE") : QStringLiteral("FOR"))
                                      .arg(forStack.last().index + 1);
        return false;
    }
    return true;
}

void ScriptEngine::prepare(const Script& script, const PlayOptions& options, bool debugMode) {
    if (m_busy) return;
    QScopedValueRollback guard(m_busy, true);
    releaseInputs();
    if (!m_preserveStateOnPrepare) {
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
    m_subEngine.reset();
    m_subReturnVar.clear();
    m_subScriptName.clear();
    m_subCallPc = -1;
    m_debugMode = debugMode;
    m_pc = 0;
    m_iteration = 1;
    m_returnValue.clear();
    m_stepsExecuted = 0;
    m_lastError.clear();
    m_loopStack.clear();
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
    if (std::none_of(m_script.actions.cbegin(), m_script.actions.cend(), [](const Action& action) {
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
    const bool allowClick = clickIfFound && (!condition || p.value("conditionClick").toBool());
    const int trackMs = condition ? 0 : std::clamp(p.value("trackMs").toInt(),0,60000);
    const bool point = allowClick || (!condition && (trackMs>0 || p.value("moveOnFound").toBool()));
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
    const QRect bounds = query.primary.roi.isEmpty() ? full : query.primary.roi.intersected(full);
    if (bounds.isEmpty() || (point && !m_platform.input)) {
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
    auto move = [&](const TemplateMatch& m) {
        const auto pos = target(m);
        if (!full.contains(pos)) {
            outDetail = QStringLiteral("Target offset is outside the virtual screen");
            return false;
        }
        if (!serviceEvents() || !freshSample() || !m_platform.input->moveMouse(pos.x(), pos.y())) {
            outDetail = QStringLiteral("Failed to move cursor to target");
            return false;
        }
        return true;
    };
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
    TargetResult result;
    do {
        if (!serviceEvents()) { restoreCursor(); return false; }
        if (sampleEpoch != owner->m_pauseEpoch && park && !m_platform.input->cursorPos().isNull()) {
            m_platform.input->moveMouse(0, 0);
            QThread::msleep(25);
        }
        sampleEpoch = owner->m_pauseEpoch;
        QImage previous;
        if (query.onlyMoving) {
            previous = m_platform.screen->capture(bounds);
            if (!waitInterval(interval)) {
                restoreCursor();
                return false;
            }
        }
        const auto frame = m_platform.screen->capture(bounds);
        if (frame.isNull()) {
            restoreCursor();
            outDetail = QStringLiteral("Screen capture failed");
            return false;
        }
        result = locateTarget(frame,bounds,image,marker,query,{},previous,keep);
        if (m_state == EngineState::Completed || m_stopRequested.load()) { restoreCursor(); return false; }
        if (!freshSample()) result = {};
        if (result.match.found || (!timeout && !waitForever) || expired() || m_platform.isDryRun) break;
        if (!waitInterval(80)) { restoreCursor(); return false; }
    } while (!expired());

    if (!result.match.found) {
        restoreCursor();
        return miss(QStringLiteral("Template '%1' not found").arg(imageId),result.count);
    }
    if (!point) restoreCursor();
    auto match = result.match;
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
            const auto frame = m_platform.screen->capture(area);
            auto fresh = locateTarget(frame,area,image,marker,query,match.center,{},[&]{return serviceEvents();});
            if (m_state == EngineState::Completed || m_stopRequested.load()) return false;
            if (!fresh.match.found) return miss(QStringLiteral("Target or neighbor condition lost during tracking"));
            match = fresh.match;
            if (!move(match)) return false;
            elapsed = m_platform.isDryRun ? elapsed+delay : int(activeTimeMs()-tracking);
        } while (elapsed < trackMs);
    } else if (point && !move(match)) return false;

    const auto pos = target(match);
    if (allowClick) {
        const auto button = mouseButtonFromString(p.value("button","left").toString());
        if (!serviceEvents() || (!trackMs && !waitInterval(25))) return false;
        if (!freshSample() || m_platform.input->cursorPos()!=pos)
            return miss(QStringLiteral("Click cancelled after pause or cursor displacement"));
        if (!m_platform.input->mouseClick(button,p.value("doubleClick").toBool())) {
            outDetail = QStringLiteral("Failed to click target");
            return false;
        }
    }
    outFound = true;
    setOutput("varX",pos.x());
    setOutput("varY",pos.y());
    setOutput("varCount",result.count);
    m_lastBmpRegion=QRect(match.topLeft,match.matchSize);
    setOutput("varAngle",match.angle);
    emit variablesChanged(m_vars);
    outDetail = QStringLiteral("Found '%1' at (%2,%3) sim=%4% angle=%5°")
                    .arg(imageId).arg(pos.x()).arg(pos.y()).arg(match.similarity*100.,0,'f',1).arg(match.angle);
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
    double dpr = 1.0;
    do {
        if (!serviceEvents()) return false;
        const QImage img = m_platform.screen->capture(captureRect);
        if (!img.isNull()) {
            dpr = std::max(1.0, double(img.width()) / std::max(1, captureRect.width()));
            found = VisionEngine::findPixelColor(img, target, tol);
            if (found) break;
        }
        if (timeoutMs == 0 || elapsed() >= timeoutMs || m_platform.isDryRun) break;
        // Polling cadence must not slow down with playback speed, and paused
        // time must not consume the search timeout.
        if (!waitInterval(80)) return false;
    } while (elapsed() < timeoutMs);

    if (found) {
        const int lx = captureRect.x() + int(std::lround(found->x() / dpr));
        const int ly = captureRect.y() + int(std::lround(found->y() / dpr));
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
         act.type == ActionType::PlayRecord || act.type == ActionType::SearchPicture ||
         act.type == ActionType::IfPictureExists || act.type == ActionType::MouseMoveSmooth ||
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
            if (!sx.isEmpty() && (!m_platform.input->moveMouse(ip("x"), ip("y")) || !waitScaled(10)))
                return false;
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
            if(m_scanKeys.contains(token) || (act.params.value("scanCode").toBool() && !m_heldKeys.contains(name))){
                if(!m_platform.input || !m_platform.input->scanKey(token,down))return false;
                if(down)m_scanKeys.insert(token);else m_scanKeys.remove(token);
                return true;
            }
            return key(name,down);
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
            setVariable(var, sp("value").mid(ip("start", 0), ip("length", 4)));
            return true;
        }
        case ActionType::StringLength: {
            const QString var = act.params.value("var").toString();
            setVariable(var, QString::number(sp("value").size()));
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
        case ActionType::IfPixelColor: {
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
            nextPcOverride = f.endIndex + 1;
            return true;
        }
        case ActionType::ContinueLoop: {
            if (m_loopStack.isEmpty()) return true;
            nextPcOverride = m_loopStack.last().endIndex;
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
            const QPoint from = m_platform.input->cursorPos();
            const QPoint to(ip("x"), ip("y"));
            const int dur = std::clamp(ip("durationMs", 250), 0, 60000);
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
            if (!alreadyOnTop) {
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
            if (f.maxIterations > 0 && f.iterationsDone >= f.maxIterations) {
                outDetail = QStringLiteral("WHILE loop exceeded maxIterations (%1)").arg(f.maxIterations);
                m_loopStack.removeLast();
                return false;
            }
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
            const QStringList& list = m_arrays[arrName];
            if (!idxOk || idx < 0 || idx >= list.size()) {
                outDetail = QStringLiteral("Array '%1' index %2 out of bounds (size %3)").arg(arrName).arg(idx).arg(list.size());
                return false;
            }
            setVariable(var, list.at(idx));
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
            else if (extracted.isDouble()) setVariable(var, formatNumber(extracted.toDouble()));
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
        case ActionType::CsvReadCell: {
            const QString path = sp("path");
            const QString var = act.params.value("var").toString().trimmed();
            bool rOk = false, cOk = false;
            const int row = sp("row", QStringLiteral("0")).toInt(&rOk);
            const int col = sp("col", QStringLiteral("0")).toInt(&cOk);
            if (path.isEmpty() || var.isEmpty() || !rOk || !cOk || row < 0 || col < 0) {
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
                QFile f(path);
                if (!f.open(QIODevice::ReadOnly)) { outDetail = f.errorString(); return false; }
                raw = QString::fromUtf8(f.readAll());
            }
            const QChar delim = resolveDelimiterChar(sp("delimiter", QStringLiteral(",")));
            const auto table = parseCsvTable(raw, delim);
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
    const ExecutionResult subRes = sub.executeSync(subScript, subOpts);

    m_vars = sub.m_vars;
    m_arrays = sub.m_arrays;
    m_mockFiles = sub.m_mockFiles;
    m_mockClipboard = sub.m_mockClipboard;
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
            return false;
        }
        if (!subOk) {
            m_lastError = QStringLiteral("Sub-script '%1' failed: %2").arg(subName, subErr);
            if (m_options.stopOnError) {
                setState(EngineState::Error);
                emitLog(QStringLiteral("[ERROR] %1").arg(m_lastError));
                return false;
            }
        } else if (!retVar.isEmpty()) {
            setVariable(retVar, subRet);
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
        m_pc = 0;
        m_loopStack.clear();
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

    if (!serviceEvents()) return false;
    QString detail;
    int nextPcOverride = -1;
    m_skipStepDelay = false;
    const bool ok = executeAction(act, detail, nextPcOverride);
    ++m_stepsExecuted;
    emit stepFinished(curIdx, ok, detail);

    if (!detail.isEmpty()) {
        emitLog(QStringLiteral("   -> %1").arg(detail));
    }

    if (m_stopRequested.load() || m_state == EngineState::Completed) return false;
    if (!ok) {
        releaseInputs();
        m_lastError = detail.isEmpty() ? QStringLiteral("Action failed at step %1").arg(curIdx + 1) : detail;
        // A failed IF is not a successful match. Never run its body simply
        // because "continue on error" was selected.
        if (m_ifToEndIf.contains(curIdx)) nextPcOverride = m_ifToEndIf.value(curIdx) + 1;
        const bool stopOnMiss = act.type == ActionType::SearchPicture &&
                                act.params.value("onNotFound").toString() == "stop";
        if (m_options.stopOnError || stopOnMiss) {
            setState(EngineState::Error);
            emitLog(QStringLiteral("[ERROR] %1").arg(m_lastError));
            return false;
        }
    }

    if (!m_skipStepDelay && act.delayMs > 0 && act.type != ActionType::Delay && !waitScaled(act.delayMs)) return false;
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
