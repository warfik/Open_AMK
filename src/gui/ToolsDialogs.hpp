#pragma once

#include "core/Platform.hpp"

class QWidget;

namespace openamk {

bool editOptions(QWidget* parent, AppOptions& options);
bool editBindings(QWidget* parent, QVector<HotkeyBinding>& bindings);
bool editTasks(QWidget* parent, QVector<ScheduledTask>& tasks);
void showClicker(QWidget* parent, PlatformBackend platform, const HotkeyOptions& hotkeys = {});
void showPresser(QWidget* parent, PlatformBackend platform, const HotkeyOptions& hotkeys = {});

} // namespace openamk
