#pragma once

#include "core/Types.hpp"
#include <QByteArray>
#include <QString>
#include <QVector>

namespace openamk {

class ScriptIO {
public:
    static bool readLegacy(const QByteArray&,Script&,QString* error=nullptr);
    static bool writeLegacy(const QString&,const Script&,QString* error=nullptr);
    static QByteArray serializeToJson(const Script& script);
    static bool deserializeFromJson(const QByteArray& jsonBytes, Script& outScript, QString* errorOut = nullptr);

    static bool saveToFile(const QString& path, const Script& script, QString* errorOut = nullptr);
    static bool loadFromFile(const QString& path, Script& outScript, QString* errorOut = nullptr);

    // Mass variable rename across all action parameters; returns count of updated references
    static int renameVariable(Script& script, const QString& oldName, const QString& newName);
};

// Snapshot-based Undo/Redo stack (clean, bounded, O(1) undo/redo)
class CommandStack {
public:
    explicit CommandStack(int maxDepth = 100) : m_maxDepth(maxDepth) {}

    void clear(const Script& initial = Script{});
    void push(const Script& state);
    bool canUndo() const { return m_index > 0; }
    bool canRedo() const { return m_index + 1 < m_history.size(); }

    Script undo();
    Script redo();
    const Script& current() const;

private:
    int m_maxDepth = 100;
    int m_index = -1;
    QVector<Script> m_history;
};

// Compresses raw recorded mouse trajectories by dropping collinear/micro moves
// and accumulating dropped delays into the next retained event.
class TrajectoryOptimizer {
public:
    static QVector<RecordedEvent> optimize(const QVector<RecordedEvent>& input,
                                           int minDistancePx = 5,
                                           int minDelayMs = 15,
                                           bool mergeConsecutiveMoves = true);
};

} // namespace openamk
