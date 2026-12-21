#include "gui/Icons.hpp"
#include <QApplication>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <QRadialGradient>
#include <QStyle>
#include <QStyleFactory>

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
        p.setPen(Qt::NoPen);
        p.setBrush(blue);
        box(0, 0, 24, 24, 5.5);
        p.setBrush(Qt::white);
        p.drawPolygon(QPolygonF{{7.5, 5.5}, {18.2, 12.0}, {7.5, 18.5}});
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
    QApplication::setStyle(QStyleFactory::create("Fusion"));
    QFont baseFont = qApp->font();
    baseFont.setPointSize(9);
    qApp->setFont(baseFont);

    QPalette palette = qApp->style()->standardPalette();
    palette.setColor(QPalette::Window, QColor("#eef3fa"));
    palette.setColor(QPalette::Base, Qt::white);
    palette.setColor(QPalette::AlternateBase, QColor("#f7faff"));
    palette.setColor(QPalette::Button, QColor("#f7f9fd"));
    palette.setColor(QPalette::ButtonText, QColor("#17283d"));
    palette.setColor(QPalette::WindowText, QColor("#17283d"));
    palette.setColor(QPalette::Text, QColor("#17283d"));
    palette.setColor(QPalette::Highlight, QColor("#2463cc"));
    palette.setColor(QPalette::HighlightedText, Qt::white);
    qApp->setPalette(palette);
    qApp->setWindowIcon(iconFor(Icon::Logo));

    qApp->setStyleSheet(R"(
        QMenuBar, QMenu { background:#ffffff; color:#1b2f47; font-size:9pt; }
        QMenuBar { padding:1px 3px; border-bottom:1px solid #cfd9e8; }
        QMenuBar::item { padding:2px 7px; border-radius:3px; }
        QMenu { padding:1px; border:1px solid #646f81; background:#ffffff; color:black; }
        QMenu::item {
            padding:3px 20px 3px 28px;
            background:qlineargradient(x1:0,y1:0,x2:1,y2:0,stop:0 #b6d3ff,stop:0.105 #b6d3ff,stop:0.106 white,stop:1 white);
        }
        QMenu::item:selected, QMenuBar::item:selected { background:#dce9ff; color:#0f3f8c; }
        QMenu::separator { height:1px; background:#dfe6f0; margin:2px 4px; }

        QToolBar {
            padding:4px 3px;
            spacing:0px;
            background:qlineargradient(x1:0,y1:0,x2:0,y2:1, stop:0 #fafcff,stop:0.72 #e1eaf9, stop:1 #b9cbe7);
            border-bottom:1px solid #b8c7dc;
        }
        QToolBar::separator { width:1px; background:#b6c6dc; margin:3px 3px; }
        QToolButton {
            border:1px solid transparent;
            padding:1px 1px;
            border-radius:1px;
            font-weight:600;
            color:#142538;
        }
        QToolButton:hover, QToolButton:checked {
            background:#e3eeff;
            border-color:#9db9e2;
        }
        QToolButton#foldBtn, QToolButton#foldBtn:checked {
            background:transparent;
            border-color:transparent;
            padding:0px 2px; font-weight:normal;color:#143661;
        }
        QToolButton#foldBtn:hover { background:#dce8f8; }
        QToolButton::menu-button {
            border:none;
            width:13px;
            border-top-right-radius:4px;
            border-bottom-right-radius:4px;
        }
        QToolButton::menu-button:hover { background:#cfe0fb; }

        QToolButton#recordBtn, QToolButton#smartBtn, QToolButton#play {
            padding:1px 2px 1px 1px;
            font-size:9pt;
            font-weight:700;
            letter-spacing:0.2px;
        }
        QToolButton#recordBtn[recording="true"] {
            background:#fee2e2;
            border:1px solid #ef4444;
            color:#991b1b;
        }
        QToolButton#recordBtn:hover { background:#ffe4e6; border-color:#f87171; }
        QToolButton#smartBtn:hover { background:#fef3c7; border-color:#f59e0b; }
        QToolButton#play:hover { background:#dcfce7; border-color:#4ade80; }

        QFrame#railPanel {
            background:qlineargradient(x1:0,y1:0,x2:1,y2:0, stop:0 #f3f8ff,stop:0.70 #c4dcff, stop:1 #87aadd);
            border-right:1px solid #b7c7dc;
        }
        QToolButton#rail {
            padding:0px 12px 0px 0px;
            border-radius:3px;
        }
        QToolButton#rail:hover { background:#ffffff; border-color:#9cb8e0; }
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
            color:#243b56;
            padding:3px 6px;
            font-weight:600;
            font-size:8.5pt;
        }
        QTableView {
            background:#ffffff;
            border:1px solid #cad5e4;
            selection-background-color:#d4e6ff;
            selection-color:#10346e;
            font-size:9pt;
        }
        QTableView::item { padding:1px 6px; border-bottom:1px solid #eef2f8; }
        QTableView#steps { border:1px solid #8e9296; color:black; selection-background-color:#336bb7;selection-color:white; }
        QTableView#steps::item { padding:0px 2px;border:none; }
        QTableView#steps QHeaderView::section {
            border:1px solid #bcc4c9;
            background:qlineargradient(x1:0,y1:0,x2:0,y2:1, stop:0 #fcfdfe, stop:0.48 #e4e9ec,stop:0.55 #ccd5da,stop:1 #eef1f3);
            color:black; font-weight:normal;padding:1px 2px;
        }

        QFrame#optionsHeader {
            background:qlineargradient(x1:0,y1:0,x2:0,y2:1, stop:0 #a2b9d1, stop:1 #e7eef6);
            border-top:1px solid #b6c6dc;
            border-bottom:1px solid #c5d3e6;
        }
        QFrame#options { background:#f6f6f6;color:black; }

        QPushButton, QLineEdit, QComboBox, QAbstractSpinBox, QPlainTextEdit {
            padding:2px 6px;
            border:1px solid #b9c7da;
            border-radius:3px;
            background:#ffffff;
            min-height:19px;
        }
        QPushButton { padding:3px 10px; background:#f8fafd; color:#17283d; }
        QPushButton:default { background:#225cc4; border-color:#1c4ea8; color:#ffffff; }
        QPushButton:hover { border-color:#2662c6; background:#edf4ff; }
        QPushButton:default:hover { background:#1a4ca6; }
        QLineEdit:focus, QComboBox:focus, QAbstractSpinBox:focus { border-color:#2463cc; }
        QLineEdit:disabled, QComboBox:disabled, QAbstractSpinBox:disabled { background:#eaeff6; color:#8492a6; }
        QToolButton:disabled, QPushButton:disabled, QMenu::item:disabled { color:#94a3b8; }

        QGroupBox {
            font-weight:600;
            margin-top:8px;
            padding-top:7px;
            border:1px solid #cad5e5;
            border-radius:4px;
        }
        QGroupBox::title { subcontrol-origin:margin; left:8px; padding:0 4px; }

        QStatusBar {
            border-top:1px solid #c2d0e2;
            background:#e8f0fb;
            color:#344c68;
            font-size:8.5pt;
            min-height:20px;
        }
        QStatusBar::item { border:none; }
        QLabel#heading { font-size:13pt; font-weight:600; color:#233b57; }
        QLabel#caption { color:#5d718a; font-size:9pt; }
    )");
}

} // namespace openamk
