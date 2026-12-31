#pragma once

#include "core/Platform.hpp"

class QWidget;

namespace openamk {

QString actionLabel(ActionType type);
QString filePropertyLabel(const QString& property);

// Edits a staged copy. Cancel leaves both the action and its embedded assets untouched.
bool editAction(QWidget* parent, Action& action, Script& script, PlatformBackend& platform,
                bool startSnip = false);

} // namespace openamk
