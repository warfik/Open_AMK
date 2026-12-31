#pragma once
#include "core/Types.hpp"
#include <QColor>
#include <QIcon>

namespace openamk {
enum class Icon { Mouse, Keys, Eye, Image, Window, Folder, Condition, Variable, Loop, Function, Script,
                  Save, Record, Play, Stop, Up, Down, Remove, Pause, Step, Edit, Add, Help, Logo };

struct ThemePalette {
    QColor windowBg;
    QColor surface;
    QColor surfaceAlt;
    QColor border;
    QColor textPrimary;
    QColor textMuted;
    QColor accent;
    QColor accentError;
    QColor pillBg;
    QColor pillFg;
    QColor pillBorder;
    QColor debugHighlightBg;
    QColor disabledBg;
    QColor link;
    QColor eventDelay;
    QColor eventMouseMove;
    QColor eventKeyboard;
    QColor eventMouseClick;
};

QIcon iconFor(Icon name);
void applyTheme(UiTheme theme = UiTheme::Light);
bool isDarkThemeActive();
ThemePalette themePalette(bool dark = isDarkThemeActive());
double themeContrastRatio(const QColor& a, const QColor& b);
}
