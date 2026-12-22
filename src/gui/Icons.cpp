#include "gui/Icons.hpp"
#include <QApplication>
#include <QFile>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <QRadialGradient>
#include <QStyle>
#include <QStyleFactory>
#include <QStyleHints>

namespace openamk {

QIcon iconFor(Icon name) {
    QPixmap map(96, 96);
    map.fill(Qt::transparent);
    QPainter p(&map);
    p.setRenderHint(QPainter::Antialiasing);
    p.scale(4.0, 4.0);

    const QColor ink("#2c4159"), blue("#1e5cc6"), teal("#0d8a72"),
                 red("#dc2626"), green("#22a33f"), amber("#d9820b"), purple("#6b4cc2");
    auto pen = [&](QColor c, qreal w = 1.7) {
        p.setPen(QPen(c, w, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    };
    auto box = [&](qreal x, qreal y, qreal w, qreal h, qreal r = 2.0) {
        p.drawRoundedRect(QRectF(x, y, w, h), r, r);
    };

    pen(ink);
    using I = Icon;
    switch (name) {
    case I::Mouse: {
        QLinearGradient g(0, 2, 0, 22);
        g.setColorAt(0, QColor("#ffffff"));
        g.setColorAt(1, QColor("#dbe6f4"));
        p.setBrush(g);
        pen(QColor("#526985"), 1.5);
        box(5.5, 2.0, 13.0, 20.0, 6.5);
        // Highlight left mouse button
        QPainterPath lbtn;
        lbtn.moveTo(12, 2.2);
        lbtn.lineTo(12, 10.5);
        lbtn.lineTo(5.8, 10.5);
        lbtn.quadTo(5.8, 2.5, 12, 2.2);
        p.fillPath(lbtn, QColor("#f59e0b"));
        p.drawLine(QPointF(5.8, 10.5), QPointF(18.2, 10.5));
        p.drawLine(QPointF(12.0, 2.3), QPointF(12.0, 10.5));
        break;
    }
    case I::Keys: {
        p.setBrush(QColor("#eef3fa"));
        pen(QColor("#4e6580"), 1.5);
        box(1.5, 5.5, 21.0, 13.5, 2.0);
        pen(blue, 1.6);
        for (int x = 5; x <= 19; x += 3) {
            p.drawPoint(x, 9);
            p.drawPoint(x, 12);
        }
        p.drawLine(7, 15, 17, 15);
        break;
    }
    case I::Eye:
    case I::Image: {
        // Golden-amber eye with vivid blue iris (Smart Click emblem)
        QPainterPath outer;
        outer.moveTo(1.8, 12.0);
        outer.quadTo(12.0, 3.2, 22.2, 12.0);
        outer.quadTo(12.0, 20.8, 1.8, 12.0);
        QLinearGradient lid(0, 5, 0, 19);
        lid.setColorAt(0, QColor("#fbbf24"));
        lid.setColorAt(1, QColor("#c86d09"));
        p.setBrush(lid);
        pen(QColor("#9a5206"), 1.4);
        p.drawPath(outer);

        QPainterPath sclera;
        sclera.moveTo(3.8, 12.0);
        sclera.quadTo(12.0, 6.2, 20.2, 12.0);
        sclera.quadTo(12.0, 17.8, 3.8, 12.0);
        p.setPen(Qt::NoPen);
        p.setBrush(Qt::white);
        p.drawPath(sclera);

        QRadialGradient iris(12.0, 12.0, 4.6);
        iris.setColorAt(0, QColor("#38bdf8"));
        iris.setColorAt(0.7, QColor("#1d4ed8"));
        iris.setColorAt(1, QColor("#1e3a8a"));
        p.setBrush(iris);
        p.drawEllipse(QPointF(12.0, 12.0), 4.3, 4.3);

        p.setBrush(QColor("#0b132b"));
        p.drawEllipse(QPointF(12.0, 12.0), 1.9, 1.9);
        p.setBrush(Qt::white);
        p.drawEllipse(QPointF(10.7, 10.6), 0.9, 0.9);
        break;
    }
    case I::Window: {
        p.setBrush(QColor("#dce7f7"));
        pen(QColor("#6a829f"), 1.3);
        box(2.0, 3.5, 16.0, 12.5, 1.8);
        p.setBrush(Qt::white);
        pen(QColor("#365378"), 1.5);
        box(5.5, 7.0, 16.5, 13.5, 1.8);
        p.fillRect(QRectF(6.2, 7.7, 15.1, 3.2), QColor("#3b82f6"));
        break;
    }
    case I::Folder: {
        pen(QColor("#b4690e"), 1.4);
        p.setBrush(QColor("#fde68a"));
        p.drawPolygon(QPolygonF{{2, 5.5}, {9, 5.5}, {11, 7.5}, {20.5, 7.5}, {20.5, 19}, {2, 19}});
        QLinearGradient fg(0, 9, 0, 19);
        fg.setColorAt(0, QColor("#fcd34d"));
        fg.setColorAt(1, QColor("#f59e0b"));
        p.setBrush(fg);
        p.drawPolygon(QPolygonF{{2, 19}, {4.5, 10}, {22, 10}, {19.5, 19}});
        break;
    }
    case I::Condition:
    case I::Variable:
    case I::Function: {
        p.setBrush(QColor("#ffffff"));
        const QColor border = (name == I::Condition) ? QColor("#3b6ea8")
                            : (name == I::Variable)  ? QColor("#2a6cb8")
                                                     : purple;
        pen(border, 1.5);
        box(2.0, 4.0, 20.0, 16.0, 2.5);
        QFont f = p.font();
        f.setPixelSize(name == I::Variable ? 11 : 12);
        f.setBold(true);
        p.setFont(f);
        p.setPen(name == I::Function ? purple : QColor("#162c46"));
        const QString txt = (name == I::Condition) ? QStringLiteral("if")
                          : (name == I::Variable)  ? QStringLiteral("XY")
                                                   : QStringLiteral("fx");
        p.drawText(QRectF(2, 4, 20, 16), Qt::AlignCenter, txt);
        break;
    }
    case I::Loop: {
        pen(green, 2.2);
        p.setBrush(Qt::NoBrush);
        p.drawArc(QRectF(4, 4, 16, 16), 35 * 16, 135 * 16);
        p.drawArc(QRectF(4, 4, 16, 16), 215 * 16, 135 * 16);
        p.setBrush(green);
        p.setPen(Qt::NoPen);
        p.drawPolygon(QPolygonF{{19.5, 4.2}, {22.0, 9.2}, {16.5, 8.5}});
        p.drawPolygon(QPolygonF{{4.5, 19.8}, {2.0, 14.8}, {7.5, 15.5}});
        break;
    }
    case I::Script: {
        p.setBrush(Qt::white);
        pen(QColor("#4f6886"), 1.5);
        box(4.5, 2.5, 15.0, 19.0, 1.8);
        pen(blue, 1.5);
        for (int y = 7; y <= 17; y += 3) p.drawLine(8, y, 16, y);
        break;
    }
    case I::Save: {
        p.setBrush(QColor("#3b669c"));
        pen(QColor("#23436b"), 1.4);
        p.drawPolygon(QPolygonF{{3, 3}, {17.5, 3}, {21, 6.5}, {21, 21}, {3, 21}});
        p.setBrush(QColor("#e8eef6"));
        box(7.5, 3.2, 7.5, 5.8, 0.8);
        p.setBrush(Qt::white);
        box(6.5, 13.0, 11.0, 7.8, 0.8);
        break;
    }
    case I::Record: {
        QRadialGradient rg(9.0, 8.0, 12.0);
        rg.setColorAt(0.0, QColor("#ff7b7b"));
        rg.setColorAt(0.45, QColor("#ef2323"));
        rg.setColorAt(1.0, QColor("#991b1b"));
        p.setBrush(rg);
        pen(QColor("#7f1d1d"), 1.2);
        p.drawEllipse(QPointF(12.0, 12.0), 9.2, 9.2);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(255, 255, 255, 95));
        p.drawEllipse(QPointF(9.3, 8.2), 3.4, 2.1);
        break;
    }
    case I::Play: {
        QLinearGradient gg(0, 2, 0, 22);
        gg.setColorAt(0.0, QColor("#6ee755"));
        gg.setColorAt(0.5, QColor("#22a83a"));
        gg.setColorAt(1.0, QColor("#157a29"));
        p.setBrush(gg);
        pen(QColor("#146c24"), 1.2);
        box(2.2, 2.2, 19.6, 19.6, 4.2);
        p.setPen(Qt::NoPen);
        p.setBrush(Qt::white);
        p.drawPolygon(QPolygonF{{8.6, 6.4}, {17.8, 12.0}, {8.6, 17.6}});
        break;
    }
    case I::Logo: {
        QLinearGradient bg(2, 2, 22, 22);
        bg.setColorAt(0.0, QColor("#2563eb"));
        bg.setColorAt(1.0, QColor("#0f3a8c"));
        p.setPen(QPen(QColor(255, 255, 255, 95), 0.7));
        p.setBrush(bg);
        box(0.8, 0.8, 22.4, 22.4, 5.5);
        // Smart-click amber target ring & dot
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(QColor("#fbbf24"), 1.7));
        p.drawEllipse(QPointF(9.2, 9.0), 4.0, 4.0);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor("#fbbf24"));
        p.drawEllipse(QPointF(9.2, 9.0), 1.8, 1.8);
        // Bold white cursor pointer locking onto the target
        p.setBrush(Qt::white);
        p.drawPolygon(QPolygonF{{9.6, 9.6}, {18.6, 13.0}, {14.8, 14.8}, {17.8, 17.8}, {16.2, 19.4}, {13.2, 16.4}, {11.4, 20.0}});
        break;
    }
    case I::Step: {
        pen(blue, 1.8);
        p.setBrush(blue);
        p.drawPolygon(QPolygonF{{5.5, 5.5}, {15.5, 12.0}, {5.5, 18.5}});
        p.drawLine(18.8, 5.5, 18.8, 18.5);
        break;
    }
    case I::Stop: {
        p.setBrush(red);
        pen(QColor("#991b1b"), 1.2);
        box(4.5, 4.5, 15.0, 15.0, 2.5);
        break;
    }
    case I::Pause: {
        p.setBrush(QColor("#34527a"));
        p.setPen(Qt::NoPen);
        box(6.0, 4.8, 4.0, 14.4, 1.2);
        box(14.0, 4.8, 4.0, 14.4, 1.2);
        break;
    }
    case I::Down:
    case I::Up: {
        if (name == I::Down) {
            p.translate(24, 24);
            p.rotate(180);
        }
        QLinearGradient ag(0, 3, 0, 21);
        ag.setColorAt(0, QColor("#d5f3ff"));
        ag.setColorAt(1, QColor("#6295c8"));
        p.setBrush(ag);
        pen(QColor("#4c7395"), 1.3);
        p.drawPolygon(QPolygonF{{12, 3.2}, {19.5, 11.0}, {15.0, 11.0}, {15.0, 20.5},
                                {9.0, 20.5}, {9.0, 11.0}, {4.5, 11.0}});
        break;
    }
    case I::Remove: {
        pen(red, 2.8);
        p.drawLine(QPointF(5.5, 5.5), QPointF(18.5, 18.5));
        p.drawLine(QPointF(18.5, 5.5), QPointF(5.5, 18.5));
        break;
    }
    case I::Edit: {
        p.setBrush(QColor("#eff6ff"));
        pen(QColor("#3b5b85"), 1.4);
        box(4.0, 4.0, 16.0, 16.0, 1.5);
        p.drawLine(12, 2, 12, 22);
        p.drawLine(2, 12, 22, 12);
        break;
    }
    case I::Add: {
        pen(teal, 2.4);
        p.drawLine(4.5, 12, 19.5, 12);
        p.drawLine(12, 4.5, 12, 19.5);
        break;
    }
    case I::Help: {
        QRadialGradient hg(9, 8, 13);
        hg.setColorAt(0, QColor("#60a5fa"));
        hg.setColorAt(1, QColor("#1d4ed8"));
        p.setBrush(hg);
        pen(QColor("#1e40af"), 1.2);
        p.drawEllipse(QPointF(12, 12), 9.2, 9.2);
        QFont f = p.font();
        f.setPixelSize(14);
        f.setBold(true);
        p.setFont(f);
        p.setPen(Qt::white);
        p.drawText(QRectF(0, 0, 24, 24), Qt::AlignCenter, QStringLiteral("?"));
        break;
    }
    }
    p.end();
    QIcon result(map);
    result.addPixmap(map,QIcon::Disabled);
    return result;
}

void applyTheme() {
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
    if (auto* hints = QGuiApplication::styleHints()) {
        hints->setColorScheme(Qt::ColorScheme::Light);
    }
#endif
    QApplication::setStyle(QStyleFactory::create("Fusion"));
    QFont baseFont = qApp->font();
    baseFont.setPointSize(9);
    qApp->setFont(baseFont);

    // Build an explicit light palette from scratch so OS dark-mode roles can never bleed in.
    QPalette palette;
    const QColor windowBg("#eef3fa");
    const QColor baseBg("#ffffff");
    const QColor altBaseBg("#f5f8fd");
    const QColor buttonBg("#f5f8fd");
    const QColor disabledBg("#e8eef6");
    const QColor primaryText("#17283d");
    const QColor buttonText("#142538");
    const QColor disabledText("#4d5f75");
    const QColor placeholderText("#52647a");
    const QColor accentBlue("#2463cc");
    const QColor inactiveSelBg("#dbe8fa");

    auto setAllGroups = [&](QPalette::ColorRole role, const QColor& active, const QColor& disabled) {
        palette.setColor(QPalette::Active, role, active);
        palette.setColor(QPalette::Inactive, role, active);
        palette.setColor(QPalette::Disabled, role, disabled);
    };

    setAllGroups(QPalette::Window, windowBg, windowBg);
    setAllGroups(QPalette::WindowText, primaryText, disabledText);
    setAllGroups(QPalette::Base, baseBg, disabledBg);
    setAllGroups(QPalette::AlternateBase, altBaseBg, QColor("#edf2f8"));
    setAllGroups(QPalette::ToolTipBase, baseBg, baseBg);
    setAllGroups(QPalette::ToolTipText, primaryText, disabledText);
    setAllGroups(QPalette::PlaceholderText, placeholderText, disabledText);
    setAllGroups(QPalette::Text, primaryText, disabledText);
    setAllGroups(QPalette::Button, buttonBg, disabledBg);
    setAllGroups(QPalette::ButtonText, buttonText, disabledText);
    setAllGroups(QPalette::BrightText, Qt::white, QColor("#e2e8f0"));
    setAllGroups(QPalette::Light, QColor("#ffffff"), QColor("#ffffff"));
    setAllGroups(QPalette::Midlight, QColor("#e5edf7"), QColor("#e8eef6"));
    setAllGroups(QPalette::Mid, QColor("#b7c6da"), QColor("#c6d2e2"));
    setAllGroups(QPalette::Dark, QColor("#7f93ad"), QColor("#94a6be"));
    setAllGroups(QPalette::Shadow, QColor("#475a73"), QColor("#64768c"));
    setAllGroups(QPalette::Link, QColor("#184587"), disabledText);
    setAllGroups(QPalette::LinkVisited, QColor("#5b3399"), disabledText);
#if QT_VERSION >= QT_VERSION_CHECK(6, 6, 0)
    setAllGroups(QPalette::Accent, accentBlue, QColor("#9bb5dc"));
#endif
    palette.setColor(QPalette::Active, QPalette::Highlight, accentBlue);
    palette.setColor(QPalette::Active, QPalette::HighlightedText, Qt::white);
    palette.setColor(QPalette::Inactive, QPalette::Highlight, inactiveSelBg);
    palette.setColor(QPalette::Inactive, QPalette::HighlightedText, primaryText);
    palette.setColor(QPalette::Disabled, QPalette::Highlight, QColor("#cbd7e8"));
    palette.setColor(QPalette::Disabled, QPalette::HighlightedText, QColor("#33475e"));

    qApp->setPalette(palette);
    const QString appIconRes = QStringLiteral(":/packaging/openamk.png");
    qApp->setWindowIcon(QFile::exists(appIconRes) ? QIcon(appIconRes) : iconFor(Icon::Logo));

    qApp->setStyleSheet(R"(
        QMainWindow, QDialog, QMessageBox {
            background:#eef3fa;
            color:#17283d;
        }
        QToolTip {
            background:#ffffff;
            color:#17283d;
            border:1px solid #8ea4c2;
            padding:3px 6px;
        }
        QLabel { color:#17283d; }
        QLabel:disabled { color:#4d5f75; }
        QCheckBox, QRadioButton { color:#17283d; spacing:5px; }
        QCheckBox:disabled, QRadioButton:disabled { color:#4d5f75; }

        QMenuBar, QMenu { background:#ffffff; color:#142538; font-size:9pt; }
        QMenuBar { padding:1px 3px; border-bottom:1px solid #cfd9e8; }
        QMenuBar::item { padding:2px 7px; border-radius:3px; background:transparent; color:#142538; }
        QMenuBar::item:selected, QMenuBar::item:pressed { background:#d4e6ff; color:#0f2e66; }
        QMenuBar::item:disabled { color:#4d5f75; }
        QMenu { padding:1px; border:1px solid #646f81; background:#ffffff; color:#142538; }
        QMenu::item {
            padding:3px 20px 3px 28px;
            color:#142538;
            background:qlineargradient(x1:0,y1:0,x2:1,y2:0,stop:0 #c8dfff,stop:0.105 #c8dfff,stop:0.106 #ffffff,stop:1 #ffffff);
        }
        QMenu::item:selected { background:#d4e6ff; color:#0f2e66; }
        QMenu::item:disabled { color:#4d5f75; }
        QMenu::item:disabled:selected {
            background:qlineargradient(x1:0,y1:0,x2:1,y2:0,stop:0 #c8dfff,stop:0.105 #c8dfff,stop:0.106 #ffffff,stop:1 #ffffff);
            color:#4d5f75;
        }
        QMenu::separator { height:1px; background:#dfe6f0; margin:2px 4px; }

        QToolBar {
            padding:4px 3px;
            spacing:0px;
            background:qlineargradient(x1:0,y1:0,x2:0,y2:1, stop:0 #fafcff,stop:0.72 #e4edfa, stop:1 #cad9ee);
            border-bottom:1px solid #b8c7dc;
            color:#142538;
        }
        QToolBar::separator { width:1px; background:#b6c6dc; margin:3px 3px; }
        QToolButton {
            border:1px solid transparent;
            padding:1px 1px;
            border-radius:1px;
            font-weight:600;
            background:transparent;
            color:#142538;
        }
        QToolButton:hover, QToolButton:checked {
            background:#e3eeff;
            border-color:#9db9e2;
            color:#0f2847;
        }
        QToolButton:pressed {
            background:#cfe2ff;
            border-color:#6d97d6;
            color:#0d2340;
        }
        QToolButton#foldBtn, QToolButton#foldBtn:checked {
            background:transparent;
            border-color:transparent;
            padding:0px 2px;
            font-weight:normal;
            color:#143661;
        }
        QToolButton#foldBtn:hover { background:#dce8f8; color:#0f2c52; }
        QToolButton#foldBtn:pressed { background:#c7dcf8; color:#0d2340; }
        QToolButton#foldBtn:disabled { color:#4d5f75; }
        QToolButton::menu-button {
            border:none;
            width:13px;
            border-top-right-radius:4px;
            border-bottom-right-radius:4px;
        }
        QToolButton::menu-button:hover { background:#cfe0fb; }
        QToolButton::menu-button:pressed { background:#bcd5f8; }

        QToolButton#recordBtn, QToolButton#smartBtn, QToolButton#play {
            padding:1px 2px 1px 1px;
            font-size:9pt;
            font-weight:700;
            letter-spacing:0.2px;
            color:#142538;
        }
        QToolButton#recordBtn[recording="true"] {
            background:#fee2e2;
            border:1px solid #dc2626;
            color:#881313;
        }
        QToolButton#recordBtn[recording="true"]:hover {
            background:#fecaca;
            border-color:#b91c1c;
            color:#7f1d1d;
        }
        QToolButton#recordBtn:hover { background:#ffe4e6; border-color:#f87171; color:#7f1d1d; }
        QToolButton#recordBtn:pressed { background:#fecdd3; border-color:#dc2626; color:#7f1d1d; }
        QToolButton#smartBtn:hover { background:#fef3c7; border-color:#f59e0b; color:#78350f; }
        QToolButton#smartBtn:pressed { background:#fde68a; border-color:#d97706; color:#6b2d0c; }
        QToolButton#play:hover { background:#dcfce7; border-color:#4ade80; color:#14532d; }
        QToolButton#play:pressed { background:#bbf7d0; border-color:#22c55e; color:#14532d; }

        QFrame#railPanel {
            background:qlineargradient(x1:0,y1:0,x2:1,y2:0, stop:0 #f3f8ff,stop:0.70 #cde1ff, stop:1 #9ab8e4);
            border-right:1px solid #b7c7dc;
        }
        QToolButton#rail {
            padding:0px 12px 0px 0px;
            border-radius:3px;
            background:transparent;
            color:#142538;
        }
        QToolButton#rail:hover { background:#ffffff; border-color:#9cb8e0; color:#142538; }
        QToolButton#rail:pressed, QToolButton#rail:checked { background:#e3eeff; border-color:#6d97d6; color:#0f2847; }
        QToolButton#rail::menu-indicator {
            subcontrol-position:right center;
            right:3px;
            width:7px;
            height:7px;
        }

        QHeaderView::section {
            border:none;
            border-right:1px solid #cbd6e6;
            border-bottom:1px solid #bfcddd;
            background:qlineargradient(x1:0,y1:0,x2:0,y2:1, stop:0 #f9fbff, stop:1 #dfe8f5);
            color:#17283d;
            padding:3px 6px;
            font-weight:600;
            font-size:8.5pt;
        }
        QHeaderView::section:hover {
            background:qlineargradient(x1:0,y1:0,x2:0,y2:1, stop:0 #ffffff, stop:1 #d3e2f7);
            color:#0f2847;
        }
        QTableCornerButton::section {
            background:#e8eff9;
            border:none;
            border-right:1px solid #cbd6e6;
            border-bottom:1px solid #bfcddd;
        }
        QTableView, QListView, QTreeView {
            background:#ffffff;
            alternate-background-color:#f5f8fd;
            color:#17283d;
            border:1px solid #b8c7dc;
            selection-background-color:#cfe2ff;
            selection-color:#0f2e66;
            font-size:9pt;
        }
        QTableView::item, QListView::item, QTreeView::item { padding:1px 6px; }
        QTableView::item { border-bottom:1px solid #eef2f8; }
        QTableView::item:selected, QListView::item:selected, QTreeView::item:selected {
            background:#cfe2ff;
            color:#0f2e66;
        }
        QTableView::item:selected:!active, QListView::item:selected:!active, QTreeView::item:selected:!active {
            background:#dbe8fa;
            color:#17283d;
        }
        QTableView#steps {
            background:#ffffff;
            border:1px solid #8e9296;
            color:#142538;
            selection-background-color:#cfe2ff;
            selection-color:#0f2e66;
        }
        QTableView#steps::item { padding:0px 2px; border:none; }
        QTableView#steps QHeaderView::section {
            border:1px solid #bcc4c9;
            background:qlineargradient(x1:0,y1:0,x2:0,y2:1, stop:0 #fcfdfe, stop:0.48 #e6ebef,stop:0.55 #d4dce1,stop:1 #eef1f3);
            color:#142538;
            font-weight:normal;
            padding:1px 2px;
        }
        QTableView#steps QHeaderView::section:hover {
            background:qlineargradient(x1:0,y1:0,x2:0,y2:1, stop:0 #ffffff, stop:0.48 #dde8f5,stop:0.55 #c9daf0,stop:1 #e8f0fa);
            color:#0f2847;
        }

        QTabWidget::pane {
            border:1px solid #b8c7dc;
            background:#f7faff;
            top:-1px;
        }
        QTabBar::tab {
            background:#dfe8f5;
            color:#243b56;
            border:1px solid #b8c7dc;
            border-bottom:none;
            padding:4px 11px;
            margin-right:2px;
            border-top-left-radius:3px;
            border-top-right-radius:3px;
        }
        QTabBar::tab:hover:!selected {
            background:#eaf2fd;
            color:#142538;
        }
        QTabBar::tab:selected {
            background:#ffffff;
            color:#0f2e66;
            font-weight:600;
            border-bottom:1px solid #ffffff;
        }
        QTabBar::tab:disabled {
            background:#e8eef6;
            color:#4d5f75;
        }

        QFrame#optionsHeader {
            background:qlineargradient(x1:0,y1:0,x2:0,y2:1, stop:0 #bdd0e4, stop:1 #e7eef6);
            border-top:1px solid #b6c6dc;
            border-bottom:1px solid #c5d3e6;
            color:#142538;
        }
        QFrame#options { background:#f6f6f6; color:#17283d; }

        QLineEdit, QComboBox, QAbstractSpinBox, QPlainTextEdit, QTextEdit {
            padding:2px 6px;
            border:1px solid #9eb2cc;
            border-radius:3px;
            background:#ffffff;
            color:#17283d;
            selection-background-color:#2463cc;
            selection-color:#ffffff;
            min-height:19px;
        }
        QComboBox QAbstractItemView {
            background:#ffffff;
            color:#17283d;
            border:1px solid #8ea4c2;
            selection-background-color:#cfe2ff;
            selection-color:#0f2e66;
            outline:none;
        }
        QPushButton {
            padding:3px 10px;
            border:1px solid #9eb2cc;
            border-radius:3px;
            background:#f5f8fd;
            color:#142538;
            min-height:19px;
        }
        QPushButton:hover {
            border-color:#2463cc;
            background:#e5f0ff;
            color:#0f2847;
        }
        QPushButton:pressed {
            border-color:#1c4ea8;
            background:#cfe2ff;
            color:#0d2340;
        }
        QPushButton:checked {
            border-color:#2463cc;
            background:#d4e6ff;
            color:#0f2e66;
        }
        QPushButton:checked:hover {
            border-color:#1c4ea8;
            background:#c0d9ff;
            color:#0d2340;
        }
        QPushButton:default {
            background:#1f57bc;
            border-color:#184599;
            color:#ffffff;
        }
        QPushButton:default:hover {
            background:#18479c;
            border-color:#133a80;
            color:#ffffff;
        }
        QPushButton:default:pressed {
            background:#133a80;
            border-color:#0e2c63;
            color:#ffffff;
        }
        QPushButton:disabled {
            background:#e8eef6;
            border-color:#c6d2e2;
            color:#4d5f75;
        }
        QPushButton:default:disabled {
            background:#c8d6ea;
            border-color:#aebfd6;
            color:#33475e;
        }
        QLineEdit:focus, QComboBox:focus, QAbstractSpinBox:focus, QPlainTextEdit:focus, QTextEdit:focus {
            border-color:#2463cc;
        }
        QLineEdit:disabled, QComboBox:disabled, QAbstractSpinBox:disabled, QPlainTextEdit:disabled, QTextEdit:disabled {
            background:#e8eef6;
            border-color:#c6d2e2;
            color:#4d5f75;
        }
        QToolButton:disabled { color:#4d5f75; }

        QGroupBox {
            color:#17283d;
            font-weight:600;
            margin-top:8px;
            padding-top:7px;
            border:1px solid #b8c7dc;
            border-radius:4px;
        }
        QGroupBox::title { subcontrol-origin:margin; left:8px; padding:0 4px; color:#17283d; }
        QGroupBox:disabled, QGroupBox::title:disabled { color:#4d5f75; }

        QProgressBar {
            border:1px solid #9eb2cc;
            border-radius:3px;
            background:#ffffff;
            color:#142538;
            text-align:center;
        }
        QProgressBar::chunk { background:#93c5fd; }

        QStatusBar {
            border-top:1px solid #c2d0e2;
            background:#e8f0fb;
            color:#1f354f;
            font-size:8.5pt;
            min-height:20px;
        }
        QStatusBar::item { border:none; }
        QLabel#heading { font-size:13pt; font-weight:600; color:#17283d; }
        QLabel#caption { color:#4a5d75; font-size:9pt; }
    )");
}

} // namespace openamk
