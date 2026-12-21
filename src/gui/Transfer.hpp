#pragma once

#include "core/Types.hpp"
#include <QList>

class QWidget;

namespace openamk {

bool importSteps(QWidget* parent, Script& draft, int pos);
bool exportSteps(QWidget* parent, const Script& script, const QList<int>& rows);

// File operations shared by the dialogs and tests. Positions are zero-based.
namespace transfer {
bool insertSteps(Script source, Script& draft, int pos, QString& error);
bool importFile(const QString& path, Script& draft, int pos, QString& error);
bool exportFile(const QString& path, const Script& script, QList<int> rows, QString& error);
}

} // namespace openamk
