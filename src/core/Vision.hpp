#pragma once

#include "core/Platform.hpp"
#include "core/Types.hpp"
#include <QColor>
#include <QImage>
#include <QVector>
#include <optional>

namespace openamk {

class VisionEngine {
public:
    // Pure in-memory template matching with alpha mask, transparent color-key,
    // ROI restriction, early-reject RMSE scoring, coarse pyramid speedup, and optional HiDPI multi-scale.
    static TemplateMatch findTemplate(const QImage& haystack,
                                      const QImage& needle,
                                      const TemplateSearchParams& params = TemplateSearchParams{},
                                      const std::function<bool()>& keepGoing = {});

    // Finds all non-overlapping matches using Non-Maximum Suppression (NMS),
    // ordered top-to-bottom, left-to-right.
    static QVector<TemplateMatch> findAllTemplates(const QImage& haystack,
                                                   const QImage& needle,
                                                   const TemplateSearchParams& params = TemplateSearchParams{},
                                                   int maxMatches = 64,
                                                   const std::function<bool()>& keepGoing = {});

    // Helper: captures screen (optionally moving cursor to (0,0) first to prevent occlusion/hover),
    // runs template matching, and restores cursor if not clicking.
    static TemplateMatch findOnScreen(PlatformBackend& platform,
                                      const QImage& needle,
                                      const TemplateSearchParams& params,
                                      bool moveCursorTopLeft,
                                      bool restoreCursorAfter,
                                      const std::function<bool()>& keepGoing = {});

    static QVector<TemplateMatch> findAllOnScreen(PlatformBackend& platform,
                                                  const QImage& needle,
                                                  const TemplateSearchParams& params,
                                                  bool moveCursorTopLeft,
                                                  bool restoreCursorAfter,
                                                  int maxMatches = 64,
                                                  const std::function<bool()>& keepGoing = {});

    // Pixel color matching & search
    static bool matchColor(const QColor& a, const QColor& b, int tolerance = 10);
    static std::optional<QPoint> findPixelColor(const QImage& haystack,
                                                const QColor& target,
                                                int tolerance = 10,
                                                const QRect& roi = {});

    // Apply transparent color-key onto an ARGB32 copy (for previewing transparency mask)
    static QImage applyColorKeyMask(const QImage& src, const QColor& key, int tolerance);

    // Apply an inscribed ellipse/circle alpha mask onto an ARGB32 copy (ignores rectangular corners)
    static QImage applyCircularMask(const QImage& src);

    // Encode/decode QImage <-> PNG bytes for .oamk embedding
    static QByteArray encodePng(const QImage& image);
    static QImage decodePng(const QByteArray& bytes);
};

} // namespace openamk
