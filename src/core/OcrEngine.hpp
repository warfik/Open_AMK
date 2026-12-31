#pragma once

#include <QImage>
#include <QRect>
#include <QSize>
#include <QString>
#include <QStringList>
#include <QVector>
#include <functional>

namespace openamk {

struct OcrWord {
    QString text;
    QRect bounds; // Pixel coordinates within the input image
};

struct OcrResult {
    bool ok = false;
    QString fullText;
    QVector<OcrWord> words;
    QString error;
};

class OcrEngine {
public:
    static OcrResult recognizeImage(const QImage& image,
                                    const QString& language = {},
                                    const std::function<bool()>& pumpEvents = {});
    static QSize computeOcrScaledSize(QSize original, int maxDimension);
    static QStringList availableLanguages();
};

#if defined(Q_OS_MACOS)
namespace detail {
OcrResult recognizeImageMac(const QImage& image, const QString& language);
QStringList availableOcrLanguagesMac();
} // namespace detail
#endif

} // namespace openamk
