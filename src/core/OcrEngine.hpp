#pragma once

#include <QImage>
#include <QRect>
#include <QString>
#include <QStringList>
#include <QVector>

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
    static OcrResult recognizeImage(const QImage& image, const QString& language = {});
    static QStringList availableLanguages();
};

#if defined(Q_OS_MACOS)
namespace detail {
OcrResult recognizeImageMac(const QImage& image, const QString& language);
QStringList availableOcrLanguagesMac();
} // namespace detail
#endif

} // namespace openamk
