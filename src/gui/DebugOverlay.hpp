#pragma once

#include "gui/Picture.hpp"

#include <QColor>
#include <QElapsedTimer>
#include <QFont>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QPainter>
#include <QRect>
#include <QScreen>
#include <QString>
#include <QTimer>
#include <QWidget>
#include <algorithm>
#include <cmath>

namespace openamk {

class DebugOverlay final : public QWidget {
public:
    struct BadgeLayout {
        QRect widgetRect;
        QRect boxRect;
        QRect badgeRect;
        bool placedBelow = false;
    };

    static BadgeLayout computeLayout(const QRect& logicalRect, const QSize& badgeSize, const QRect& screenBounds) {
        constexpr int kPad = 14;
        constexpr int kGap = 4;
        const bool hasBadge = !badgeSize.isEmpty();
        const int badgeW = hasBadge ? std::clamp(badgeSize.width(), 40, 640) : 0;
        const int badgeH = hasBadge ? std::max(20, badgeSize.height()) : 0;
        const bool placeBelow = hasBadge && (logicalRect.top() - badgeH - kGap < screenBounds.top());
        const int extraTop = (hasBadge && !placeBelow) ? (badgeH + kGap) : 0;
        const int extraBottom = (hasBadge && placeBelow) ? (badgeH + kGap) : 0;

        const int w = std::max(logicalRect.width() + kPad * 2, badgeW + kPad * 2);
        const int h = logicalRect.height() + kPad * 2 + extraTop + extraBottom;
        int left = logicalRect.left() - kPad;
        int top = logicalRect.top() - kPad - extraTop;
        if (screenBounds.isValid() && !screenBounds.isEmpty()) {
            const int maxLeft = std::max(screenBounds.left(), screenBounds.right() - w + 1);
            left = std::clamp(left, screenBounds.left(), maxLeft);
            const int maxTop = std::max(screenBounds.top(), screenBounds.bottom() - h + 1);
            top = std::clamp(top, screenBounds.top(), maxTop);
        }

        BadgeLayout out;
        out.widgetRect = QRect(left, top, w, h);
        out.boxRect = logicalRect.translated(-out.widgetRect.topLeft());
        out.placedBelow = placeBelow;
        if (hasBadge) {
            const int pillW = std::min(w - 4, badgeW);
            const int pillX = std::clamp(out.boxRect.left(), 2, std::max(2, w - pillW - 2));
            const int pillY = placeBelow
                ? std::min(h - badgeH - 2, out.boxRect.bottom() + kGap)
                : std::max(2, out.boxRect.top() - badgeH - kGap);
            out.badgeRect = QRect(pillX, pillY, pillW, badgeH);
        }
        return out;
    }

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
        QSize badgeSize;
        if (!label.isEmpty()) {
            QFont f = font();
            f.setPointSize(8);
            f.setBold(true);
            const QFontMetrics fm(f);
            const QRect textBounds = fm.boundingRect(label).adjusted(-8, -3, 8, 3);
            badgeSize = textBounds.size();
        }
        QScreen* scr = QGuiApplication::screenAt(logicalRect.center());
        if (!scr) scr = QGuiApplication::primaryScreen();
        const QRect screenBounds = scr ? scr->geometry() : QRect(0, 0, 1920, 1080);

        const BadgeLayout layout = computeLayout(logicalRect, badgeSize, screenBounds);
        m_box = layout.boxRect;
        m_badgeRect = layout.badgeRect;
        m_label = label;
        m_color = color;
        m_progress = 0.0;
        m_clock.restart();
        setGeometry(layout.widgetRect);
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

        if (!m_label.isEmpty() && m_badgeRect.isValid()) {
            QFont f = p.font();
            f.setPointSize(8);
            f.setBold(true);
            p.setFont(f);
            QColor bg(15, 23, 42);
            bg.setAlphaF(0.88 * alpha);
            p.setBrush(bg);
            p.setPen(QPen(stroke, 1.2));
            p.drawRoundedRect(m_badgeRect, 3, 3);
            QColor fg(Qt::white);
            fg.setAlphaF(alpha);
            p.setPen(fg);
            const QString elided = p.fontMetrics().elidedText(m_label, Qt::ElideRight, std::max(10, m_badgeRect.width() - 10));
            p.drawText(m_badgeRect, Qt::AlignCenter, elided);
        }
    }

private:
    static constexpr qint64 kDurationMs = 480;
    QTimer m_animTimer;
    QElapsedTimer m_clock;
    QRect m_box;
    QRect m_badgeRect;
    QString m_label;
    QColor m_color = QColor(QStringLiteral("#ef4444"));
    double m_progress = 0.0;
};

} // namespace openamk
