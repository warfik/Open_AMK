#pragma once
#include "core/Types.hpp"

namespace openamk::record {
QStringList lines(const QVector<RecordedEvent>& events);
bool parse(const QStringList& lines, QVector<RecordedEvent>& result, int& badLine);
bool read(const QString& path, QVector<RecordedEvent>& result, QString& error);
bool write(const QString& path, const QVector<RecordedEvent>& events, QString& error);
QVector<Action> expand(const Action& recordAction);
}
