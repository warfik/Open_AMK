#include "core/OcrEngine.hpp"

#include <QDir>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryFile>
#include <algorithm>
#include <cmath>
#include <cstring>

#if defined(Q_OS_WIN)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <roapi.h>
#include <winstring.h>
#include <wrl/client.h>
#include <wrl/wrappers/corewrappers.h>
#include <windows.foundation.h>
#include <windows.foundation.collections.h>
#include <windows.globalization.h>
#include <windows.graphics.imaging.h>
#include <windows.media.ocr.h>
#include <MemoryBuffer.h>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>
#endif

namespace openamk {

#if defined(Q_OS_WIN)
namespace {

using Microsoft::WRL::ComPtr;
using Microsoft::WRL::Wrappers::HStringReference;
namespace WinFound = ABI::Windows::Foundation;
namespace WinColl = ABI::Windows::Foundation::Collections;
namespace WinGlob = ABI::Windows::Globalization;
namespace WinImg = ABI::Windows::Graphics::Imaging;
namespace WinOcr = ABI::Windows::Media::Ocr;

using OcrAsyncOp = WinFound::IAsyncOperation<WinOcr::OcrResult*>;
using OcrAsyncHandler = WinFound::IAsyncOperationCompletedHandler<WinOcr::OcrResult*>;

class OcrCompletionHandler final : public OcrAsyncHandler {
public:
    OcrCompletionHandler() = default;

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppvObject) override {
        if (!ppvObject) return E_POINTER;
        if (riid == __uuidof(IUnknown) || riid == __uuidof(OcrAsyncHandler)) {
            *ppvObject = static_cast<OcrAsyncHandler*>(this);
            AddRef();
            return S_OK;
        }
        *ppvObject = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++m_ref; }
    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG n = --m_ref;
        if (n == 0) delete this;
        return n;
    }
    HRESULT STDMETHODCALLTYPE Invoke(OcrAsyncOp*, AsyncStatus status) override {
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_status = status;
            m_done = true;
        }
        m_cv.notify_all();
        return S_OK;
    }

    bool wait(std::chrono::milliseconds timeout) {
        std::unique_lock<std::mutex> lock(m_mutex);
        const bool finished = m_cv.wait_for(lock, timeout, [this] { return m_done; });
        return finished && m_status == AsyncStatus::Completed;
    }

private:
    std::atomic<ULONG> m_ref{1};
    std::mutex m_mutex;
    std::condition_variable m_cv;
    bool m_done = false;
    AsyncStatus m_status = AsyncStatus::Started;
};

struct RoInitGuard {
    bool initialized = false;
    explicit RoInitGuard(RO_INIT_TYPE type) {
        const HRESULT hr = RoInitialize(type);
        initialized = SUCCEEDED(hr);
    }
    ~RoInitGuard() {
        if (initialized) RoUninitialize();
    }
};

QString hstringToQString(HSTRING hs) {
    if (!hs) return {};
    UINT32 len = 0;
    const wchar_t* buf = WindowsGetStringRawBuffer(hs, &len);
    return QString::fromWCharArray(buf, static_cast<qsizetype>(len));
}

OcrResult recognizeImageWinMta(const QImage& input, const QString& language) {
    OcrResult res;
    RoInitGuard ro(RO_INIT_MULTITHREADED);
    if (!ro.initialized) {
        res.error = QStringLiteral("Failed to initialize Windows Runtime (WinRT) for OCR");
        return res;
    }

    int scale = 1;
    QImage src = input;
    if (src.width() < 32 || src.height() < 32) {
        scale = 2;
        src = src.scaled(src.width() * scale, src.height() * scale,
                         Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    }
    src = src.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    if (src.isNull()) {
        res.error = QStringLiteral("Invalid image for OCR");
        return res;
    }

    // Create SoftwareBitmap (Bgra8 matches ARGB32_Premultiplied on little-endian Windows)
    ComPtr<WinImg::ISoftwareBitmapFactory> bmpFactory;
    HRESULT hr = RoGetActivationFactory(
        HStringReference(RuntimeClass_Windows_Graphics_Imaging_SoftwareBitmap).Get(),
        IID_PPV_ARGS(&bmpFactory));
    if (FAILED(hr) || !bmpFactory) {
        res.error = QStringLiteral("Windows.Graphics.Imaging.SoftwareBitmap unavailable");
        return res;
    }

    ComPtr<WinImg::ISoftwareBitmap> bitmap;
    hr = bmpFactory->CreateWithAlpha(
        WinImg::BitmapPixelFormat_Bgra8,
        src.width(),
        src.height(),
        WinImg::BitmapAlphaMode_Premultiplied,
        &bitmap);
    if (FAILED(hr) || !bitmap) {
        res.error = QStringLiteral("Failed to allocate SoftwareBitmap");
        return res;
    }

    {
        ComPtr<WinImg::IBitmapBuffer> buffer;
        hr = bitmap->LockBuffer(WinImg::BitmapBufferAccessMode_Write, &buffer);
        if (FAILED(hr) || !buffer) {
            res.error = QStringLiteral("Failed to lock SoftwareBitmap buffer");
            return res;
        }
        WinImg::BitmapPlaneDescription desc{};
        hr = buffer->GetPlaneDescription(0, &desc);
        if (FAILED(hr)) {
            res.error = QStringLiteral("Failed to read SoftwareBitmap plane description");
            return res;
        }
        ComPtr<WinFound::IMemoryBuffer> memBuf;
        ComPtr<WinFound::IMemoryBufferReference> memRef;
        ComPtr<Windows::Foundation::IMemoryBufferByteAccess> byteAccess;
        if (FAILED(buffer.As(&memBuf)) || FAILED(memBuf->CreateReference(&memRef)) ||
            FAILED(memRef.As(&byteAccess))) {
            res.error = QStringLiteral("Failed to acquire IMemoryBufferByteAccess");
            return res;
        }
        BYTE* dstBase = nullptr;
        UINT32 capacity = 0;
        hr = byteAccess->GetBuffer(&dstBase, &capacity);
        if (FAILED(hr) || !dstBase) {
            res.error = QStringLiteral("Failed to access SoftwareBitmap memory");
            return res;
        }
        const int rowBytes = src.width() * 4;
        if (desc.StartIndex < 0 || desc.Stride < rowBytes ||
            static_cast<UINT32>(desc.StartIndex) + static_cast<UINT32>(desc.Stride) * static_cast<UINT32>(src.height()) > capacity) {
            res.error = QStringLiteral("SoftwareBitmap buffer size mismatch");
            return res;
        }
        for (int y = 0; y < src.height(); ++y) {
            std::memcpy(dstBase + desc.StartIndex + y * desc.Stride, src.constScanLine(y), static_cast<size_t>(rowBytes));
        }
    }

    ComPtr<WinOcr::IOcrEngineStatics> ocrStatics;
    hr = RoGetActivationFactory(
        HStringReference(RuntimeClass_Windows_Media_Ocr_OcrEngine).Get(),
        IID_PPV_ARGS(&ocrStatics));
    if (FAILED(hr) || !ocrStatics) {
        res.error = QStringLiteral("Windows.Media.Ocr.OcrEngine unavailable");
        return res;
    }

    ComPtr<WinOcr::IOcrEngine> ocrEngine;
    const QString langTrimmed = language.trimmed();
    if (!langTrimmed.isEmpty()) {
        ComPtr<WinGlob::ILanguageFactory> langFactory;
        if (SUCCEEDED(RoGetActivationFactory(
                HStringReference(RuntimeClass_Windows_Globalization_Language).Get(),
                IID_PPV_ARGS(&langFactory))) && langFactory) {
            const std::wstring wLang = langTrimmed.toStdWString();
            ComPtr<WinGlob::ILanguage> winLang;
            if (SUCCEEDED(langFactory->CreateLanguage(HStringReference(wLang.c_str()).Get(), &winLang)) && winLang) {
                ocrStatics->TryCreateFromLanguage(winLang.Get(), &ocrEngine);
            }
        }
    }
    if (!ocrEngine) {
        ocrStatics->TryCreateFromUserProfileLanguages(&ocrEngine);
    }
    if (!ocrEngine) {
        res.error = QStringLiteral("No Windows OCR language pack installed");
        return res;
    }

    ComPtr<OcrAsyncOp> asyncOp;
    hr = ocrEngine->RecognizeAsync(bitmap.Get(), &asyncOp);
    if (FAILED(hr) || !asyncOp) {
        res.error = QStringLiteral("OcrEngine::RecognizeAsync failed");
        return res;
    }

    ComPtr<OcrCompletionHandler> handler;
    handler.Attach(new OcrCompletionHandler());
    hr = asyncOp->put_Completed(handler.Get());
    if (FAILED(hr)) {
        res.error = QStringLiteral("Failed to attach OCR completion handler");
        return res;
    }
    if (!handler->wait(std::chrono::seconds(15))) {
        res.error = QStringLiteral("OCR recognition timed out or failed");
        return res;
    }

    ComPtr<WinOcr::IOcrResult> ocrRes;
    hr = asyncOp->GetResults(&ocrRes);
    if (FAILED(hr) || !ocrRes) {
        res.error = QStringLiteral("Failed to read OCR results");
        return res;
    }

    ComPtr<WinColl::IVectorView<WinOcr::OcrLine*>> lines;
    hr = ocrRes->get_Lines(&lines);
    if (FAILED(hr) || !lines) {
        HSTRING hText = nullptr;
        if (SUCCEEDED(ocrRes->get_Text(&hText)) && hText) {
            res.fullText = hstringToQString(hText);
            WindowsDeleteString(hText);
        }
        res.ok = true;
        return res;
    }

    UINT32 lineCount = 0;
    lines->get_Size(&lineCount);
    QStringList lineTexts;
    for (UINT32 li = 0; li < lineCount; ++li) {
        ComPtr<WinOcr::IOcrLine> line;
        if (FAILED(lines->GetAt(li, &line)) || !line) continue;
        HSTRING hLine = nullptr;
        if (SUCCEEDED(line->get_Text(&hLine)) && hLine) {
            lineTexts.append(hstringToQString(hLine));
            WindowsDeleteString(hLine);
        }
        ComPtr<WinColl::IVectorView<WinOcr::OcrWord*>> words;
        if (SUCCEEDED(line->get_Words(&words)) && words) {
            UINT32 wordCount = 0;
            words->get_Size(&wordCount);
            for (UINT32 wi = 0; wi < wordCount; ++wi) {
                ComPtr<WinOcr::IOcrWord> word;
                if (FAILED(words->GetAt(wi, &word)) || !word) continue;
                HSTRING hWord = nullptr;
                WinFound::Rect r{};
                if (SUCCEEDED(word->get_Text(&hWord)) && SUCCEEDED(word->get_BoundingRect(&r))) {
                    const QString txt = hstringToQString(hWord);
                    if (hWord) WindowsDeleteString(hWord);
                    if (!txt.isEmpty()) {
                        OcrWord ow;
                        ow.text = txt;
                        ow.bounds = QRect(
                            int(std::lround(r.X / scale)),
                            int(std::lround(r.Y / scale)),
                            std::max(1, int(std::lround(r.Width / scale))),
                            std::max(1, int(std::lround(r.Height / scale))));
                        res.words.append(std::move(ow));
                    }
                } else if (hWord) {
                    WindowsDeleteString(hWord);
                }
            }
        }
    }
    res.fullText = lineTexts.join(QLatin1Char('\n'));
    res.ok = true;
    return res;
}

} // namespace
#endif // Q_OS_WIN

OcrResult OcrEngine::recognizeImage(const QImage& image, const QString& language) {
    OcrResult res;
    if (image.isNull() || image.width() <= 0 || image.height() <= 0) {
        res.error = QStringLiteral("Empty image passed to OCR");
        return res;
    }

#if defined(Q_OS_WIN)
    std::thread worker([&] {
        res = recognizeImageWinMta(image, language);
    });
    worker.join();
    return res;
#elif defined(Q_OS_MACOS)
    return detail::recognizeImageMac(image, language);
#else
    const QString tesseract = QStandardPaths::findExecutable(QStringLiteral("tesseract"));
    if (tesseract.isEmpty()) {
        res.error = QStringLiteral("Tesseract OCR not found in PATH (install tesseract-ocr)");
        return res;
    }
    QTemporaryFile tmp(QDir::tempPath() + QStringLiteral("/openamk_ocr_XXXXXX.png"));
    if (!tmp.open()) {
        res.error = QStringLiteral("Failed to create temporary OCR image");
        return res;
    }
    const QString tmpPath = tmp.fileName();
    tmp.close();
    if (!image.save(tmpPath, "PNG")) {
        res.error = QStringLiteral("Failed to write temporary PNG for OCR");
        return res;
    }
    QStringList args = {tmpPath, QStringLiteral("stdout"), QStringLiteral("--psm"), QStringLiteral("6"), QStringLiteral("tsv")};
    if (!language.trimmed().isEmpty()) {
        args << QStringLiteral("-l") << language.trimmed();
    }
    QProcess proc;
    proc.start(tesseract, args);
    if (!proc.waitForStarted(3000) || !proc.waitForFinished(15000)) {
        proc.kill();
        proc.waitForFinished(1000);
        res.error = QStringLiteral("Tesseract OCR timed out or failed to start");
        return res;
    }
    if (proc.exitStatus() != QProcess::NormalExit || proc.exitCode() != 0) {
        res.error = QString::fromUtf8(proc.readAllStandardError()).trimmed();
        if (res.error.isEmpty()) res.error = QStringLiteral("Tesseract exited with code %1").arg(proc.exitCode());
        return res;
    }
    const QString tsv = QString::fromUtf8(proc.readAllStandardOutput());
    const QStringList rows = tsv.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    QStringList lines;
    QStringList currentLineWords;
    int lastLineKey = -1;
    for (int i = 1; i < rows.size(); ++i) {
        const QStringList cols = rows.at(i).split(QLatin1Char('\t'));
        if (cols.size() < 12) continue;
        const QString wordText = cols.at(11).trimmed();
        if (wordText.isEmpty()) continue;
        const int block = cols.at(2).toInt();
        const int par = cols.at(3).toInt();
        const int line = cols.at(4).toInt();
        const int lineKey = (block << 20) ^ (par << 10) ^ line;
        if (lastLineKey != -1 && lineKey != lastLineKey && !currentLineWords.isEmpty()) {
            lines.append(currentLineWords.join(QLatin1Char(' ')));
            currentLineWords.clear();
        }
        lastLineKey = lineKey;
        currentLineWords.append(wordText);
        OcrWord ow;
        ow.text = wordText;
        ow.bounds = QRect(cols.at(6).toInt(), cols.at(7).toInt(),
                          std::max(1, cols.at(8).toInt()), std::max(1, cols.at(9).toInt()));
        res.words.append(std::move(ow));
    }
    if (!currentLineWords.isEmpty()) lines.append(currentLineWords.join(QLatin1Char(' ')));
    res.fullText = lines.join(QLatin1Char('\n'));
    res.ok = true;
    return res;
#endif
}

QStringList OcrEngine::availableLanguages() {
#if defined(Q_OS_WIN)
    QStringList out;
    std::thread worker([&] {
        RoInitGuard ro(RO_INIT_MULTITHREADED);
        if (!ro.initialized) return;
        ComPtr<WinOcr::IOcrEngineStatics> ocrStatics;
        if (FAILED(RoGetActivationFactory(
                HStringReference(RuntimeClass_Windows_Media_Ocr_OcrEngine).Get(),
                IID_PPV_ARGS(&ocrStatics))) || !ocrStatics) return;
        ComPtr<WinColl::IVectorView<WinGlob::Language*>> langs;
        if (FAILED(ocrStatics->get_AvailableRecognizerLanguages(&langs)) || !langs) return;
        UINT32 count = 0;
        langs->get_Size(&count);
        for (UINT32 i = 0; i < count; ++i) {
            ComPtr<WinGlob::ILanguage> l;
            if (FAILED(langs->GetAt(i, &l)) || !l) continue;
            HSTRING tag = nullptr;
            if (SUCCEEDED(l->get_LanguageTag(&tag)) && tag) {
                out.append(hstringToQString(tag));
                WindowsDeleteString(tag);
            }
        }
    });
    worker.join();
    return out;
#elif defined(Q_OS_MACOS)
    return detail::availableOcrLanguagesMac();
#else
    const QString tesseract = QStandardPaths::findExecutable(QStringLiteral("tesseract"));
    if (tesseract.isEmpty()) return {};
    QProcess p;
    p.start(tesseract, {QStringLiteral("--list-langs")});
    if (!p.waitForFinished(5000)) return {};
    QStringList lines = QString::fromUtf8(p.readAllStandardOutput()).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    if (!lines.isEmpty() && lines.first().contains(QStringLiteral("List of available"))) lines.removeFirst();
    for (auto& s : lines) s = s.trimmed();
    return lines;
#endif
}

} // namespace openamk
