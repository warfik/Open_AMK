#pragma once

#include "gui/Picture.hpp"

#include <QColor>
#include <QElapsedTimer>
#include <QFont>
#include <QGuiApplication>
#include <QPainter>
#include <QRect>
#include <QString>
#include <QTimer>
#include <QWidget>
#include <algorithm>
#include <cmath>

namespace openamk {

class DebugOverlay final : public QWidget {
public:
    explicit DebugOverlay(QWidget* parent = nullptr)
        : QWidget(parent, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint |
                          Qt::WindowTransparentForInput | Qt::WindowDoesNotAcceptFocus) {
        setAttribute(Qt::WA_TranslucentBackground);
        setAttribute(Qt::WA_ShowWithoutActivating);
        setAttribute(Qt::WA_TransparentForMouseEvents);
        m_animTimer.setInterval(16);
        connect(&m_animTimer, &QTimer::timeout, this, [this] {
            const qint64 elapsed = m_clock.elapsed();
            if (elapsed >= kDurationMs) {
                m_animTimer.stop();
                hide();
                return;
            }
            m_progress = double(elapsed) / double(kDurationMs);
            update();
        });
    }

    void flash(const QRect& targetRect, const QString& label = {}, const QColor& color = QColor(QStringLiteral("#ef4444"))) {
        if (QGuiApplication::platformName() == QLatin1String("offscreen")) return;
        if (!targetRect.isValid() || targetRect.isEmpty()) return;

        const QRect logicalRect = physicalToLogicalRect(targetRect);

        constexpr int kPad = 14;
        constexpr int kLabelH = 22;
        const QRect widgetRect(logicalRect.left() - kPad,
                               logicalRect.top() - kPad - (label.isEmpty() ? 0 : kLabelH),
                               std::max(logicalRect.width() + kPad * 2, label.isEmpty() ? 32 : 160),
                               logicalRect.height() + kPad * 2 + (label.isEmpty() ? 0 : kLabelH));
        m_box = logicalRect.translated(-widgetRect.topLeft());
        m_label = label;
        m_color = color;
        m_progress = 0.0;
        m_clock.restart();
        setGeometry(widgetRect);
        show();
        raise();
        update();
        m_animTimer.start();
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const double alpha = std::clamp(1.0 - m_progress * m_progress, 0.0, 1.0);
        if (alpha <= 0.01) return;

        QColor fill = m_color;
        fill.setAlphaF(0.18 * alpha);
        QColor stroke = m_color;
        stroke.setAlphaF(0.92 * alpha);

        const int expand = int(std::lround(m_progress * 6.0));
        const QRect drawBox = m_box.adjusted(-expand, -expand, expand, expand);

        p.setBrush(fill);
        p.setPen(QPen(stroke, 2.5));
        if (m_box.width() <= 32 && m_box.height() <= 32) {
            p.drawEllipse(drawBox);
            const QPoint c = m_box.center();
            p.drawLine(c.x() - 6, c.y(), c.x() + 6, c.y());
            p.drawLine(c.x(), c.y() - 6, c.x(), c.y() + 6);
        } else {
            p.drawRoundedRect(drawBox, 4, 4);
        }

        if (!m_label.isEmpty()) {
            QFont f = p.font();
            f.setPointSize(8);
            f.setBold(true);
            p.setFont(f);
            const QRect textBounds = p.fontMetrics().boundingRect(m_label).adjusted(-7, -3, 7, 3);
            const QRect pill(m_box.left(), std::max(2, m_box.top() - textBounds.height() - 4),
                             std::min(width() - 4, textBounds.width()), textBounds.height());
            QColor bg(15, 23, 42);
            bg.setAlphaF(0.88 * alpha);
            p.setBrush(bg);
            p.setPen(QPen(stroke, 1.2));
            p.drawRoundedRect(pill, 3, 3);
            QColor fg(Qt::white);
            fg.setAlphaF(alpha);
            p.setPen(fg);
            p.drawText(pill, Qt::AlignCenter, m_label);
        }
    }

private:
    static constexpr qint64 kDurationMs = 480;
    QTimer m_animTimer;
    QElapsedTimer m_clock;
    QRect m_box;
    QString m_label;
    QColor m_color = QColor(QStringLiteral("#ef4444"));
    double m_progress = 0.0;
};

} // namespace openamk
