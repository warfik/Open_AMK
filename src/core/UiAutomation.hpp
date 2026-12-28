#pragma once

#include <QPoint>
#include <QRect>
#include <QString>

namespace openamk {

struct UiElementInfo {
    QString name;
    QString automationId;
    QString controlType;
    QString value;
    QRect bounds;
    QString windowTitle;
    bool valid = false;
};

class UiAutomation {
public:
    static UiElementInfo inspectAt(QPoint globalPoint, QString* errorOut = nullptr);
    static UiElementInfo inspectAtCursor(QString* errorOut = nullptr);
    static UiElementInfo findElement(const QString& windowTitle,
                                     const QString& name,
                                     const QString& automationId,
                                     const QString& controlType,
                                     QString* errorOut = nullptr);
    static bool invokeElement(const QString& windowTitle,
                              const QString& name,
                              const QString& automationId,
                              const QString& controlType,
                              bool* invokedByPatternOut = nullptr,
                              QRect* outBounds = nullptr,
                              QString* errorOut = nullptr);
    static bool getElementText(const QString& windowTitle,
                               const QString& name,
                               const QString& automationId,
                               const QString& controlType,
                               QString& outText,
                               QRect* outBounds = nullptr,
                               QString* errorOut = nullptr);
};

} // namespace openamk
