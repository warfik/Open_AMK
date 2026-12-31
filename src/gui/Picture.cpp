#include "gui/Picture.hpp"
#include "gui/Icons.hpp"
#include "core/Localization.hpp"
#include "core/Vision.hpp"
#include "core/TargetFinder.hpp"

#include <QCheckBox>
#include <QCloseEvent>
#include <QClipboard>
#include <QColorDialog>
#include <QComboBox>
#include <QCursor>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFile>
#include <QFileDialog>
#include <QFormLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QImageReader>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QSignalBlocker>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>
#include <QPushButton>
#include <QRegularExpressionValidator>
#include <QScreen>
#include <QTextBrowser>
#include <QSpinBox>
#include <QTabWidget>
#include <QThread>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <utility>
#if defined(Q_OS_WIN)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace openamk {
namespace {
QPoint physicalScreenOrigin(QScreen* display) {
    if (!display) return {};
#if defined(Q_OS_WIN)
    struct MatchCtx {
        QString name;
        bool found = false;
        QPoint origin;
    } ctx{display->name(), false, {}};
    EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR mon, HDC, LPRECT, LPARAM data) -> BOOL {
        auto* c = reinterpret_cast<MatchCtx*>(data);
        MONITORINFOEXW mi{};
        mi.cbSize = sizeof(mi);
        if (GetMonitorInfoW(mon, &mi)) {
            if (QString::fromWCharArray(mi.szDevice).compare(c->name, Qt::CaseInsensitive) == 0) {
                c->found = true;
                c->origin = QPoint(mi.rcMonitor.left, mi.rcMonitor.top);
                return FALSE;
            }
        }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&ctx));
    if (ctx.found) return ctx.origin;
    const double dpr = display->devicePixelRatio();
    const QPoint tl = display->geometry().topLeft();
    return QPoint(qRound(tl.x() * dpr), qRound(tl.y() * dpr));
#elif defined(Q_OS_MACOS)
    return display->geometry().topLeft();
#else
    const double dpr = display->devicePixelRatio();
    const QPoint tl = display->geometry().topLeft();
    return QPoint(qRound(tl.x() * dpr), qRound(tl.y() * dpr));
#endif
}
} // namespace

QRect physicalToLogicalRect(const QRect& physicalRect) {
    if (!physicalRect.isValid() || physicalRect.isEmpty()) return physicalRect;
#if defined(Q_OS_MACOS)
    return physicalRect;
#elif defined(Q_OS_WIN)
    QScreen* scr = nullptr;
    QPoint physOrig;
    bool foundMon = false;
    const POINT pt{physicalRect.center().x(), physicalRect.center().y()};
    if (HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST)) {
        MONITORINFOEXW mi{};
        mi.cbSize = sizeof(mi);
        if (GetMonitorInfoW(mon, &mi)) {
            const QString devName = QString::fromWCharArray(mi.szDevice);
            for (QScreen* s : QGuiApplication::screens()) {
                if (s->name().compare(devName, Qt::CaseInsensitive) == 0) {
                    scr = s;
                    physOrig = QPoint(mi.rcMonitor.left, mi.rcMonitor.top);
                    foundMon = true;
                    break;
                }
            }
        }
    }
    if (!scr) scr = QGuiApplication::primaryScreen();
    if (!scr) return physicalRect;
    if (!foundMon) physOrig = physicalScreenOrigin(scr);
    const double dpr = scr->devicePixelRatio();
    if (dpr <= 1.01) return physicalRect;
    const QPoint rel = physicalRect.topLeft() - physOrig;
    return QRect(
        scr->geometry().x() + int(std::lround(rel.x() / dpr)),
        scr->geometry().y() + int(std::lround(rel.y() / dpr)),
        std::max(4, int(std::lround(physicalRect.width() / dpr))),
        std::max(4, int(std::lround(physicalRect.height() / dpr))));
#else
    QScreen* scr = nullptr;
    QPoint physOrig;
    for (QScreen* s : QGuiApplication::screens()) {
        const double d = s->devicePixelRatio();
        const QPoint orig = physicalScreenOrigin(s);
        const QRect pr(orig, QSize(qRound(s->geometry().width() * d), qRound(s->geometry().height() * d)));
        if (pr.contains(physicalRect.center())) {
            scr = s;
            physOrig = orig;
            break;
        }
    }
    if (!scr) {
        scr = QGuiApplication::primaryScreen();
        if (scr) physOrig = physicalScreenOrigin(scr);
    }
    if (!scr) return physicalRect;
    const double dpr = scr->devicePixelRatio();
    if (dpr <= 1.01) return physicalRect;
    const QPoint rel = physicalRect.topLeft() - physOrig;
    return QRect(
        scr->geometry().x() + int(std::lround(rel.x() / dpr)),
        scr->geometry().y() + int(std::lround(rel.y() / dpr)),
        std::max(4, int(std::lround(physicalRect.width() / dpr))),
        std::max(4, int(std::lround(physicalRect.height() / dpr))));
#endif
}
QRect toWindowRelativeRoi(const QRect& screenRegion, const QRect& windowGeometry) {
    if (windowGeometry.isEmpty() || !windowGeometry.isValid()) return screenRegion;
    const QRect clipped = screenRegion.intersected(windowGeometry);
    if (!clipped.isEmpty()) return clipped.translated(-windowGeometry.topLeft());
    const int rx = qBound(0, screenRegion.x() - windowGeometry.left(), qMax(0, windowGeometry.width() - 1));
    const int ry = qBound(0, screenRegion.y() - windowGeometry.top(), qMax(0, windowGeometry.height() - 1));
    const int rw = qBound(1, screenRegion.width(), qMax(1, windowGeometry.width() - rx));
    const int rh = qBound(1, screenRegion.height(), qMax(1, windowGeometry.height() - ry));
    return QRect(rx, ry, rw, rh);
}

void showSmartClickHelp(QWidget* parent) {
    QDialog guide(parent);
    guide.setWindowTitle(T("Smart Click help","Как настроить умный клик","Hilfe zu Smart-Klick"));
    auto* layout = new QVBoxLayout(&guide);
    auto* page = new QTextBrowser;
    page->setOpenLinks(false);
    const auto pal = themePalette();
    page->setStyleSheet(
        QStringLiteral("QTextBrowser{background:%1;color:%2;border:1px solid %3;border-radius:4px;"
                       "selection-background-color:%4;selection-color:#ffffff;}")
            .arg(pal.surface.name(), pal.textPrimary.name(), pal.border.name(), pal.accent.name()));
    page->document()->setDefaultStyleSheet(
        QStringLiteral("body{color:%1;}"
                       "h1,h2,h3{color:%1;}"
                       "code,pre{background:%2;color:%1;}"
                       "a{color:%3;}")
            .arg(pal.textPrimary.name(), pal.surfaceAlt.name(), pal.link.name()));
    page->document()->setDocumentMargin(16);
    auto font = page->font();
    if (font.pointSize()>0) font.setPointSize(font.pointSize()+1);
    page->setFont(font);
    const QString text = L("help.smart_click_body");
    page->setMarkdown(text);
    layout->addWidget(page);
    auto* close = new QDialogButtonBox(QDialogButtonBox::Close);
    close->button(QDialogButtonBox::Close)->setText(T("Close","Закрыть","Schließen"));
    QObject::connect(close,&QDialogButtonBox::rejected,&guide,&QDialog::reject);
    layout->addWidget(close);
    guide.resize(QSize(720,580).boundedTo(guide.screen()->availableGeometry().size()-QSize(40,70)));
    guide.exec();
}

namespace {

QPushButton* button(const QString& caption) {
    auto* btn = new QPushButton(caption);
    btn->setAutoDefault(false);
    return btn;
}

class Preview final : public QWidget {
public:
    QImage original;
    QImage masked;
    QPoint clickOffset{0, 0};
    bool showClickTarget = true;
    std::function<void(QColor)> pick;
    std::function<void(QPoint)> pickOffset;

    Preview() {
        setMinimumSize(156, 102);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        setCursor(Qt::CrossCursor);
        setToolTip(T("Left-click: pick transparent color · Right-click: set click offset",
                     "ЛКМ: выбрать прозрачный цвет · ПКМ: задать точку клика",
                     "Linksklick: transparente Farbe · Rechtsklick: Klickversatz"));
    }

private:
    QRect target() const {
        if (original.isNull()) return {};
        const auto size = original.size().scaled(this->size() - QSize(10, 10), Qt::KeepAspectRatio);
        return QRect((width() - size.width()) / 2, (height() - size.height()) / 2, size.width(), size.height());
    }

    void paintEvent(QPaintEvent*) override {
        const auto pal = themePalette();
        QPainter p(this);
        p.fillRect(rect(), pal.surface);
        p.setPen(pal.border);
        p.drawRect(rect().adjusted(0, 0, -1, -1));
        if (original.isNull()) {
            p.setPen(pal.textMuted);
            p.drawText(rect().adjusted(8, 8, -8, -8), Qt::AlignCenter | Qt::TextWordWrap,
                       T("Cut region from screen\nor load image",
                         "Вырежьте область с экрана\nили загрузите картинку",
                         "Bereich ausschneiden\noder Bild laden"));
            return;
        }
        const QRect dst = target();
        p.save();
        p.setClipRect(dst);
        for (int y = dst.top(); y <= dst.bottom(); y += 8) {
            for (int x = dst.left(); x <= dst.right(); x += 8) {
                const bool dark = ((x - dst.left()) / 8 + (y - dst.top()) / 8) % 2;
                p.fillRect(x, y, 8, 8, dark ? QColor(194, 204, 217) : QColor(235, 240, 247));
            }
        }
        p.drawImage(dst, masked);
        p.restore();

        if (showClickTarget && dst.width() > 0 && dst.height() > 0) {
            const double sx = double(dst.width()) / original.width();
            const double sy = double(dst.height()) / original.height();
            const QPointF center(dst.left() + (original.width() / 2.0 + clickOffset.x()) * sx,
                                 dst.top() + (original.height() / 2.0 + clickOffset.y()) * sy);
            p.setRenderHint(QPainter::Antialiasing);
            p.setPen(QPen(Qt::white, 2.8));
            p.drawEllipse(center, 4.5, 4.5);
            p.drawLine(QPointF(center.x() - 7, center.y()), QPointF(center.x() + 7, center.y()));
            p.drawLine(QPointF(center.x(), center.y() - 7), QPointF(center.x(), center.y() + 7));
            p.setPen(QPen(QColor("#dc2626"), 1.6));
            p.drawEllipse(center, 4.5, 4.5);
            p.drawLine(QPointF(center.x() - 7, center.y()), QPointF(center.x() + 7, center.y()));
            p.drawLine(QPointF(center.x(), center.y() - 7), QPointF(center.x(), center.y() + 7));
        }
    }

    void mousePressEvent(QMouseEvent* e) override {
        if (original.isNull()) return;
        const auto dst = target();
        const auto pos = e->position().toPoint();
        if (!dst.contains(pos) || dst.width() <= 0 || dst.height() <= 0) return;
        const auto point = pos - dst.topLeft();
        const int ix = qBound(0, point.x() * original.width() / dst.width(), original.width() - 1);
        const int iy = qBound(0, point.y() * original.height() / dst.height(), original.height() - 1);
        if (e->button() == Qt::LeftButton && pick) {
            pick(original.pixelColor(ix, iy));
        } else if (e->button() == Qt::RightButton && pickOffset) {
            pickOffset(QPoint(ix - original.width() / 2, iy - original.height() / 2));
        }
    }
};

// Frozen-frame screen snipper with 4x pixel magnifier loupe, live coords, and keyboard nudge.
class Snipper final : public QDialog {
    QImage frame;
    QPoint anchor, cursor;
    QSize clickSize;
    bool dragging = false;

public:
    QRect selection;

    Snipper(QWidget* parent, QScreen* display, const QImage& image)
        : QDialog(parent, Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint), frame(image) {
        setObjectName("snipper");
        setScreen(display);
        setGeometry(display->geometry());
        setCursor(Qt::BlankCursor);
        setAttribute(Qt::WA_OpaquePaintEvent);
        setMouseTracking(true);
        cursor = mapFromGlobal(QCursor::pos());
        if (!rect().contains(cursor)) cursor = rect().center();
        clickSize = QSize(qMax(1, qRound(32. * width() / frame.width())),
                          qMax(1, qRound(32. * height() / frame.height())));
        hover();
    }

    QRect mapped(QSize dest) const {
        auto x = [&](int v) { return qRound(double(v) * dest.width() / width()); };
        auto y = [&](int v) { return qRound(double(v) * dest.height() / height()); };
        return QRect(QPoint(x(selection.left()), y(selection.top())),
                     QPoint(x(selection.right() + 1) - 1, y(selection.bottom() + 1) - 1));
    }

private:
    void hover() {
        selection = QRect(QPoint(), clickSize);
        selection.moveCenter(cursor);
        selection.moveLeft(qBound(0,selection.left(),qMax(0,width()-selection.width())));
        selection.moveTop(qBound(0,selection.top(),qMax(0,height()-selection.height())));
        selection = selection.intersected(rect());
        update();
    }

    void keyReleaseEvent(QKeyEvent* e) override {
        if(e->key()==Qt::Key_Control)update();
        QDialog::keyReleaseEvent(e);
    }
    void keyPressEvent(QKeyEvent* e) override {
        if(e->key()==Qt::Key_Control){update();return;}
        if (e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) { accept(); return; }
        QPoint delta;
        switch (e->key()) {
        case Qt::Key_Left: delta.setX(-1); break;
        case Qt::Key_Right: delta.setX(1); break;
        case Qt::Key_Up: delta.setY(-1); break;
        case Qt::Key_Down: delta.setY(1); break;
        default: QDialog::keyPressEvent(e); return;
        }
        if (e->modifiers() & Qt::ShiftModifier) {
            clickSize = QSize(qBound(1, selection.width() + delta.x(), width()),
                              qBound(1, selection.height() + delta.y(), height()));
            cursor = selection.center();
        } else {
            cursor += delta;
            cursor.setX(qBound(0, cursor.x(), width() - 1));
            cursor.setY(qBound(0, cursor.y(), height() - 1));
        }
        hover();
    }

    void drawLoupe(QPainter& p) {
        if (frame.isNull() || width() <= 0 || height() <= 0) return;
        const int fx = qBound(0, qRound(double(cursor.x()) * frame.width() / width()), frame.width() - 1);
        const int fy = qBound(0, qRound(double(cursor.y()) * frame.height() / height()), frame.height() - 1);

        constexpr int kSrcRadius = 11; // 23x23 source pixels
        constexpr int kZoom = 5;       // 115x115 loupe viewport
        constexpr int kView = (kSrcRadius * 2 + 1) * kZoom;
        constexpr int kCardW = kView + 12;
        constexpr int kCardH = kView + 44;

        int lx = cursor.x() + 50;
        int ly = cursor.y() + 22;
        if (lx + kCardW > width() - 8) lx = cursor.x() - kCardW - 50;
        if (ly + kCardH > height() - 8) ly = cursor.y() - kCardH - 22;
        lx = qBound(6, lx, qMax(6, width() - kCardW - 6));
        ly = qBound(6, ly, qMax(6, height() - kCardH - 6));

        const QRect card(lx, ly, kCardW, kCardH);
        p.fillRect(card, QColor(13, 25, 43, 240));
        p.setPen(QPen(QColor(56, 189, 248), 1.2));
        p.drawRect(card);

        const QRect viewRect(lx + 6, ly + 6, kView, kView);
        for (int dy = -kSrcRadius; dy <= kSrcRadius; ++dy) {
            for (int dx = -kSrcRadius; dx <= kSrcRadius; ++dx) {
                const int sx = qBound(0, fx + dx, frame.width() - 1);
                const int sy = qBound(0, fy + dy, frame.height() - 1);
                p.fillRect(viewRect.left() + (dx + kSrcRadius) * kZoom,
                           viewRect.top() + (dy + kSrcRadius) * kZoom,
                           kZoom, kZoom, frame.pixelColor(sx, sy));
            }
        }
        // Highlight center pixel & crosshair
        const int cx = viewRect.left() + kSrcRadius * kZoom;
        const int cy = viewRect.top() + kSrcRadius * kZoom;
        p.setPen(QPen(QColor(255, 255, 255, 90), 1));
        p.drawLine(cx + kZoom / 2, viewRect.top(), cx + kZoom / 2, viewRect.bottom());
        p.drawLine(viewRect.left(), cy + kZoom / 2, viewRect.right(), cy + kZoom / 2);
        p.setPen(QPen(QColor(248, 113, 113), 1.5));
        p.drawRect(cx, cy, kZoom, kZoom);

        const QColor pxColor = frame.pixelColor(fx, fy);
        const QSize selSz = mapped(frame.size()).size();
        const QRect swatchRect(lx + 6, ly + kView + 10, 12, 12);
        p.fillRect(swatchRect, pxColor);
        p.setPen(QPen(QColor(255, 255, 255, 190), 1));
        p.drawRect(swatchRect);
        p.setPen(Qt::white);
        QFont f = p.font();
        f.setPointSize(8);
        p.setFont(f);
        p.drawText(QRect(lx + 22, ly + kView + 8, kCardW - 26, 16), Qt::AlignLeft | Qt::AlignVCenter,
                   QStringLiteral("(%1, %2)  %3").arg(fx).arg(fy).arg(pxColor.name().toUpper()));
        p.setPen(QColor(186, 230, 253));
        p.drawText(QRect(lx + 6, ly + kView + 24, kCardW - 12, 16), Qt::AlignLeft | Qt::AlignVCenter,
                   QStringLiteral("%1 × %2 px").arg(selSz.width()).arg(selSz.height()));
    }

    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.drawImage(rect(), frame);
        p.save();
        p.setClipRegion(QRegion(rect()).subtracted(selection));
        p.fillRect(rect(), QColor(9, 19, 38, 108));
        p.restore();
        QString text;
        if (!selection.isEmpty()) {
            p.save();
            p.setClipRegion(QRegion(rect()).subtracted(selection));
            p.setPen(QPen(Qt::black,3));
            p.drawRect(selection.adjusted(-2,-2,1,1));
            p.setPen(QPen(QColor("#42ff65"),1));
            p.drawRect(selection.adjusted(-2,-2,1,1));
            p.translate(selection.bottomRight()+QPoint(3,3));
            p.setRenderHint(QPainter::Antialiasing);
            p.setBrush(QColor("#34ef57"));
            p.setPen(QPen(Qt::black,1.4));
            p.drawPolygon(QPolygon{{0,0},{1,19},{6,14},{11,23},{15,21},{10,12},{17,12}});
            p.restore();
            const auto size = mapped(frame.size()).size();
            text = QString("%1 × %2 px   ·   ").arg(size.width()).arg(size.height())
                  + T("Click (32×32) or drag region   ·   Arrows move / Shift+Arrows resize   ·   Esc cancel",
                      "Щелчок (32×32) или рамка   ·   Стрелки / Shift+стрелки   ·   Esc отмена",
                      "Klick (32×32) oder Rahmen   ·   Pfeile / Umschalt+Pfeile   ·   Esc Abbruch");
        }
        QRect box = p.fontMetrics().boundingRect(text).adjusted(-14, -6, 14, 6);
        box.moveCenter(QPoint(width() / 2, selection.contains(QPoint(width() / 2, 34)) ? height() - 34 : 34));
        p.setClipRegion(QRegion(rect()).subtracted(selection.adjusted(-3,-3,3,3)));
        p.fillRect(box, QColor(13, 30, 53, 238));
        p.setPen(QPen(QColor(56, 189, 248, 200), 1));
        p.drawRect(box);
        p.setPen(Qt::white);
        p.drawText(box, Qt::AlignCenter, text);
        if(QGuiApplication::keyboardModifiers()&Qt::ControlModifier)drawLoupe(p);
    }

    void mousePressEvent(QMouseEvent* e) override {
        if (e->button() == Qt::RightButton) { reject(); return; }
        if (e->button() != Qt::LeftButton) return;
        cursor = anchor = e->position().toPoint();
        hover();
        dragging = true;
    }

    void mouseMoveEvent(QMouseEvent* e) override {
        cursor = e->position().toPoint();
        if (!dragging || anchor == cursor) { hover(); return; }
        selection = QRect(anchor, cursor).normalized().intersected(rect());
        update();
    }

    void mouseReleaseEvent(QMouseEvent* e) override {
        if (!dragging || e->button() != Qt::LeftButton) return;
        if (cursor != e->position().toPoint()) mouseMoveEvent(e);
        dragging = false;
        if (!selection.isEmpty()) accept();
    }
};

// Do not hide a QDialog that is in exec(). Qt treats hide() as the end of its modal loop.
struct FadedWindows {
    struct Window { QPointer<QWidget> widget; qreal opacity; };
    QList<Window> windows;

    explicit FadedWindows(QWidget* widget) {
        while (widget) {
            widget = widget->window();
            windows.append({widget, widget->windowOpacity()});
            widget->setWindowOpacity(0);
            widget = widget->parentWidget();
        }
    }

    ~FadedWindows() {
        for (const auto& win : windows) {
            if (win.widget) win.widget->setWindowOpacity(win.opacity > 0.05 ? win.opacity : 1.0);
        }
    }
};

enum class Task { Snip, Region, Test, Marker };

QScreen* screenForCursor(QWidget* fallback) {
    if (QScreen* atCursor = QGuiApplication::screenAt(QCursor::pos())) return atCursor;
    if (fallback && fallback->screen()) return fallback->screen();
    return QGuiApplication::primaryScreen();
}

} // namespace

bool captureScreenTemplate(QWidget* parent, PlatformBackend& platform, QImage& outImage) {
    FadedWindows hidden(parent);
    QGuiApplication::processEvents();
    if (!platform.isDryRun) QThread::msleep(140);

    QScreen* display = screenForCursor(parent);
    if (!display) return false;
    const QImage frame = platform.isDryRun && platform.screen
                             ? platform.screen->capture()
                             : display->grabWindow(0).toImage();
    if (frame.isNull()) return false;

    Snipper overlay(parent, display, frame);
    if (overlay.exec() != QDialog::Accepted) return false;
    outImage = frame.copy(overlay.mapped(frame.size()));
    outImage.setDevicePixelRatio(1);
    return !outImage.isNull();
}

struct PictureEditor::Impl {
    PictureEditor* ui;
    PlatformBackend& platform;
    const bool condition;
    Preview* preview = new Preview;
    QComboBox* screens = new QComboBox;
    QLabel* size = new QLabel;
    QPushButton* test = button(L("dlg.search_pic.view_pos"));
    QPushButton* color = button(L("dlg.search_pic.pick_color"));
    QColor key;
    QSpinBox *similarity, *timeout, *tolerance, *x, *y, *width, *height, *offsetX, *offsetY, *matchIdx;
    QCheckBox *neverTimeout, *disappear, *alpha, *transparent, *multiscale, *moveCursor, *region, *click, *twice;
    QComboBox* mouse = new QComboBox;
    QComboBox* missing = new QComboBox;
    QComboBox* windowCombo = new QComboBox;
    QLineEdit *varX, *varY, *varCount, *varAngle;
    QCheckBox *rotation, *circular, *markerCircular, *moveOnly, *follow, *onlyMoving;
    QSpinBox *radius, *markerScore, *duration, *interval, *jump, *motion;
    QComboBox* mode = new QComboBox;
    QLabel* badge = new QLabel;
    QPushButton* clearMarker = nullptr;
    QImage marker;
    QVariantList variants;
    QPointer<QThread> activeWorker;
    bool markerChanged = false;
    bool changed = false;
    bool busy = false;

    void setBusy(bool next) {
        if (busy == next) return;
        busy = next;
        if (ui && ui->onBusyChanged) ui->onBusyChanged(busy);
    }

    void stopWorker() {
        if (activeWorker) {
            QThread* w = activeWorker.data();
            activeWorker = nullptr;
            w->disconnect(ui);
            w->requestInterruption();
            w->quit();
            w->wait();
            delete w;
        }
        setBusy(false);
    }

    Impl(PictureEditor* editor, const Action& act, const Script& script, PlatformBackend& backend)
        : ui(editor), platform(backend), condition(act.type == ActionType::IfPictureExists) {
        const auto& params = act.params;
        variants=params.value("variants").toList();
        const auto spin = [&](const char* name, int fallback = 0, int min = -100000, int max = 100000) {
            auto* control = new QSpinBox;
            control->setObjectName(name);
            control->setRange(min, max);
            control->setValue(params.value(name, fallback).toInt());
            return control;
        };
        const auto check = [&](const char* name, const QString& caption, bool fallback = false) {
            auto* control = new QCheckBox(caption);
            control->setObjectName(name);
            control->setChecked(params.value(name, fallback).toBool());
            return control;
        };
        const auto tab = [](QTabWidget* tabs, const QString& name) {
            auto* page = new QWidget;
            auto* layout = new QFormLayout(page);
            layout->setContentsMargins(6, 6, 6, 6);
            layout->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
            layout->setVerticalSpacing(5);
            tabs->addTab(page, name);
            return layout;
        };

        auto* body = new QHBoxLayout(ui);
        body->setContentsMargins(0, 0, 0, 0);
        body->setSpacing(8);

        // Left column: Template preview + Cut / Load / Test Position buttons
        auto* panel = new QVBoxLayout;
        panel->setSpacing(4);
        auto* capture = button(L("dlg.search_pic.cut"));
        capture->setIcon(iconFor(Icon::Eye));
        auto* load = button(L("dlg.search_pic.load"));
        load->setIcon(iconFor(Icon::Folder));
        panel->addWidget(preview, 1);
        size->setAlignment(Qt::AlignCenter);
        panel->addWidget(size);
        panel->addWidget(screens);
        const auto displays = QGuiApplication::screens();
        for (int i = 0; i < displays.size(); ++i) {
            screens->addItem(T("Screen %1", "Экран %1", "Bildschirm %1").arg(i + 1));
        }
        const int curScr = int(displays.indexOf(screenForCursor(editor)));
        screens->setCurrentIndex(curScr >= 0 ? curScr : 0);
        screens->setVisible(displays.size() > 1);
        panel->addWidget(capture);
        panel->addWidget(load);
        test->setObjectName("testPosition");
        panel->addWidget(test);
        auto* help = button(T("Smart Click help","Как настроить умный клик","Hilfe zu Smart-Klick"));
        help->setObjectName("smartClickHelp");
        help->setIcon(iconFor(Icon::Help));
        help->setShortcut(QKeySequence::HelpContents);
        connect(help,&QPushButton::clicked,ui,[this]{showSmartClickHelp(ui);});
        panel->addWidget(help);
        body->addLayout(panel, 2);

        // Search, mask/area and target tracking share the same preview.
        auto* tabs = new QTabWidget;
        body->addWidget(tabs, 3);

        auto* mainTab = tab(tabs, condition
            ? T("Search", "Поиск", "Suche")
            : T("Smart Click", "Умный клик", "Smart-Klick"));

        // Click controls up front!
        click = check("clickOnFound", L("dlg.search_pic.click_found"), true);
        twice = check("doubleClick", T("Double-click", "Двойной", "Doppelt"));
        mouse->addItem(T("Left", "Левая", "Links"), "left");
        mouse->addItem(T("Right", "Правая", "Rechts"), "right");
        mouse->addItem(T("Middle", "Средняя", "Mitte"), "middle");
        mouse->setCurrentIndex(int(mouseButtonFromString(params.value("button").toString())));
        if (condition) click->setChecked(params.value("conditionClick").toBool());

        auto* clickRow = new QHBoxLayout;
        clickRow->setSpacing(6);
        clickRow->addWidget(click);
        clickRow->addWidget(mouse, 1);
        clickRow->addWidget(twice);
        mainTab->addRow(clickRow);

        offsetX = spin("offsetX");
        offsetY = spin("offsetY");
        offsetX->setPrefix("X: ");
        offsetY->setPrefix("Y: ");
        auto* offsetRow = new QHBoxLayout;
        offsetRow->setSpacing(6);
        offsetRow->addWidget(offsetX);
        offsetRow->addWidget(offsetY);
        mainTab->addRow(T("Click offset:", "Смещение клика:", "Klickversatz:"), offsetRow);


        moveOnly = check("moveOnFound", T("Move cursor without clicking", "Навести курсор без клика",
                                          "Zeiger ohne Klick bewegen"));
        if (condition || click->isChecked()) moveOnly->setChecked(false);
        connect(moveOnly,&QCheckBox::toggled,ui,[this](bool on) { if (on) click->setChecked(false); });
        connect(click,&QCheckBox::toggled,ui,[this](bool on) { if (on) moveOnly->setChecked(false); });
        mainTab->addRow(moveOnly);
        moveOnly->setVisible(!condition);
        connect(offsetX, &QSpinBox::valueChanged, ui, [this](int v) { preview->clickOffset.setX(v); preview->update(); });
        connect(offsetY, &QSpinBox::valueChanged, ui, [this](int v) { preview->clickOffset.setY(v); preview->update(); });

        similarity = spin("similarity", 95, 1, 100);
        similarity->setSuffix("%");
        timeout = spin("timeoutMs", 10000, 0, 86400000);
        timeout->setSuffix(" ms");
        auto* simRow = new QHBoxLayout;
        simRow->setSpacing(6);
        simRow->addWidget(similarity);
        simRow->addWidget(new QLabel(L("dlg.search_pic.timeout")));
        simRow->addWidget(timeout, 1);
        mainTab->addRow(L("dlg.search_pic.similarity"), simRow);

        missing->addItem(T("Continue", "Продолжить", "Fortsetzen"), "continue");
        missing->addItem(T("Report error / Stop", "Остановить с ошибкой", "Fehler melden"), "stop");
        missing->setCurrentIndex(!condition && params.value("onNotFound", "stop").toString() == "stop" ? 1 : 0);
        missing->setEnabled(!condition);
        mainTab->addRow(L("dlg.search_pic.on_not_found"), missing);

        moveCursor = check("moveCursorTopLeft", L("dlg.search_pic.cursor_zero"), true);
        if (condition) {
            moveCursor->setEnabled(click->isChecked());
            connect(click,&QCheckBox::toggled,moveCursor,&QCheckBox::setEnabled);
        }
        multiscale = check("multiScaleHiDpi", L("dlg.search_pic.hidpi"));
        rotation = check("rotation360", T("Search all rotations · 360° in 1° steps",
            "Искать при повороте на 360° с шагом 1°", "Alle Drehungen · 360° in 1°-Schritten"));
        rotation->setToolTip(T("Use a tight crop or a transparent background. Limit the search area for speed.",
            "Выделите объект плотно или используйте прозрачный фон. Для ускорения ограничьте область поиска.",
            "Motiv eng zuschneiden oder transparenten Hintergrund verwenden. Suchbereich für mehr Tempo begrenzen."));
        circular = check("circularMask", T("Circular mask (ignore crop corners)",
            "Круглая маска (игнорировать углы рамки)", "Kreismaske (Rahmenecken ignorieren)"));
        circular->setToolTip(T("Masks out rectangular corners so rotating game sprites match on changing backgrounds.",
            "Исключает углы рамки из сравнения. Помогает, если за объектом меняется фон.",
            "Blendet Ecken aus, damit gedrehte Motive auf wechselndem Hintergrund erkannt werden."));
        neverTimeout=check("neverTimeout",T("Never time out","Ждать до совпадения","Ohne Zeitlimit"));
        timeout->setDisabled(neverTimeout->isChecked());
        connect(neverTimeout,&QCheckBox::toggled,timeout,&QWidget::setDisabled);
        disappear = check("disappear", T("Wait until picture disappears", "Ждать исчезновения картинки", "Warten bis Bild verschwindet"));
        mainTab->addRow(neverTimeout);
        mainTab->addRow(disappear);
        mainTab->addRow(rotation);
        mainTab->addRow(circular);
        mainTab->addRow(moveCursor);
        mainTab->addRow(multiscale);

        // Tab 2: Transparency Mask, Search Region (ROI), Output Variables
        auto* advTab = tab(tabs, T("Mask & Area", "Маска и область", "Maske & Bereich"));
        alpha = check("useAlphaMask", L("dlg.search_pic.alpha"), true);
        transparent = check("useTransparentColor", L("dlg.search_pic.transparent"));
        tolerance = spin("colorTolerance", 10, 0, 255);
        key = QColor(params.value("transparentColor", "#ff00ff").toString());
        if (!key.isValid()) key = Qt::magenta;

        auto* colorRow = new QHBoxLayout;
        colorRow->setSpacing(6);
        colorRow->addWidget(transparent);
        colorRow->addWidget(color);
        colorRow->addWidget(tolerance);
        advTab->addRow(alpha);
        advTab->addRow(colorRow);

        windowCombo->setObjectName("windowTitle");
        windowCombo->setEditable(true);
        windowCombo->setMinimumContentsLength(14);
        windowCombo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        auto populateWindows = [this] {
            const QString cur = windowCombo->currentText();
            windowCombo->clear();
            windowCombo->addItem(QString());
            if (platform.windows) {
                QStringList titles;
                for (const auto& w : platform.windows->listWindows()) {
                    if (w.visible && !w.title.trimmed().isEmpty()) titles << w.title;
                }
                titles.removeDuplicates();
                windowCombo->addItems(titles);
            }
            windowCombo->setCurrentText(cur);
        };
        windowCombo->setCurrentText(params.value("windowTitle").toString());
        populateWindows();
        auto* refreshWin = button(T("Refresh", "Обновить", "Aktualisieren"));
        connect(refreshWin, &QPushButton::clicked, ui, populateWindows);
        auto* winRow = new QHBoxLayout;
        winRow->setSpacing(4);
        winRow->addWidget(windowCombo, 1);
        winRow->addWidget(refreshWin);
        advTab->addRow(T("Window ROI:", "Окно поиска:", "Suchfenster:"), winRow);

        region = new QCheckBox(T("Limit area", "Область поиска", "Suchbereich"));
        auto* select = button(T("Select…", "Выделить…", "Wählen…"));
        advTab->addRow(region, select);
        x = spin("roiX"); x->setPrefix("X:");
        y = spin("roiY"); y->setPrefix("Y:");
        width = spin("roiW", 0, 0); width->setPrefix("W:");
        height = spin("roiH", 0, 0); height->setPrefix("H:");
        auto* roiGrid = new QGridLayout;
        roiGrid->setSpacing(4);
        roiGrid->addWidget(x, 0, 0);
        roiGrid->addWidget(y, 0, 1);
        roiGrid->addWidget(width, 1, 0);
        roiGrid->addWidget(height, 1, 1);
        advTab->addRow(roiGrid);
        region->setChecked(width->value() && height->value());
        for (auto* control : {x, y, width, height}) {
            control->setEnabled(region->isChecked());
            connect(region, &QCheckBox::toggled, control, &QWidget::setEnabled);
        }

        auto* vars = new QHBoxLayout;
        vars->setSpacing(6);
        varX = new QLineEdit(params.value("varX").toString());
        varY = new QLineEdit(params.value("varY").toString());
        varCount = new QLineEdit(params.value("varCount").toString());
        varX->setPlaceholderText("varX");
        varY->setPlaceholderText("varY");
        varCount->setPlaceholderText("countVar");
        for (auto* field : {varX, varY, varCount}) {
            field->setValidator(new QRegularExpressionValidator(QRegularExpression("[A-Za-z0-9_]*"), field));
            vars->addWidget(field);
        }
        advTab->addRow(L("dlg.search_pic.save_vars"), vars);
        matchIdx = spin("matchIndex", 1, 1, 64);
        advTab->addRow(T("Target match #:", "Номер совпадения:", "Treffer-Nr.:"), matchIdx);
        varAngle = new QLineEdit(params.value("varAngle").toString());
        varAngle->setObjectName("varAngle");
        varAngle->setPlaceholderText("angle");
        varAngle->setValidator(new QRegularExpressionValidator(QRegularExpression("[A-Za-z0-9_]*"),varAngle));
        advTab->addRow(T("Angle variable", "Переменная угла", "Winkelvariable"),varAngle);

        auto* targets = tab(tabs,T("Target & marker","Цель и метка","Ziel & Marke"));
        mode->setObjectName("neighborMode");
        mode->addItem(T("Ignore marker","Не учитывать метку","Marke ignorieren"),"none");
        mode->addItem(T("Require marker nearby","Только с меткой рядом","Nur mit Marke in der Nähe"),"required");
        mode->addItem(T("Exclude if marker nearby","Только без метки рядом","Nur ohne Marke in der Nähe"),"excluded");
        mode->setCurrentIndex(qMax(0,mode->findData(params.value("neighborMode"))));
        targets->addRow(T("Filter","Отбор","Filter"),mode);
        marker = VisionEngine::decodePng(script.embeddedImages.value(params.value("neighborImageId").toString()));
        auto* pickMarker = button(T("Capture","Вырезать","Ausschneiden"));
        auto* loadMarker = button(T("Load…","Загрузить…","Öffnen…"));
        clearMarker = button(QStringLiteral("×"));
        clearMarker->setObjectName("clearNeighbor");
        clearMarker->setFixedWidth(28);
        clearMarker->setToolTip(T("Clear second image","Очистить вторую картинку","Zweites Bild entfernen"));
        pickMarker->setObjectName("captureNeighbor");
        loadMarker->setObjectName("loadNeighbor");
        badge->setAlignment(Qt::AlignCenter);
        badge->setFixedSize(72,46);
        {
            const auto pal = themePalette();
            badge->setStyleSheet(QStringLiteral("background:%1;color:%2;border:1px solid %3;border-radius:4px;")
                                     .arg(pal.surface.name(), pal.textMuted.name(), pal.border.name()));
        }
        auto* markerRow = new QHBoxLayout;
        markerRow->setSpacing(4);
        markerRow->addWidget(badge);
        markerRow->addWidget(pickMarker);
        markerRow->addWidget(loadMarker);
        markerRow->addWidget(clearMarker);
        targets->addRow(T("Second image","Вторая картинка","Zweites Bild"),markerRow);
        markerCircular = check("neighborCircularMask", T("Circular mask for second image",
            "Круглая маска для второй картинки", "Kreismaske für zweites Bild"));
        targets->addRow(markerCircular);
        radius=spin("neighborRadius",40,1,4096);
        radius->setSuffix(" px");
        markerScore=spin("neighborSimilarity",90,1,100);
        markerScore->setSuffix("%");
        auto* range=new QHBoxLayout;
        range->setSpacing(8);
        range->addWidget(radius);
        range->addWidget(new QLabel(T("Similarity","Точность","Ähnlichkeit")));
        range->addWidget(markerScore);
        targets->addRow(T("Radius","Радиус","Radius"),range);
        radius->setToolTip(T("Distance between centers of the two images.",
            "Расстояние между центрами двух картинок.","Abstand zwischen beiden Bildmitten."));
        auto* note = new QLabel(T("The cursor follows the first image. The second filters candidates.",
            "Курсор наводится на первую картинку. Вторая служит для отбора.",
            "Der Zeiger folgt dem ersten Bild. Das zweite filtert die Treffer."));
        note->setWordWrap(true);
        note->setObjectName("caption");
        targets->addRow(note);
        onlyMoving=check("onlyMoving",T("Only moving targets","Только движущиеся цели","Nur bewegte Ziele"));
        motion=spin("minMotion",2,1,1024);motion->setSuffix(" px");
        targets->addRow(onlyMoving,motion);
        follow=check("follow",T("Follow for","Следовать за целью","Ziel verfolgen"));
        follow->setChecked(!condition && params.value("trackMs").toInt()>0);
        duration=spin("trackMs",350,10,60000);
        if (!params.value("trackMs").toInt()) duration->setValue(350);
        duration->setSuffix(" ms");
        targets->addRow(follow,duration);
        follow->setVisible(!condition); duration->setVisible(!condition);
        interval=spin("trackIntervalMs",50,10,1000);interval->setSuffix(" ms");
        jump=spin("maxJump",32,1,1024);jump->setSuffix(" px");
        auto* sampling=new QHBoxLayout;
        sampling->setSpacing(8);
        sampling->addWidget(interval);
        sampling->addWidget(new QLabel(T("Max. shift","Макс. сдвиг","Max. Weg")));
        sampling->addWidget(jump);
        targets->addRow(T("Frame delay","Между кадрами","Bildpause"),sampling);
        auto* trackingHint = new QLabel(T("Click once after tracking. No click if the target or its condition is lost.",
              "Если клик включён, он произойдёт один раз в конце слежения. При потере цели клик отменяется.",
              "Ein Klick am Ende, sofern aktiviert. Bei Zielverlust wird der Klick verworfen."));
        trackingHint->setObjectName("caption");
        trackingHint->setWordWrap(true);
        targets->addRow(trackingHint);
        trackingHint->setVisible(!condition);
        const auto controls=[this] {
            const bool gone = disappear->isChecked();
            const bool clicking=!gone && click->isChecked();
            const bool tracking=!gone && follow->isChecked();
            const bool moving=onlyMoving->isChecked();
            click->setDisabled(gone);
            follow->setDisabled(gone);
            radius->setEnabled(mode->currentIndex()>0);
            markerScore->setEnabled(mode->currentIndex()>0);
            markerCircular->setEnabled(mode->currentIndex()>0 || !marker.isNull());
            duration->setEnabled(tracking);
            interval->setEnabled(tracking || moving);
            jump->setEnabled(tracking || moving);
            motion->setMaximum(jump->value());
            motion->setEnabled(moving);
            moveOnly->setEnabled(!condition && !gone);
            mouse->setEnabled(clicking);
            twice->setEnabled(clicking);
            preview->showClickTarget=clicking || tracking || (!gone && moveOnly->isChecked());
            offsetX->setEnabled(preview->showClickTarget);
            offsetY->setEnabled(preview->showClickTarget);
            preview->update();
        };
        for (auto* box:{click,moveOnly,follow,onlyMoving,disappear}) connect(box,&QCheckBox::toggled,ui,controls);
        connect(mode,&QComboBox::currentIndexChanged,ui,controls);
        connect(jump,&QSpinBox::valueChanged,ui,controls);
        connect(pickMarker,&QPushButton::clicked,ui,[this]{ start(Task::Marker); });
        connect(loadMarker,&QPushButton::clicked,ui,[this]{ loadImage(true); });
        connect(clearMarker,&QPushButton::clicked,ui,[this,controls]{
            marker = {};
            markerChanged = true;
            mode->setCurrentIndex(0);
            controls();
            update();
        });
        connect(markerCircular,&QCheckBox::toggled,ui,[this]{ update(); });
        controls();

        auto* alternatives=tab(tabs,T("Variants","Образцы","Varianten"));
        auto* list=new QListWidget;
        list->setIconSize(QSize(44,44));
        auto* score=new QSpinBox;
        score->setRange(1,100);
        score->setSuffix("%");
        auto* add=button(T("Add picture…","Добавить картинку…","Bild hinzufügen…"));
        auto* remove=button(T("Remove picture","Удалить картинку","Bild entfernen"));
        auto* variantsNote=new QLabel(T("Try these if the first picture is missing.",
            "Искать по очереди, если основная картинка не найдена.","Bei fehlendem Hauptbild der Reihe nach prüfen."));
        variantsNote->setWordWrap(true);
        variantsNote->setObjectName("caption");
        alternatives->addRow(variantsNote);
        alternatives->addRow(list);
        alternatives->addRow(L("dlg.search_pic.similarity"),score);
        alternatives->addRow(add,remove);
        auto label=[](int i,int s){return QString("#%1    %2%").arg(i+2).arg(s);};
        auto refresh=[=,this](int row){
            list->clear();
            for(int i=0;i<variants.size();++i){
                auto v=variants.at(i).toMap();
                auto img=VisionEngine::decodePng(QByteArray::fromBase64(v.value("png").toString().toLatin1()));
                new QListWidgetItem(QIcon(QPixmap::fromImage(img)),label(i,v.value("similarity",95).toInt()),list);
            }
            add->setEnabled(list->count()<9);
            score->setEnabled(list->count()>0);
            remove->setEnabled(list->count()>0);
            list->setCurrentRow(qMin(row,list->count()-1));
        };
        connect(list,&QListWidget::currentRowChanged,ui,[=,this](int i){
            if(i<0)return;
            QSignalBlocker guard(score);
            score->setValue(variants.value(i).toMap().value("similarity",95).toInt());
        });
        connect(score,&QSpinBox::valueChanged,ui,[=,this](int s){
            int i=list->currentRow();
            if(i<0)return;
            auto v=variants.at(i).toMap();
            v["similarity"]=s;
            variants[i]=v;
            list->item(i)->setText(label(i,s));
        });
        connect(remove,&QPushButton::clicked,ui,[=,this]{
            int i=list->currentRow();
            if(i>=0){variants.removeAt(i);refresh(i);}
        });
        connect(add,&QPushButton::clicked,ui,[=,this]{
            auto path=QFileDialog::getOpenFileName(ui,L("dlg.search_pic.load"),{},"Images (*.png *.bmp *.jpg *.jpeg *.webp)");
            if(path.isEmpty())return;
            QImageReader reader(path);
            reader.setAutoTransform(true);
            auto img=reader.read();
            if(img.isNull()){QMessageBox::warning(ui,L("dlg.search_pic.title"),reader.errorString());return;}
            variants.append(QVariantMap{{"png",QString::fromLatin1(VisionEngine::encodePng(img).toBase64())},
                {"similarity",similarity->value()}});
            refresh(variants.size()-1);
        });
        refresh(0);
        preview->original = VisionEngine::decodePng(script.embeddedImages.value(params.value("imageId").toString()));
        preview->clickOffset = QPoint(offsetX->value(), offsetY->value());
        preview->pick = [this, tabs](QColor c) {
            setColor(c);
            tabs->setCurrentIndex(1);
        };
        preview->pickOffset = [this, tabs](QPoint off) {
            if (!preview->showClickTarget) return;
            offsetX->setValue(off.x());
            offsetY->setValue(off.y());
            tabs->setCurrentIndex(0);
        };

        connect(load, &QPushButton::clicked, ui, [this] { loadImage(); });
        connect(color, &QPushButton::clicked, ui, [this] { setColor(QColorDialog::getColor(key, ui, color->text())); });
        connect(alpha, &QCheckBox::toggled, ui, [this] { update(); });
        connect(transparent, &QCheckBox::toggled, ui, [this] { update(); });
        connect(circular, &QCheckBox::toggled, ui, [this] { update(); });
        connect(tolerance, &QSpinBox::valueChanged, ui, [this] { update(); });
        connect(capture, &QPushButton::clicked, ui, [this] { start(Task::Snip); });
        connect(select, &QPushButton::clicked, ui, [this] { start(Task::Region); });
        connect(test, &QPushButton::clicked, ui, [this] { if (valid()) start(Task::Test); });
        update();
    }

    void setColor(QColor c) {
        if (!c.isValid()) return;
        key = c;
        transparent->setChecked(true);
        update();
    }

    void update() {
        clearMarker->setEnabled(!marker.isNull());
        if (marker.isNull()) {
            badge->setPixmap({});
            badge->setText(T("Empty","Нет","Leer"));
        } else {
            const QImage shown = markerCircular->isChecked() ? VisionEngine::applyCircularMask(marker) : marker;
            badge->setPixmap(QPixmap::fromImage(shown.scaled(66,40,Qt::KeepAspectRatio,Qt::SmoothTransformation)));
        }
        QPixmap swatch(14, 14);
        swatch.fill(key);
        {
            QPainter sp(&swatch);
            sp.setPen(QColor("#47586e"));
            sp.drawRect(0, 0, swatch.width() - 1, swatch.height() - 1);
        }
        color->setIcon(QIcon(swatch));
        color->setText(key.name().toUpper());
        tolerance->setEnabled(transparent->isChecked());
        const auto& image = preview->original;
        test->setEnabled(!image.isNull());
        size->setText(image.isNull() ? QString() : QString("%1 × %2 px").arg(image.width()).arg(image.height()));
        preview->masked = alpha->isChecked() ? image : image.convertToFormat(QImage::Format_RGB32);
        if (transparent->isChecked()) preview->masked = VisionEngine::applyColorKeyMask(preview->masked, key, tolerance->value());
        if (circular->isChecked()) preview->masked = VisionEngine::applyCircularMask(preview->masked);
        preview->update();
    }

    void setMarker(QImage image) {
        marker = std::move(image);
        marker.setDevicePixelRatio(1);
        markerChanged = true;
        if (!mode->currentIndex()) mode->setCurrentIndex(1);
        update();
    }

    void loadImage(bool secondary=false) {
        const QString path = QFileDialog::getOpenFileName(ui, L("dlg.search_pic.load"), {},
            T("Images", "Изображения", "Bilder") + " (*.png *.bmp *.jpg *.jpeg *.webp)");
        if (path.isEmpty()) return;
        QImageReader reader(path);
        reader.setAutoTransform(true);
        const auto image = reader.read();
        if (image.isNull()) {
            QMessageBox::warning(ui, L("dlg.search_pic.title"), reader.errorString());
            return;
        }
        if (secondary) {setMarker(image);return;}
        preview->original = image;
        changed = true;
        update();
    }

    bool valid() const {
        if (busy) return false;
        QString message;
        if (preview->original.isNull()) message = L("dlg.search_pic.no_image");
        else if (mode->currentIndex() && marker.isNull()) {
            message=T("Capture or load a second image.","Вырежьте или загрузите вторую картинку.",
                      "Zweites Bild aufnehmen oder laden.");
        } else if (!TargetQuery::fromParams(settings()).acceptsMarker(marker)) {
            message=T("The second image has no visible pixels.", "Во второй картинке нет видимых пикселей.",
                      "Das zweite Bild hat keine sichtbaren Pixel.");
        } else if (region->isChecked() && (!width->value() || !height->value())) {
            message = T("Set a nonzero region width and height.", "Укажите ненулевую ширину и высоту области.",
                        "Breite und Höhe müssen größer als null sein.");
        } else if (preview->masked.hasAlphaChannel()) {
            bool visible = false;
            for (int row = 0; row < preview->masked.height() && !visible; ++row) {
                for (int col = 0; col < preview->masked.width(); ++col) {
                    if (preview->masked.pixelColor(col, row).alpha() >= 128) { visible = true; break; }
                }
            }
            if (!visible) message = T("The mask excludes every pixel.", "Маска исключает все пиксели.", "Alle Pixel werden maskiert.");
        }
        if (message.isEmpty()) return true;
        QMessageBox::warning(ui, L("dlg.search_pic.title"), message);
        return false;
    }

    QVariantMap settings() const {
        return {
            {"neverTimeout",neverTimeout->isChecked()},{"disappear",disappear->isChecked()},
            {"windowTitle",windowCombo->currentText().trimmed()},
            {"variants",variants},{"similarity",similarity->value()}, {"timeoutMs",timeout->value()},
            {"moveCursorTopLeft",moveCursor->isChecked()}, {"multiScaleHiDpi",multiscale->isChecked()},
            {"rotation360",rotation->isChecked()}, {"circularMask",circular->isChecked()},
            {"useAlphaMask",alpha->isChecked()},
            {"useTransparentColor",transparent->isChecked()}, {"transparentColor",key.name()},
            {"colorTolerance",tolerance->value()}, {"roiX",region->isChecked()?x->value():0},
            {"roiY",region->isChecked()?y->value():0}, {"roiW",region->isChecked()?width->value():0},
            {"roiH",region->isChecked()?height->value():0}, {"clickOnFound",!condition && click->isChecked()},{"conditionClick",condition && click->isChecked()},
            {"moveOnFound",moveOnly->isChecked() && !click->isChecked()},
            {"doubleClick",twice->isChecked()}, {"button",mouse->currentData()},
            {"offsetX",offsetX->value()}, {"offsetY",offsetY->value()},
            {"varX",varX->text()}, {"varY",varY->text()}, {"varCount",varCount->text()},
            {"varAngle",varAngle->text()}, {"matchIndex",matchIdx->value()}, {"onNotFound",missing->currentData()},
            {"neighborMode",mode->currentData()}, {"neighborRadius",radius->value()},
            {"neighborSimilarity",markerScore->value()}, {"neighborCircularMask",markerCircular->isChecked()},
            {"onlyMoving",onlyMoving->isChecked()},
            {"trackMs",follow->isChecked()?duration->value():0}, {"trackIntervalMs",interval->value()},
            {"maxJump",jump->value()}, {"minMotion",motion->value()}
        };
    }

    void start(Task task) {
        if (busy) return;
        setBusy(true);
        auto hidden = std::make_shared<FadedWindows>(ui);
        QTimer::singleShot(platform.isDryRun ? 10 : 150, ui, [this, hidden, task]() mutable {
            if (!platform.screen) {
                hidden.reset();
                failed();
                return;
            }
            if (task == Task::Test) {
                const auto query = TargetQuery::fromParams(settings());
                const auto full = platform.screen->virtualScreenGeometry();
                const auto roi = query.primary.roi;
                QRect area = roi.isEmpty() ? full : roi.intersected(full);
                const QString winTitle = windowCombo->currentText().trimmed();
                if (!winTitle.isEmpty() && platform.windows) {
                    const uint64_t hwnd = platform.windows->findWindowByTitle(winTitle);
                    QRect winGeom;
                    if (hwnd != 0) {
                        for (const auto& w : platform.windows->listWindows()) {
                            if (w.handle == hwnd) { winGeom = w.geometry; break; }
                        }
                    }
                    if (!winGeom.isEmpty()) {
                        const QRect clipped = winGeom.intersected(full);
                        area = roi.isEmpty() ? clipped : roi.translated(winGeom.topLeft()).intersected(clipped);
                    } else {
                        area = {};
                    }
                }
                if (area.isEmpty()) { hidden.reset(); failed(); return; }
                QImage previous;
                if (query.onlyMoving) previous = platform.screen->capture(area);
                QTimer::singleShot(query.onlyMoving ? interval->value() : 0,ui,
                    [this, hidden, area, previous, query]() mutable {
                        const auto frame = platform.screen->capture(area);
                        hidden.reset();
                        if (frame.isNull()) { failed(); return; }
                        search(frame,area,query,previous);
                    });
                return;
            }
            QScreen* display = QGuiApplication::screens().value(screens->currentIndex());
            if (!display) display = screenForCursor(ui);
            const auto frame = platform.isDryRun ? platform.screen->capture() : display->grabWindow(0).toImage();
            if (frame.isNull()) {
                hidden.reset();
                failed();
                return;
            }
            Snipper overlay(ui, display, frame);
            if (overlay.exec() == QDialog::Accepted) {
                if (task == Task::Marker) {
                    setMarker(frame.copy(overlay.mapped(frame.size())));
                } else if (task == Task::Snip) {
                    preview->original = frame.copy(overlay.mapped(frame.size()));
                    preview->original.setDevicePixelRatio(1);
                    changed = true;
                    update();
                } else {
#ifdef Q_OS_MACOS
                    const auto selection = overlay.mapped(display->geometry().size());
#else
                    const auto selection = overlay.mapped(frame.size());
#endif
                    QRect chosen = selection.translated(physicalScreenOrigin(display));
                    const QString winTitle = windowCombo->currentText().trimmed();
                    if (!winTitle.isEmpty() && platform.windows) {
                        const uint64_t hwnd = platform.windows->findWindowByTitle(winTitle);
                        QRect winGeom;
                        if (hwnd != 0) {
                            for (const auto& w : platform.windows->listWindows()) {
                                if (w.handle == hwnd) { winGeom = w.geometry; break; }
                            }
                        }
                        if (!winGeom.isEmpty()) {
                            chosen = toWindowRelativeRoi(chosen, winGeom);
                        }
                    }
                    region->setChecked(true);
                    x->setValue(chosen.x());
                    y->setValue(chosen.y());
                    width->setValue(chosen.width());
                    height->setValue(chosen.height());
                }
            }
            hidden.reset();
            setBusy(false);
            ui->window()->activateWindow();
        });
    }

    void failed() {
        setBusy(false);
        QMessageBox::warning(ui, L("dlg.search_pic.title"),
            T("Cannot capture this screen area. Check the region and screen recording permissions.",
              "Не удалось получить снимок. Проверьте границы области и разрешения на захват экрана.",
              "Bildaufnahme fehlgeschlagen. Suchbereich und Bildschirmfreigabe prüfen."));
    }

    // Preview uses the same candidate selection and physical-to-screen mapping
    // as playback, but has no injector and never moves the pointer.
    void search(const QImage& frame, const QRect& area, const TargetQuery& query, const QImage& previous) {
        stopWorker();
        setBusy(true);
        ui->setEnabled(false);
        test->setText(T("Searching…", "Идёт поиск…", "Suche läuft…"));
        const auto result = std::make_shared<TargetResult>();
        auto* worker = QThread::create([frame, area, image=preview->original, query, result, mark=marker, previous] {
            *result = locateTarget(frame,area,image,mark,query,{},previous,[]{
                return !QThread::currentThread()->isInterruptionRequested();
            });
        });
        activeWorker = worker;
        connect(worker,&QThread::finished,ui,[this,worker,frame,area,result] {
            if (activeWorker == worker) activeWorker = nullptr;
            worker->deleteLater();
            ui->setEnabled(true);
            setBusy(false);
            test->setText(L("dlg.search_pic.view_pos"));
            const auto& hit = result->match;
            if (!hit.found) {
                QString msg = L("dlg.search_pic.not_found_msg");
                if (result->count > 0) {
                    msg += T("\nMatching targets: %1. Requested number: %2.",
                             "\nПодходящих целей: %1. Выбран номер %2.",
                             "\nPassende Ziele: %1. Gewählte Nummer: %2.")
                             .arg(result->count).arg(matchIdx->value());
                } else if (result->primaryCount > 0) {
                    msg += T("\nPrimary matches found: %1 (filtered out by marker/motion).",
                             "\nСовпадений первой картинки: %1 (отсеяны фильтром метки или движения).",
                             "\nTreffer des ersten Bildes: %1 (durch Marke/Bewegung gefiltert).")
                               .arg(result->primaryCount);
                }
                QMessageBox::information(ui,test->text(), msg);
                return;
            }
            const auto target = hit.center + QPoint(offsetX->value(),offsetY->value());
            QString label = L("dlg.search_pic.found_msg").arg(target.x()).arg(target.y())
                               .arg(hit.similarity * 100.,0,'f',1);
            if (rotation->isChecked()) label += T("\nAngle %1°","\nУгол %1°","\nWinkel %1°").arg(hit.angle);
            if (result->marker) label += T("\nMarker at %1, %2","\nМетка в точке %1, %2","\nMarke bei %1, %2")
                                        .arg(result->marker->x()).arg(result->marker->y());
            QMessageBox box(QMessageBox::Information,test->text(),label,QMessageBox::Ok,ui);
            auto pixel = [&](QPoint screen) {
                const auto d = screen-area.topLeft();
                return QPoint(qRound(double(d.x())*frame.width()/area.width()),
                              qRound(double(d.y())*frame.height()/area.height()));
            };
            const auto tl=pixel(hit.topLeft);
            const auto centerPx = pixel(hit.center);
            const int radPxX = qRound(double(radius->value()) * frame.width() / qMax(1, area.width()));
            const int radPxY = qRound(double(radius->value()) * frame.height() / qMax(1, area.height()));
            QRect rect(tl,pixel(hit.topLeft+QPoint(hit.matchSize.width(),hit.matchSize.height()))-QPoint(1,1));
            QRect context = rect;
            if (mode->currentIndex() > 0)
                context |= QRect(centerPx.x() - radPxX, centerPx.y() - radPxY, radPxX * 2 + 1, radPxY * 2 + 1);
            if (result->marker) context |= QRect(pixel(*result->marker),QSize(1,1));
            if (frame.rect().contains(pixel(target))) context |= QRect(pixel(target),QSize(1,1));
            context=context.adjusted(-30,-30,30,30).intersected(frame.rect());
            auto patch=frame.copy(context).convertToFormat(QImage::Format_ARGB32);
            QPainter paint(&patch);
            paint.setRenderHint(QPainter::Antialiasing);
            paint.translate(-context.topLeft());
            if (mode->currentIndex() > 0) {
                paint.setPen(QPen(QColor("#f59e0b"), 1.5, Qt::DashLine));
                paint.drawEllipse(centerPx, radPxX, radPxY);
            }
            paint.setPen(QPen(QColor("#00c8fa"),2));
            paint.drawRect(rect);
            if (result->marker) {
                paint.setPen(QPen(QColor("#ffd166"),2));
                paint.drawEllipse(pixel(*result->marker),8,8);
            }
            paint.setPen(QPen(QColor("#ed3050"),2));
            paint.drawEllipse(pixel(target),4,4);
            paint.end();
            box.setIconPixmap(QPixmap::fromImage(patch.scaled(250,160,Qt::KeepAspectRatio,Qt::SmoothTransformation)));
            box.exec();
        });
        worker->start();
    }

    bool commit(Action& action, Script& script) {
        if (!valid()) return false;
        auto images = script.embeddedImages;
        auto params = action.params;
        const auto save = [&](const char* name, const QImage& source, bool modified) {
            if (!modified && images.contains(params.value(name).toString())) return true;
            const auto png=VisionEngine::encodePng(source);
            if (png.isEmpty()) return false;
            const auto id="img_"+QUuid::createUuid().toString(QUuid::Id128);
            images.insert(id,png);
            params[name]=id;
            return true;
        };
        if (!save("imageId",preview->original,changed) ||
            (!marker.isNull() && !save("neighborImageId",marker,markerChanged))) {
            QMessageBox::warning(ui,L("dlg.search_pic.title"),
                T("Failed to encode the image.", "Не удалось сохранить картинку.", "Bild konnte nicht kodiert werden."));
            return false;
        }
        if (marker.isNull()) params.remove("neighborImageId");
        // A primary and a marker may refer to the same asset, including in
        // another step. Discard only assets exclusively replaced by this edit.
        for (auto k : {"imageId","neighborImageId"}) {
            const QString old = action.params.value(k).toString();
            if (old.isEmpty() || params.value("imageId")==old || params.value("neighborImageId")==old) continue;
            const auto shared = std::any_of(script.actions.cbegin(),script.actions.cend(),[&](const Action& other){
                return other.id != action.id && (other.params.value("imageId")==old || other.params.value("neighborImageId")==old);
            });
            if (!shared) images.remove(old);
        }
        params.insert(settings());
        script.embeddedImages=std::move(images);
        action.params=std::move(params);
        return true;
    }
};

PictureEditor::PictureEditor(QWidget* parent, const Action& action, const Script& script, PlatformBackend& platform)
    : QWidget(parent), d(std::make_unique<Impl>(this, action, script, platform)) {}

PictureEditor::~PictureEditor() {
    onBusyChanged = {};
    if (d) d->stopWorker();
}

void PictureEditor::closeEvent(QCloseEvent* event) {
    if (d) d->stopWorker();
    QWidget::closeEvent(event);
}

bool PictureEditor::isBusy() const { return d && d->busy; }

void PictureEditor::startSnip() { d->start(Task::Snip); }

bool PictureEditor::commit(Action& action, Script& script) { return d->commit(action, script); }

namespace {
class DistanceRuler final : public QDialog {
    QImage frame;
    QPoint originOffset;
    QPoint p1, p2, cursor;
    bool dragging = false;
    bool hasMeasure = false;

public:
    QPoint globalStart, globalEnd;

    DistanceRuler(QWidget* parent, QScreen* display, const QImage& image)
        : QDialog(parent, Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint),
          frame(image), originOffset(physicalScreenOrigin(display)) {
        setScreen(display);
        setGeometry(display->geometry());
        setCursor(Qt::CrossCursor);
        setAttribute(Qt::WA_OpaquePaintEvent);
        setMouseTracking(true);
        cursor = mapFromGlobal(QCursor::pos());
        if (!rect().contains(cursor)) cursor = rect().center();
    }

private:
    QPoint toGlobalPx(QPoint local) const {
        if (width() <= 0 || height() <= 0 || frame.isNull()) return originOffset + local;
        return originOffset + QPoint(qRound(double(local.x()) * frame.width() / width()),
                                     qRound(double(local.y()) * frame.height() / height()));
    }

    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.drawImage(rect(), frame);
        p.fillRect(rect(), QColor(0, 0, 0, 55));
        p.setPen(QPen(QColor(0, 0, 0, 140), 2));
        p.drawLine(cursor.x(), 0, cursor.x(), height());
        p.drawLine(0, cursor.y(), width(), cursor.y());
        p.setPen(QPen(QColor(255, 255, 255, 210), 1, Qt::DashLine));
        p.drawLine(cursor.x(), 0, cursor.x(), height());
        p.drawLine(0, cursor.y(), width(), cursor.y());

        QString hud;
        if (dragging || hasMeasure) {
            const QRect box = QRect(p1, p2).normalized();
            p.setPen(QPen(QColor(0, 0, 0, 190), 4));
            p.drawRect(box);
            p.setPen(QPen(QColor("#22c55e"), 2));
            p.drawRect(box);
            p.setPen(QPen(QColor(0, 0, 0, 190), 4));
            p.drawLine(p1, p2);
            p.setPen(QPen(QColor("#38bdf8"), 2, Qt::DashLine));
            p.drawLine(p1, p2);
            const QPoint g1 = toGlobalPx(p1), g2 = toGlobalPx(p2);
            const int dx = g2.x() - g1.x(), dy = g2.y() - g1.y();
            const int w = std::abs(dx) + 1, h = std::abs(dy) + 1;
            hud = QStringLiteral("Start: (%1, %2)  ·  End: (%3, %4)  ·  Δ=(%5, %6)  ·  %7×%8 px")
                      .arg(g1.x()).arg(g1.y()).arg(g2.x()).arg(g2.y()).arg(dx).arg(dy).arg(w).arg(h);
        } else {
            const QPoint g = toGlobalPx(cursor);
            QString hex;
            if (!frame.isNull() && width() > 0 && height() > 0) {
                const int fx = qBound(0, qRound(double(cursor.x()) * frame.width() / width()), frame.width() - 1);
                const int fy = qBound(0, qRound(double(cursor.y()) * frame.height() / height()), frame.height() - 1);
                hex = frame.pixelColor(fx, fy).name(QColor::HexRgb).toUpper();
            }
            hud = QStringLiteral("(%1, %2)  %3  ·  ")
                      .arg(g.x()).arg(g.y()).arg(hex)
                  + T("Drag to measure distance & rectangle · Esc cancel",
                      "Протяните для замера расстояния и области · Esc отмена",
                      "Ziehen zum Messen von Abstand & Bereich · Esc Abbruch");
        }
        QRect pill = p.fontMetrics().boundingRect(hud).adjusted(-14, -6, 14, 6);
        pill.moveCenter(QPoint(width() / 2, cursor.y() < 80 ? height() - 36 : 36));
        p.fillRect(pill, QColor(15, 23, 42, 238));
        p.setPen(QPen(QColor(56, 189, 248, 200), 1));
        p.drawRect(pill);
        p.setPen(Qt::white);
        p.drawText(pill, Qt::AlignCenter, hud);
    }

    void mousePressEvent(QMouseEvent* e) override {
        if (e->button() == Qt::RightButton) { reject(); return; }
        if (e->button() != Qt::LeftButton) return;
        p1 = p2 = cursor = e->position().toPoint();
        dragging = true;
        hasMeasure = true;
        update();
    }

    void mouseMoveEvent(QMouseEvent* e) override {
        cursor = e->position().toPoint();
        if (dragging) p2 = cursor;
        update();
    }

    void mouseReleaseEvent(QMouseEvent* e) override {
        if (!dragging || e->button() != Qt::LeftButton) return;
        p2 = cursor = e->position().toPoint();
        dragging = false;
        globalStart = toGlobalPx(p1);
        globalEnd = toGlobalPx(p2);
        accept();
    }
};
} // namespace

void measureScreenDistance(QWidget* parent, PlatformBackend& platform) {
    QScreen* display = QGuiApplication::screenAt(QCursor::pos());
    if (!display) display = QGuiApplication::primaryScreen();
    if (!display || !platform.screen) return;

    QImage shot;
    {
        FadedWindows fade(parent);
        QCoreApplication::processEvents();
        QThread::msleep(60);
        shot = platform.isDryRun ? platform.screen->capture() : display->grabWindow(0).toImage();
    }
    if (shot.isNull()) return;

    DistanceRuler ruler(parent, display, shot);
    if (ruler.exec() != QDialog::Accepted) return;

    const QPoint s = ruler.globalStart;
    const QPoint e = ruler.globalEnd;
    const int dx = e.x() - s.x(), dy = e.y() - s.y();
    const int rx = std::min(s.x(), e.x()), ry = std::min(s.y(), e.y());
    const int rw = std::abs(dx) + 1, rh = std::abs(dy) + 1;

    QDialog res(parent);
    res.setWindowTitle(T("Get Distance", "Линейка / Замер расстояния", "Abstand messen"));
    auto* lay = new QVBoxLayout(&res);
    auto* form = new QFormLayout;
    auto addCopyRow = [&](const QString& label, const QString& text) {
        auto* row = new QHBoxLayout;
        auto* edit = new QLineEdit(text);
        edit->setReadOnly(true);
        auto* btn = button(L("edit.copy").remove('&'));
        QObject::connect(btn, &QPushButton::clicked, &res, [text] {
            if (auto* cb = QGuiApplication::clipboard()) cb->setText(text);
        });
        row->addWidget(edit, 1);
        row->addWidget(btn);
        form->addRow(label, row);
    };
    addCopyRow(T("Start point", "Начальная точка", "Startpunkt"), QStringLiteral("%1, %2").arg(s.x()).arg(s.y()));
    addCopyRow(T("End point", "Конечная точка", "Endpunkt"), QStringLiteral("%1, %2").arg(e.x()).arg(e.y()));
    addCopyRow(T("Distance (dx, dy)", "Расстояние (dx, dy)", "Abstand (dx, dy)"), QStringLiteral("%1, %2").arg(dx).arg(dy));
    addCopyRow(T("Rectangle (x, y, w, h)", "Прямоугольник (x, y, w, h)", "Rechteck (x, y, w, h)"),
               QStringLiteral("%1, %2, %3, %4").arg(rx).arg(ry).arg(rw).arg(rh));
    lay->addLayout(form);
    auto* btns = new QDialogButtonBox(QDialogButtonBox::Close);
    btns->button(QDialogButtonBox::Close)->setText(L("dlg.common.close"));
    QObject::connect(btns, &QDialogButtonBox::rejected, &res, &QDialog::accept);
    lay->addWidget(btns);
    res.exec();
}

} // namespace openamk
