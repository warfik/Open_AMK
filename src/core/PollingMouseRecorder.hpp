#pragma once

#include "core/Platform.hpp"
#include <QElapsedTimer>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <algorithm>
#include <array>
#include <utility>

namespace openamk {

// X11 / CoreGraphics pointer & keyboard samples are read only while the user is recording.
class PollingMouseRecorder final : public IInputRecorder {
public:
    struct Sample {
        QPoint position;
        std::array<bool, 3> down{}; // left, right, middle
        QSet<QString> keysDown;
    };
    using Reader = std::function<bool(Sample&, bool readKeys)>;

    explicit PollingMouseRecorder(Reader reader) : read(std::move(reader)) {
        timer.setTimerType(Qt::PreciseTimer);
        timer.setInterval(8);
        QObject::connect(&timer, &QTimer::timeout, &timer, [this] { sample(); });
    }

    bool start(const RecordOptions& opts, EventCallback cb) override {
        if (isRecording()) return false;
        options = opts;
        previous = Sample{};
        if (!opts.recordMouseClick && !opts.recordMouseMove && !opts.recordKeyboard)
            return false;
        if (!read(previous, opts.recordKeyboard))
            return false;
        callback = std::move(cb);
        recorded.clear();
        clock.start();
        last = 0;
        timer.start();
        return true;
    }

    QVector<RecordedEvent> stop() override {
        timer.stop();
        callback = {};
        return std::exchange(recorded, {});
    }

    bool isRecording() const override { return timer.isActive(); }

private:
    void sample() {
        if (!options.recordMouseClick && !options.recordMouseMove && !options.recordKeyboard) return;
        Sample current;
        if (!read(current, options.recordKeyboard)) return;
        const qint64 now = clock.elapsed();
        auto append = [&](RecordedEventType type, MouseButton button = MouseButton::Left, const QString& keyName = {}) {
            if (!timer.isActive() || recorded.size() >= 500000) return;
            RecordedEvent ev;
            ev.x = current.position.x();
            ev.y = current.position.y();
            ev.type = type;
            ev.button = button;
            ev.keyName = keyName;
            ev.delayMs = now - last;
            last = now;
            recorded.append(ev);
            if (callback) callback(ev);
        };
        if (options.recordMouseMove && current.position != previous.position)
            append(RecordedEventType::MouseMove);
        if (options.recordMouseClick) {
            for (std::size_t i = 0; i < current.down.size(); ++i) {
                if (current.down[i] == previous.down[i]) continue;
                append(current.down[i] ? RecordedEventType::MouseDown : RecordedEventType::MouseUp,
                       static_cast<MouseButton>(i));
            }
        }
        if (options.recordKeyboard) {
            auto isModifier = [](const QString& k) {
                const QString u = k.trimmed().toUpper();
                return u == QLatin1String("CTRL") || u == QLatin1String("LCTRL") || u == QLatin1String("RCTRL") ||
                       u == QLatin1String("ALT") || u == QLatin1String("LALT") || u == QLatin1String("RALT") ||
                       u == QLatin1String("SHIFT") || u == QLatin1String("LSHIFT") || u == QLatin1String("RSHIFT") ||
                       u == QLatin1String("WIN") || u == QLatin1String("LWIN") || u == QLatin1String("RWIN") ||
                       u == QLatin1String("CMD") || u == QLatin1String("LCMD") || u == QLatin1String("RCMD") ||
                       u == QLatin1String("META");
            };
            QStringList pressedNow;
            for (const auto& k : std::as_const(current.keysDown)) {
                if (!previous.keysDown.contains(k)) pressedNow.append(k);
            }
            std::sort(pressedNow.begin(), pressedNow.end(), [&](const QString& a, const QString& b) {
                const bool ma = isModifier(a), mb = isModifier(b);
                if (ma != mb) return ma; // Modifiers first on KeyDown
                return a < b;
            });
            for (const auto& k : std::as_const(pressedNow)) {
                append(RecordedEventType::KeyDown, MouseButton::Left, k);
            }

            QStringList releasedNow;
            for (const auto& k : std::as_const(previous.keysDown)) {
                if (!current.keysDown.contains(k)) releasedNow.append(k);
            }
            std::sort(releasedNow.begin(), releasedNow.end(), [&](const QString& a, const QString& b) {
                const bool ma = isModifier(a), mb = isModifier(b);
                if (ma != mb) return !ma; // Non-modifiers first, modifiers last on KeyUp
                return a < b;
            });
            for (const auto& k : std::as_const(releasedNow)) {
                append(RecordedEventType::KeyUp, MouseButton::Left, k);
            }
        }
        previous = std::move(current);
    }

    Reader read;
    QTimer timer;
    QElapsedTimer clock;
    qint64 last = 0;
    Sample previous;
    RecordOptions options;
    EventCallback callback;
    QVector<RecordedEvent> recorded;
};

} // namespace openamk
