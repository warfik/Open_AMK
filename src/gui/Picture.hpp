#pragma once

#include "core/Platform.hpp"
#include <QImage>
#include <QWidget>
#include <memory>

namespace openamk {

// Captures a template region from the screen under the cursor while fading parent windows.
// Returns true if the user confirmed a non-empty selection.
bool captureScreenTemplate(QWidget* parent, PlatformBackend& platform, QImage& outImage);
void measureScreenDistance(QWidget* parent, PlatformBackend& platform);
void showSmartClickHelp(QWidget* parent);
QRect physicalToLogicalRect(const QRect& physicalRect);

class PictureEditor : public QWidget {
public:
    PictureEditor(QWidget* parent, const Action& action, const Script& script, PlatformBackend& platform);
    ~PictureEditor() override;

    void startSnip();
    bool commit(Action& action, Script& script);

private:
    struct Impl;
    std::unique_ptr<Impl> d;
};

} // namespace openamk
