#pragma once
#include "core/Types.hpp"
#include <QIcon>

namespace openamk {
enum class Icon { Mouse, Keys, Eye, Image, Window, Folder, Condition, Variable, Loop, Function, Script,
                  Save, Record, Play, Stop, Up, Down, Remove, Pause, Step, Edit, Add, Help, Logo };
QIcon iconFor(Icon name);
void applyTheme(UiTheme theme = UiTheme::Light);
bool isDarkThemeActive();
}
