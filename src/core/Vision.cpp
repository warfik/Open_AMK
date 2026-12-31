#include "core/Vision.hpp"

#include <QBuffer>
#include <QElapsedTimer>
#include <QMutex>
#include <QMutexLocker>
#include <QThread>
#include <QTransform>
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <deque>
#include <limits>
#include <memory>
#include <vector>
#if defined(__SSE2__) || defined(_M_X64)
#include <emmintrin.h>
#endif

namespace openamk {

namespace {

// Long scans yield periodically. The matcher remains independent of the GUI
// event loop, and callers can cancel before dispatching a click.
struct ScanControl {
    explicit ScanControl(const std::function<bool()>& cb) : callback(cb) { elapsed.start(); }
    const std::function<bool()>& callback;
    QElapsedTimer elapsed;
    bool cancelled = false;
    bool poll() {
        if (!callback || elapsed.elapsed() < 12) return true;
        elapsed.restart();
        cancelled = !callback();
        return !cancelled;
    }
};

struct PixelPoint {
    int dx = 0;
    int dy = 0;
    int r = 0;
    int g = 0;
    int b = 0;
    bool interior = false;
};

bool isColorTransparent(int r, int g, int b, const QColor& key, int tolerance) {
    return std::abs(r - key.red()) <= tolerance &&
           std::abs(g - key.green()) <= tolerance &&
           std::abs(b - key.blue()) <= tolerance;
}

inline bool isInsideEllipse(int x, int y, int w, int h) {
    if (w <= 2 || h <= 2) return true;
    const double cx = (w - 1) * 0.5;
    const double cy = (h - 1) * 0.5;
    const double rx = w * 0.5;
    const double ry = h * 0.5;
    const double nx = (x - cx) / rx;
    const double ny = (y - cy) / ry;
    return nx * nx + ny * ny <= 1.0;
}

std::vector<PixelPoint> buildMaskPoints(const QImage& needleArgb, const TemplateSearchParams& params,
                                        int alphaThreshold=128) {
    std::vector<PixelPoint> pts;
    const int nw = needleArgb.width();
    const int nh = needleArgb.height();
    pts.reserve(static_cast<size_t>(nw) * static_cast<size_t>(nh));

    for (int y = 0; y < nh; ++y) {
        const QRgb* row = reinterpret_cast<const QRgb*>(needleArgb.constScanLine(y));
        for (int x = 0; x < nw; ++x) {
            if (params.circularMask && !isInsideEllipse(x, y, nw, nh)) continue;
            const QRgb p = row[x];
            const int a = qAlpha(p);
            const int r = qRed(p);
            const int g = qGreen(p);
            const int b = qBlue(p);

            if (params.useAlphaMask && a < alphaThreshold) continue;
            if (params.useTransparentColor &&
                isColorTransparent(r, g, b, params.transparentColor, params.colorTolerance)) {
                continue;
            }
            pts.push_back(PixelPoint{x, y, r, g, b});
        }
    }
    // Test small patches of distinctive foreground colors first. A rejected
    // white toolbar should not require scanning thousands of white pixels
    // before comparing the first icon stroke.
    if (pts.size() >= 64) {
        const auto bucket = [](const PixelPoint& p) {
            return ((p.r >> 4) << 8) | ((p.g >> 4) << 4) | (p.b >> 4);
        };
        std::array<size_t, 4096> counts{};
        for (const auto& p : pts) ++counts[bucket(p)];
        std::partition(pts.begin(), pts.end(), [&](const PixelPoint& p) {
            return counts[bucket(p)] <= pts.size() / 4;
        });
    }
    return pts;
}

double scoreAt(const QImage& hayArgb, int ox, int oy, const std::vector<PixelPoint>& pts, double maxAllowedSq) {
    uint64_t sqSum = 0;
    const uint64_t maxSqInt = maxAllowedSq >= 0.0
        ? static_cast<uint64_t>(std::floor(maxAllowedSq))
        : 0ULL;
    const int count = static_cast<int>(pts.size());
    const auto* base = reinterpret_cast<const QRgb*>(hayArgb.constScanLine(oy)) + ox;
    const auto stride = hayArgb.bytesPerLine() / qsizetype(sizeof(QRgb));
    for (int i = 0; i < count; ++i) {
        const auto& pt = pts[static_cast<size_t>(i)];
        const QRgb hp = base[pt.dy * stride + pt.dx];
        const int dr = qRed(hp) - pt.r;
        const int dg = qGreen(hp) - pt.g;
        const int db = qBlue(hp) - pt.b;
        sqSum += static_cast<uint64_t>(dr * dr + dg * dg + db * db);
        if (sqSum > maxSqInt) {
            return -1.0; // Early reject
        }
    }
    const double denom = static_cast<double>(count) * 3.0 * 255.0 * 255.0;
    if (denom <= 0.0) return 0.0;
    return std::max(0.0, 1.0 - std::sqrt(static_cast<double>(sqSum) / denom));
}

double pixelMatchScoreAt(const QImage& hayArgb, int ox, int oy, const std::vector<PixelPoint>& pts,
                         int tol, int maxMismatches) {
    int mismatches = 0;
    const int count = static_cast<int>(pts.size());
    if (count <= 0) return -1.0;
    const auto* base = reinterpret_cast<const QRgb*>(hayArgb.constScanLine(oy)) + ox;
    const auto stride = hayArgb.bytesPerLine() / qsizetype(sizeof(QRgb));
    for (int i = 0; i < count; ++i) {
        const auto& pt = pts[static_cast<size_t>(i)];
        const QRgb hp = base[pt.dy * stride + pt.dx];
        if (std::abs(qRed(hp) - pt.r) > tol ||
            std::abs(qGreen(hp) - pt.g) > tol ||
            std::abs(qBlue(hp) - pt.b) > tol) {
            if (++mismatches > maxMismatches) {
                return -1.0; // Early reject
            }
        }
    }
    return static_cast<double>(count - mismatches) / static_cast<double>(count);
}

// A rectangular patch can be split into a constant RGB component and a
// zero-mean component. These are orthogonal. By the reverse triangle
// inequality, the distance between the norms of the zero-mean components
// is a lower bound on their distance. Rejecting only on this bound keeps
// the same RMSE threshold even for nearly uniform backgrounds.
struct PatchSums {
    int64_t r=0, g=0, b=0, sq=0;
    void add(QRgb c, int sign) {
        const int x=qRed(c), y=qGreen(c), z=qBlue(c);
        r+=sign*x; g+=sign*y; b+=sign*z;
        sq+=sign*(x*x+y*y+z*z);
    }
    void slide(const PatchSums& in, const PatchSums& out) {
        r+=in.r-out.r; g+=in.g-out.g; b+=in.b-out.b; sq+=in.sq-out.sq;
    }
    double contrast(int64_t n) const {
        return std::sqrt(double(n*sq-r*r-g*g-b*b));
    }
    double bound(const PatchSums& ref, double refContrast, int64_t n) const {
        const auto dr=r-ref.r, dg=g-ref.g, db=b-ref.b;
        const auto dc=contrast(n)-refContrast;
        return double(dr*dr+dg*dg+db*db)+dc*dc;
    }
};

// For a fully populated mask, compare contiguous rows without the point
// indirection. Accumulate in short batches to avoid overflow of SIMD lanes.
double rectangularScore(const QRgb* src, qsizetype srcStride, const QRgb* ref,
                        qsizetype refStride, int w, int h, double maxSq) {
    uint64_t sum=0;
    for (int y=0;y<h;++y) {
        const auto* a=src+y*srcStride;
        const auto* b=ref+y*refStride;
        int x=0;
#if defined(__SSE2__) || defined(_M_X64)
        const auto zero=_mm_setzero_si128();
        const auto rgb=_mm_set1_epi32(0x00ffffff);
        while (x<=w-4) {
            const int end=x+std::min(128,(w-x)&~3);
            auto acc=zero;
            for (;x<end;x+=4) {
                const auto p=_mm_loadu_si128(reinterpret_cast<const __m128i*>(a+x));
                const auto q=_mm_loadu_si128(reinterpret_cast<const __m128i*>(b+x));
                const auto diff=_mm_and_si128(rgb,_mm_or_si128(_mm_subs_epu8(p,q),_mm_subs_epu8(q,p)));
                const auto lo=_mm_unpacklo_epi8(diff,zero), hi=_mm_unpackhi_epi8(diff,zero);
                acc=_mm_add_epi32(acc,_mm_add_epi32(_mm_madd_epi16(lo,lo),_mm_madd_epi16(hi,hi)));
            }
            acc=_mm_add_epi32(acc,_mm_srli_si128(acc,8));
            sum+=_mm_cvtsi128_si32(_mm_add_epi32(acc,_mm_srli_si128(acc,4)));
            if (double(sum)>maxSq) return -1;
        }
#endif
        for (;x<w;++x) {
            const int dr=qRed(a[x])-qRed(b[x]), dg=qGreen(a[x])-qGreen(b[x]), db=qBlue(a[x])-qBlue(b[x]);
            sum+=dr*dr+dg*dg+db*db;
        }
        if (double(sum)>maxSq) return -1;
    }
    return std::max(0.,1.-std::sqrt(double(sum)/(double(w)*h*3.*255.*255.)));
}

template<typename Visit>
void scanExact(const QImage& hay, const QImage& needle, const std::vector<PixelPoint>& pts,
               const double& maxSq, ScanControl& control, Visit visit) {
    const int w=needle.width(), h=needle.height(), width=hay.width();
    const int64_t n=int64_t(w)*h;
    // At most 2^20 pixels keeps all products in PatchSums within int64_t.
    // Small templates benefit more from the point matcher's early exit.
    const bool dense=n>=256 && n<=1048576 && size_t(n)==pts.size();
    const bool filter=dense && width-w>=16 && maxSq>=n*32.;
    const auto srcStride=hay.bytesPerLine()/qsizetype(sizeof(QRgb));
    const auto refStride=needle.bytesPerLine()/qsizetype(sizeof(QRgb));
    const auto* src=reinterpret_cast<const QRgb*>(hay.constBits());
    const auto* ref=reinterpret_cast<const QRgb*>(needle.constBits());
    std::vector<PatchSums> columns(filter ? width : 0);
    PatchSums target;
    if (filter) {
        for (int y=0;y<h;++y) {
            if (!control.poll()) return;
            for (int x=0;x<w;++x) target.add(ref[y*refStride+x],1);
            for (int x=0;x<width;++x) columns[x].add(src[y*srcStride+x],1);
        }
    }
    const double contrast=target.contrast(n);
    for (int y=0;y<=hay.height()-h;++y) {
        const auto* row=src+y*srcStride;
        PatchSums window;
        if (filter) {
            if (y>0) {
                for (int x=0;x<width;++x) {
                    columns[x].add(row[x-srcStride],-1);
                    columns[x].add(row[(h-1)*srcStride+x],1);
                }
            }
            for (int x=0;x<w;++x) window.slide(columns[x],{});
        }
        for (int x=0;x<=width-w;++x) {
            if (!(x%64) && !control.poll()) return;
            if (filter) {
                if (x>0) window.slide(columns[x+w-1],columns[x-1]);
                // Allow one squared RGB unit for floating-point roundoff.
                if (window.bound(target,contrast,n)>(maxSq+1.)*n) continue;
            }
            const double score=dense ? rectangularScore(row+x,srcStride,ref,refStride,w,h,maxSq)
                                     : scoreAt(hay,x,y,pts,maxSq);
            if (score>=0 && !visit(x,y,score)) return;
        }
    }
}

QImage downsample2x(const QImage& img) {
    const int nw = std::max(1, img.width() / 2);
    const int nh = std::max(1, img.height() / 2);
    return img.scaled(nw, nh, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
        .convertToFormat(QImage::Format_ARGB32);
}

TemplateMatch matchSingleScale(const QImage& hayArgb,
                               const QImage& needleArgb,
                               const TemplateSearchParams& params,
                               double scale, ScanControl& control) {
    TemplateMatch best;
    const int hw = hayArgb.width();
    const int hh = hayArgb.height();
    const int nw = needleArgb.width();
    const int nh = needleArgb.height();
    if (nw <= 0 || nh <= 0 || nw > hw || nh > hh) {
        return best;
    }

    auto pts = buildMaskPoints(needleArgb, params,scale==1.0 ? 128 : 250);
    if (pts.empty() && scale!=1.0) pts=buildMaskPoints(needleArgb,params);
    if (pts.empty()) {
        return best;
    }

    const int maxOx = hw - nw;
    const int maxOy = hh - nh;
    const double denom = static_cast<double>(pts.size()) * 3.0 * 255.0 * 255.0;
    const double minSim = std::clamp(params.minSimilarity, 0.0, 1.0);
    double currentBestSim = minSim - 1e-9;

    if (params.legacyPixelMatch) {
        const int count = static_cast<int>(pts.size());
        const int tol = minSim >= 0.9999 ? 0 : std::clamp(params.legacyPixelTolerance, 0, 255);
        int maxMismatches = static_cast<int>(std::floor((1.0 - minSim) * count + 1e-9));
        for (int oy = 0; oy <= maxOy; ++oy) {
            for (int ox = 0; ox <= maxOx; ++ox) {
                if (!(ox % 64) && !control.poll()) return {};
                const double s = pixelMatchScoreAt(hayArgb, ox, oy, pts, tol, maxMismatches);
                if (s >= minSim && s > currentBestSim) {
                    currentBestSim = s;
                    best = {true, QPoint(ox, oy), QPoint(ox + nw / 2, oy + nh / 2), QSize(nw, nh), s, scale, 0};
                    if (s >= 1.0) return best;
                    maxMismatches = static_cast<int>(std::lround((1.0 - s) * count)) - 1;
                    if (maxMismatches < 0) return best;
                }
            }
        }
        return best;
    }

    auto maxSqForSim = [denom](double sim) {
        const double err = std::max(0.0, 1.0 - sim);
        return err * err * denom + 1e-6;
    };

    // Fast path: coarse-to-fine pyramid when image & template are large enough
    const bool usePyramid = params.enablePyramid && nw >= 24 && nh >= 24 && hw >= 2 * nw && hh >= 2 * nh;
    if (usePyramid) {
        const QImage haySmall = downsample2x(hayArgb);
        const QImage needleSmall = downsample2x(needleArgb);
        std::vector<PixelPoint> ptsSmall = buildMaskPoints(needleSmall, params, 250);
        if (ptsSmall.empty()) ptsSmall = buildMaskPoints(needleSmall, params);
        if (!ptsSmall.empty()) {
            const int smMaxOx = haySmall.width() - needleSmall.width();
            const int smMaxOy = haySmall.height() - needleSmall.height();
            const double smDenom = static_cast<double>(ptsSmall.size()) * 3.0 * 255.0 * 255.0;
            const double coarseThreshold = std::max(0.55, minSim - 0.18);
            const double coarseMaxSq = std::pow(1.0 - coarseThreshold, 2.0) * smDenom + 1e-6;

            // A flat or repetitive background can pass the coarse threshold
            // everywhere. Switch to one full scan instead of repeatedly
            // rescanning overlapping neighborhoods in that case.
            int refinements = 0;
            constexpr int refinementLimit = 256;
            for (int sy = 0; sy <= smMaxOy && refinements < refinementLimit; ++sy) {
                for (int sx = 0; sx <= smMaxOx; ++sx) {
                    if (!(sx % 64) && !control.poll()) return {};
                    const double coarseSim = scoreAt(haySmall, sx, sy, ptsSmall, coarseMaxSq);
                    if (coarseSim >= coarseThreshold) {
                        if (!control.poll()) return {};
                        if (++refinements >= refinementLimit) break;
                        const int baseOx = sx * 2;
                        const int baseOy = sy * 2;
                        const int yStart = std::max(0, baseOy - 2);
                        const int yEnd = std::min(maxOy, baseOy + 2);
                        const int xStart = std::max(0, baseOx - 2);
                        const int xEnd = std::min(maxOx, baseOx + 2);
                        for (int oy = yStart; oy <= yEnd; ++oy) {
                            for (int ox = xStart; ox <= xEnd; ++ox) {
                                const double s = scoreAt(hayArgb, ox, oy, pts, maxSqForSim(std::max(currentBestSim, minSim)));
                                if (s >= minSim && s > currentBestSim) {
                                    currentBestSim = s;
                                    best.found = true;
                                    best.topLeft = QPoint(ox, oy);
                                    best.matchSize = QSize(nw, nh);
                                    best.center = QPoint(ox + nw / 2, oy + nh / 2);
                                    best.similarity = s;
                                    best.scale = scale;
                                    if (s == 1.0) return best;
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    double maxSq=maxSqForSim(std::max(currentBestSim,minSim));
    scanExact(hayArgb,needleArgb,pts,maxSq,control,[&](int ox,int oy,double s) {
        if (s >= minSim && s > currentBestSim) {
            currentBestSim=s;
            maxSq=maxSqForSim(s);
            best={true,QPoint(ox,oy),QPoint(ox+nw/2,oy+nh/2),QSize(nw,nh),s,scale,0};
        }
        return s!=1.;
    });
    return best;
}

// Only retain the best candidate in a small cell. This bounds storage for
// repeated textures and merges nearly identical poses from adjacent angles.
class Matches {
    QHash<quint64, TemplateMatch> cells;
    int stepX, stepY;
    int limit;
    int perfect = 0;
public:
    Matches(int w, int h, int maxMatches)
        : stepX(std::max(1, w / 3)), stepY(std::max(1, h / 3)), limit(maxMatches) {}

    void add(int x, int y, const QSize& size, double score, double scale, int angle) {
        const QPoint center(x + size.width()/2, y + size.height()/2);
        const quint64 key = (quint64(center.y()/stepY) << 32) | quint64(center.x()/stepX);
        auto& current = cells[key];
        if (current.found && current.similarity >= score) return;
        if (score == 1.0) ++perfect;
        current = {true, QPoint(x,y), center, size, score, scale, angle};
    }

    bool done() const { return limit == 1 && perfect > 0; }

    QVector<TemplateMatch> take(QPoint offset, int rowHeight, ScanControl& control) const {
        auto candidates = cells.values();
        const auto position = [](const TemplateMatch& a, const TemplateMatch& b) {
            if (a.topLeft.y() != b.topLeft.y()) return a.topLeft.y() < b.topLeft.y();
            return a.topLeft.x() < b.topLeft.x();
        };
        std::sort(candidates.begin(), candidates.end(), [&](const auto& a, const auto& b) {
            if (a.similarity != b.similarity) return a.similarity > b.similarity;
            return position(a,b);
        });
        QVector<TemplateMatch> out;
        for (auto m : candidates) {
            if (!control.poll()) return {};
            m.topLeft += offset;
            m.center += offset;
            if (std::any_of(out.cbegin(), out.cend(), [&](const auto& kept) {
                const auto dist = kept.center - m.center;
                const QSize size = kept.matchSize.expandedTo(m.matchSize);
                return std::abs(dist.x()) < std::max(1, size.width()/2) &&
                       std::abs(dist.y()) < std::max(1, size.height()/2);
            })) continue;
            out.append(m);
            if (out.size() == limit) break;
        }
        // Row membership is relative to the first point in a band. A
        // pairwise y-tolerance is non-transitive and invalid for std::sort.
        std::sort(out.begin(),out.end(),position);
        for (auto first=out.begin(); first!=out.end();) {
            auto last=first+1;
            while (last!=out.end() && last->topLeft.y()-first->topLeft.y()<rowHeight) ++last;
            std::stable_sort(first,last,[](const auto& a, const auto& b) {
                return a.topLeft.x()<b.topLeft.x();
            });
            first=last;
        }
        return out;
    }
};

// Pre-rotated pose representation reused across frames during search timeouts
// and live cursor tracking, avoiding 360 smooth QTransform allocations per frame.
struct RotatedPose {
    QSize size;
    std::vector<PixelPoint> pts;
};

RotatedPose buildRotatedPose(const QImage& scaled, int angle) {
    RotatedPose out;
    const QImage pose = scaled.transformed(QTransform().rotate(angle), Qt::SmoothTransformation)
                            .convertToFormat(QImage::Format_ARGB32);
    if (pose.isNull()) return out;
    const int pw = pose.width(), ph = pose.height();
    out.size = pose.size();
    out.pts.reserve(static_cast<size_t>(scaled.width()) * scaled.height());
    // Discard transparent padding introduced by rotation even if the original
    // alpha mask was disabled. Prefer fully opaque interior pixels first.
    for (int alpha : {255, 128}) {
        for (int y = 0; y < ph; ++y) {
            const auto* row = reinterpret_cast<const QRgb*>(pose.constScanLine(y));
            const auto* rowUp = y > 0 ? reinterpret_cast<const QRgb*>(pose.constScanLine(y - 1)) : nullptr;
            const auto* rowDn = y + 1 < ph ? reinterpret_cast<const QRgb*>(pose.constScanLine(y + 1)) : nullptr;
            for (int x = 0; x < pw; ++x) {
                const QRgb c = row[x];
                if (qAlpha(c) >= alpha) {
                    const bool inside = rowUp && rowDn && x > 0 && x + 1 < pw &&
                                        qAlpha(row[x - 1]) >= alpha && qAlpha(row[x + 1]) >= alpha &&
                                        qAlpha(rowUp[x]) >= alpha && qAlpha(rowDn[x]) >= alpha;
                    out.pts.push_back({x, y, qRed(c), qGreen(c), qBlue(c), inside});
                }
            }
        }
        if (!out.pts.empty()) break;
    }
    // Spread early comparisons over the entire template so scoreAt rejects quickly.
    const size_t samples = std::min<size_t>(out.pts.size(), 32);
    for (size_t j = 1; j < samples; ++j) std::swap(out.pts[j], out.pts[j * out.pts.size() / samples]);
    return out;
}

struct PoseBank {
    QImage source;
    std::array<RotatedPose, 360> poses;
    size_t bytes = 0;
};

std::shared_ptr<const PoseBank> getOrBuildPoseBank(const QImage& scaled, ScanControl& control) {
    // Large (or very elongated) templates are processed a pose at a time.
    // Allocating a full 360-entry bank for a 1 MP image would take >8 GB.
    if (qint64(scaled.width())*scaled.height() > 4096 ||
        std::max(scaled.width(),scaled.height()) > 128) return {};
    static QMutex cacheMutex;
    static std::deque<std::shared_ptr<const PoseBank>> cache;
    static size_t bytes = 0;
    {
        QMutexLocker lock(&cacheMutex);
        for (auto it = cache.begin(); it != cache.end(); ++it) {
            if ((*it)->source == scaled) {
                auto found = *it;
                cache.erase(it);
                cache.push_front(found);
                return found;
            }
        }
    }

    auto bank = std::make_shared<PoseBank>();
    bank->source = scaled;
    bank->bytes = sizeof(PoseBank) + size_t(scaled.sizeInBytes());
    for (int angle = 0; angle < 360; ++angle) {
        if (!control.poll()) return {};
        auto& pose = bank->poses[static_cast<size_t>(angle)];
        pose = buildRotatedPose(scaled, angle);
        bank->bytes += pose.pts.capacity()*sizeof(PixelPoint);
    }
    {
        QMutexLocker lock(&cacheMutex);
        cache.push_front(bank);
        bytes += bank->bytes;
        while (cache.size()>6 || bytes > 96*1024*1024) {
            bytes -= cache.back()->bytes;
            cache.pop_back();
        }
    }
    return bank;
}

// Each 4-bit RGB bin holds the coordinates of pixels in that colour range.
// Build the index once per frame. For each pose, use a rare template colour
// as a landmark and verify its candidate placements against the full mask.
// The approximate gate is only used for rotation, not ordinary template search.
class RotationIndex {
    static int bin(int r,int g,int b) {
        return ((r >> 4) << 8) | ((g >> 4) << 4) | (b >> 4);
    }
    static int bin(const PixelPoint& p) { return bin(p.r,p.g,p.b); }
    std::vector<std::vector<QPoint>> index{4096};
    std::array<int,4096> frequency{};
    int tolerance;
    qsizetype width, area;
    // At most a few dominant colours recur across hundreds of poses. Keep
    // packed occurrence maps for them, with one trailing zero word for shifts.
    using Map=std::vector<uint64_t>;
    std::array<std::unique_ptr<Map>,4096> maps;
    int cached=0;
    const Map* mapFor(const PixelPoint& p) {
        int id=bin(p);
        auto& m=maps[id];
        if (m) return m.get();
        if (cached>=64) return nullptr;
        ++cached;
        m=std::make_unique<Map>(size_t((area+63)/64)+1);
        const auto radius=(tolerance+15)/16;
        auto lo=[&](int c){ return std::max(0,(c>>4)-radius); };
        auto hi=[&](int c){ return std::min(15,(c>>4)+radius); };
        for (int r=lo(p.r);r<=hi(p.r);++r)
        for (int g=lo(p.g);g<=hi(p.g);++g)
        for (int b=lo(p.b);b<=hi(p.b);++b) {
            for (const QPoint& q:index[(r<<8)|(g<<4)|b]) {
                const auto bit=q.y()*width+q.x();
                (*m)[bit/64]|=uint64_t(1)<<(bit%64);
            }
        }
        return m.get();
    }

    struct ShiftedMap {
        const Map& words;
        qsizetype offset;
        unsigned shift;
        ShiftedMap(const Map& m,qsizetype delta) : words(m),
            offset((delta-(delta&63))/64),shift(unsigned(delta&63)) {}

        uint64_t bits(qsizetype word) const {
            const qsizetype i=word+offset;
            if (i<-1 || i>=qsizetype(words.size()-1)) return 0;
            uint64_t result=i<0 ? 0 : (words[i]>>shift);
            if (shift) result|=(words[i+1]<<(64-shift));
            return result;
        }
    };
public:
    RotationIndex(const QImage& image, double error, ScanControl& control, int minTolerance = 0)
        : tolerance(std::clamp(std::max(minTolerance, int(std::ceil(std::min(255.0, error * 255 * 2.4)))), 0, 255)),
          width(image.width()),area(width*image.height()) {
        for (int y=0; y<image.height(); ++y) {
            if (!control.poll()) return;
            const auto* row = reinterpret_cast<const QRgb*>(image.constScanLine(y));
            for (int x=0; x<image.width(); ++x) {
                const QRgb c=row[x];
                int id=bin(qRed(c),qGreen(c),qBlue(c));
                index[id].emplace_back(x,y);
                ++frequency[id];
            }
        }
        // Separable box sums approximate the number of nearby hits, so a
        // rare colour bordering a background colour isn't ranked too highly.
        const int radius=(tolerance+15)/16;
        for (int shift : {0,4,8}) {
            auto counts=frequency;
            for (int i=0;i<4096;++i) {
                int component=(i>>shift)&15;
                frequency[i]=0;
                for (int d=std::max(-radius,-component); d<=std::min(radius,15-component);++d)
                    frequency[i]+=counts[i+d*(1<<shift)];
            }
        }
    }

    void search(const QImage& frame, const RotatedPose& pose, double scale, int angle,
                double minSim, bool legacyPixelMatch, int legacyPixelTolerance,
                Matches& matches, ScanControl& control) {
        const auto& pts = pose.pts;
        if (pts.empty() || pose.size.width() > frame.width() || pose.size.height() > frame.height()) return;
        std::array<int,4096> count{};
        bool hasInterior = false;
        for (const auto& pt:pts) {
            ++count[bin(pt)];
            if (pt.interior) hasInterior = true;
        }
        const auto minCoverage=std::max(1,int(pts.size()/64));
        const auto anchor=std::min_element(pts.begin(),pts.end(),[&](const auto& a,const auto& b) {
            if (hasInterior && a.interior != b.interior) return a.interior;
            if ((count[bin(a)]<minCoverage)!=(count[bin(b)]<minCoverage))
                return count[bin(a)]>=minCoverage;
            return frequency[bin(a)]<frequency[bin(b)];
        });
        const auto& p=*anchor;
        const auto distance = [](const auto& first, const auto& second) {
            const auto dr=first.r-second.r, dg=first.g-second.g, db=first.b-second.b;
            return dr*dr+dg*dg+db*db;
        };
        const auto& other=*std::max_element(pts.begin(),pts.end(),[&](const auto& a,const auto& b) {
            if (hasInterior && a.interior != b.interior) return b.interior;
            return distance(a,p)<distance(b,p);
        });
        const bool hasThird = pts.size() >= 3;
        auto contrast=[&](const auto& a){return std::min(distance(a,p),distance(a,other));};
        const auto& third= hasThird
            ? *std::max_element(pts.begin(),pts.end(),[&](const auto& a,const auto& b){
                if (hasInterior && a.interior != b.interior) return b.interior;
                return contrast(a)<contrast(b);
            })
            : other;

        const auto* pixels=reinterpret_cast<const QRgb*>(frame.constBits());
        const auto stride=frame.bytesPerLine()/sizeof(QRgb);
        const int gateTol = std::clamp(std::max(24, tolerance * 2), 24, 255);
        const int gate = 3 * gateTol * gateTol;
        const int maxX=frame.width()-pose.size.width(), maxY=frame.height()-pose.size.height();
        const double maxSq=std::pow((1-minSim)*255,2)*3*pts.size()+1e-6;
        const int legacyTol = minSim >= 0.9999 ? 0 : std::clamp(legacyPixelTolerance, 0, 255);
        const int maxMismatches = static_cast<int>(std::floor((1.0 - minSim) * static_cast<double>(pts.size()) + 1e-9));
        auto lo=[&](int c){ return std::max(0,c-tolerance)>>4; };
        auto hi=[&](int c){ return std::min(255,c+tolerance)>>4; };
        int examined=0;

        const auto matchesLandmark=[&](int x, int y, const PixelPoint& lm) {
            const auto c = pixels[(y + lm.dy) * stride + x + lm.dx];
            const int dr = qRed(c) - lm.r, dg = qGreen(c) - lm.g, db = qBlue(c) - lm.b;
            return dr * dr + dg * dg + db * db <= gate;
        };
        const auto scoreCandidate=[&](int x, int y) {
            if (x < 0 || y < 0 || x > maxX || y > maxY) return;
            const double s = legacyPixelMatch
                ? pixelMatchScoreAt(frame, x, y, pts, legacyTol, maxMismatches)
                : scoreAt(frame, x, y, pts, maxSq);
            if (s >= minSim) matches.add(x, y, pose.size, s, scale, angle);
        };

        // Dense hits on textured frames: 2-of-3 landmark voting over packed
        // occurrence maps tolerates single-landmark anti-aliasing while staying fast.
        if (frequency[bin(p)]>area/100 && hasThird) {
            const auto* m0=mapFor(p);
            const auto* m1=mapFor(other);
            const auto* m2=mapFor(third);
            if (m0 && m1 && m2) {
                const ShiftedMap second(*m1,(other.dy-p.dy)*width+other.dx-p.dx);
                const ShiftedMap last(*m2,(third.dy-p.dy)*width+third.dx-p.dx);
                for (qsizetype i=0;i<qsizetype(m0->size()-1);++i) {
                    if (!(i%1024) && !control.poll()) return;
                    const uint64_t b0=(*m0)[i];
                    const uint64_t b1=second.bits(i);
                    if (!(b0 | b1)) continue;
                    const uint64_t b2=last.bits(i);
                    uint64_t candidates=(b0 & b1) | (b0 & b2) | (b1 & b2);
                    while (candidates) {
                        if (!(++examined%256) && !control.poll()) return;
                        const auto linear=i*64+std::countr_zero(candidates);
                        const int qx=int(linear%width), qy=int(linear/width);
                        scoreCandidate(qx-p.dx,qy-p.dy);
                        if (matches.done()) return;
                        candidates &= candidates-1;
                    }
                }
                return;
            }
        }
        // Sparse path pass 1: enumerate primary landmark p, requiring either other or third to agree.
        for (int r=lo(p.r);r<=hi(p.r);++r)
        for (int g=lo(p.g);g<=hi(p.g);++g)
        for (int b=lo(p.b);b<=hi(p.b);++b) {
            for (const QPoint& q : index[(r<<8)|(g<<4)|b]) {
                if (!(++examined%256) && !control.poll()) return;
                const int x = q.x() - p.dx, y = q.y() - p.dy;
                if (x < 0 || y < 0 || x > maxX || y > maxY) continue;
                if (pts.size() >= 2 && !matchesLandmark(x, y, other) &&
                    (!hasThird || !matchesLandmark(x, y, third))) {
                    continue;
                }
                scoreCandidate(x, y);
                if (matches.done()) return;
            }
        }
        // Sparse path pass 2: rescue candidates where p was corrupted by anti-aliasing
        // by voting on (other, third) when other is also reasonably sparse.
        if (hasThird && frequency[bin(other)] <= area / 20) {
            const int pLoR = lo(p.r), pHiR = hi(p.r);
            const int pLoG = lo(p.g), pHiG = hi(p.g);
            const int pLoB = lo(p.b), pHiB = hi(p.b);
            for (int r=lo(other.r);r<=hi(other.r);++r)
            for (int g=lo(other.g);g<=hi(other.g);++g)
            for (int b=lo(other.b);b<=hi(other.b);++b) {
                for (const QPoint& q : index[(r<<8)|(g<<4)|b]) {
                    if (!(++examined%256) && !control.poll()) return;
                    const int x = q.x() - other.dx, y = q.y() - other.dy;
                    if (x < 0 || y < 0 || x > maxX || y > maxY) continue;
                    const auto pc = pixels[(y + p.dy) * stride + x + p.dx];
                    const int pr = qRed(pc) >> 4, pg = qGreen(pc) >> 4, pb = qBlue(pc) >> 4;
                    if (pr >= pLoR && pr <= pHiR && pg >= pLoG && pg <= pHiG && pb >= pLoB && pb <= pHiB) {
                        continue; // Already tested in pass 1
                    }
                    if (!matchesLandmark(x, y, third)) continue;
                    scoreCandidate(x, y);
                    if (matches.done()) return;
                }
            }
        }
    }
};

QImage preKeyColorMask(const QImage& src, const TemplateSearchParams& params, bool* keyedAnyOut = nullptr) {
    if (keyedAnyOut) *keyedAnyOut = false;
    if (!params.useTransparentColor || src.isNull()) return src;
    QImage out = src.convertToFormat(QImage::Format_ARGB32);
    const int w = out.width(), h = out.height();
    bool keyedAny = false;
    for (int y = 0; y < h; ++y) {
        auto* row = reinterpret_cast<QRgb*>(out.scanLine(y));
        for (int x = 0; x < w; ++x) {
            const QRgb c = row[x];
            if (isColorTransparent(qRed(c), qGreen(c), qBlue(c), params.transparentColor, params.colorTolerance)) {
                row[x] = 0;
                keyedAny = true;
            } else if (!params.useAlphaMask) {
                // Keep non-keyed pixels opaque so enabling alpha mask lookup for keyed pixels
                // preserves the caller's useAlphaMask=false setting on low-alpha pixels.
                row[x] = qRgb(qRed(c), qGreen(c), qBlue(c));
            }
        }
    }
    if (keyedAnyOut) *keyedAnyOut = keyedAny;
    return out;
}

QPoint safeParkPoint(const QRect& fullGeom, const QRect& captureRect) {
    // Park away from (0,0) to avoid triggering OS hot corners (Mission Control / GNOME Activities).
    const QPoint br(std::max(fullGeom.left(), fullGeom.right() - 2),
                    std::max(fullGeom.top(), fullGeom.bottom() - 2));
    if (!captureRect.contains(br)) return br;
    const QPoint tr(std::max(fullGeom.left(), fullGeom.right() - 2),
                    std::min(fullGeom.bottom(), fullGeom.top() + 2));
    if (!captureRect.contains(tr)) return tr;
    const QPoint bl(std::min(fullGeom.right(), fullGeom.left() + 2),
                    std::max(fullGeom.top(), fullGeom.bottom() - 2));
    if (!captureRect.contains(bl)) return bl;
    return br;
}

} // namespace

TemplateMatch VisionEngine::findTemplate(const QImage& haystack,
                                         const QImage& needle,
                                         const TemplateSearchParams& params,
                                         const std::function<bool()>& keepGoing) {
    TemplateMatch best;
    if (haystack.isNull() || needle.isNull()) {
        return best;
    }
    if (params.rotation360) return findAllTemplates(haystack,needle,params,1,keepGoing).value(0);

    if (keepGoing && !keepGoing()) return best;
    ScanControl control(keepGoing);
    QImage hayArgb = haystack.convertToFormat(QImage::Format_ARGB32);
    QPoint roiOffset(0, 0);
    if (!params.roi.isEmpty()) {
        const QRect clamped = params.roi.intersected(hayArgb.rect());
        if (clamped.isEmpty()) return best;
        hayArgb = hayArgb.copy(clamped);
        roiOffset = clamped.topLeft();
    }

    // Pre-key color-key background to alpha=0 before scaling or pyramid downsampling
    // so bilinear interpolation cannot bleed opaque key colors into foreground edges.
    bool keyedAny = false;
    QImage baseNeedle = needle.convertToFormat(QImage::Format_ARGB32);
    TemplateSearchParams effParams = params;
    if (params.useTransparentColor) {
        baseNeedle = preKeyColorMask(baseNeedle, params, &keyedAny);
        effParams.useTransparentColor = false;
        if (keyedAny) effParams.useAlphaMask = true;
    }
    QVector<double> scales = params.scaleFactors;
    if (params.multiScaleHiDpi) {
        scales = {1.0, 1.25, 1.5, 2.0, 0.75};
    } else if (scales.isEmpty()) {
        scales = {1.0};
    }

    for (double sc : scales) {
        if (!std::isfinite(sc) || sc <= 0.05 ||
            baseNeedle.width() * sc >= hayArgb.width() + 0.5 ||
            baseNeedle.height() * sc >= hayArgb.height() + 0.5) continue;
        QImage scaledNeedle = baseNeedle;
        if (std::abs(sc - 1.0) > 1e-3) {
            const int tw = std::max(1, static_cast<int>(std::lround(baseNeedle.width() * sc)));
            const int th = std::max(1, static_cast<int>(std::lround(baseNeedle.height() * sc)));
            scaledNeedle = baseNeedle.scaled(tw, th, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                               .convertToFormat(QImage::Format_ARGB32);
        }
        const TemplateMatch m = matchSingleScale(hayArgb, scaledNeedle, effParams, sc, control);
        if (control.cancelled) return {};
        if (m.found && (!best.found || m.similarity > best.similarity)) {
            best = m;
            if (best.similarity == 1.0) break;
        }
    }

    if (best.found) {
        best.topLeft += roiOffset;
        best.center += roiOffset;
    }
    return best;
}

TemplateMatch VisionEngine::findOnScreen(PlatformBackend& platform,
                                         const QImage& needle,
                                         const TemplateSearchParams& params,
                                         bool moveCursorTopLeft,
                                         bool restoreCursorAfter,
                                         const std::function<bool()>& keepGoing) {
    TemplateMatch result;
    if (!platform.screen || !platform.input || needle.isNull()) {
        return result;
    }

    const QRect fullGeom = platform.screen->virtualScreenGeometry();
    const QRect captureRect = params.roi.isEmpty() ? fullGeom : params.roi.intersected(fullGeom);
    if (captureRect.isEmpty()) return result;
    const QPoint originalCursor = platform.input->cursorPos();
    const QPoint parkPoint = safeParkPoint(fullGeom, captureRect);
    if (moveCursorTopLeft && !platform.isDryRun) {
        platform.input->moveMouse(parkPoint.x(), parkPoint.y());
        QThread::msleep(25);
    }

    const CapturedFrame frame = platform.screen->captureFrame(captureRect);

    if (moveCursorTopLeft && (restoreCursorAfter || frame.image.isNull()) && !platform.isDryRun) {
        platform.input->moveMouse(originalCursor.x(), originalCursor.y());
    }

    if (frame.image.isNull() || frame.screenBounds.isEmpty()) {
        return result;
    }

    TemplateSearchParams localParams = params;
    localParams.roi = QRect(); // already cropped during capture
    const double sx = std::max(1e-6, frame.scaleX);
    const double sy = std::max(1e-6, frame.scaleY);
    result = findTemplate(frame.image, needle, localParams, keepGoing);
    if (!result.found && moveCursorTopLeft && !restoreCursorAfter && !platform.isDryRun &&
        platform.input->cursorPos() == parkPoint)
        platform.input->moveMouse(originalCursor.x(), originalCursor.y());
    if (result.found) {
        // Convert back from physical capture pixels to logical screen coords
        const int lx = frame.screenBounds.x() + static_cast<int>(std::lround(result.topLeft.x() / sx));
        const int ly = frame.screenBounds.y() + static_cast<int>(std::lround(result.topLeft.y() / sy));
        const int lw = std::max(1, static_cast<int>(std::lround(result.matchSize.width() / sx)));
        const int lh = std::max(1, static_cast<int>(std::lround(result.matchSize.height() / sy)));
        result.topLeft = QPoint(lx, ly);
        result.matchSize = QSize(lw, lh);
        result.center = QPoint(lx + lw / 2, ly + lh / 2);
    }
    return result;
}

QVector<TemplateMatch> VisionEngine::findAllTemplates(const QImage& haystack,
                                                      const QImage& needle,
                                                      const TemplateSearchParams& params,
                                                      int maxMatches,
                                                      const std::function<bool()>& keepGoing) {
    QVector<TemplateMatch> results;
    if (haystack.isNull() || needle.isNull() || maxMatches <= 0) return results;
    if (keepGoing && !keepGoing()) return results;

    ScanControl control(keepGoing);
    QImage hayArgb = haystack.convertToFormat(QImage::Format_ARGB32);
    QPoint roiOffset(0, 0);
    if (!params.roi.isEmpty()) {
        const QRect clamped = params.roi.intersected(hayArgb.rect());
        if (clamped.isEmpty()) return results;
        hayArgb = hayArgb.copy(clamped);
        roiOffset = clamped.topLeft();
    }

    QImage base = needle.convertToFormat(QImage::Format_ARGB32);
    if (base.isNull() || hayArgb.isNull()) return {};
    const int hw=hayArgb.width(), hh=hayArgb.height();
    const double minSim=std::clamp(params.minSimilarity,0.0,1.0);
    const auto scales=params.multiScaleHiDpi ? QVector<double>{1.0,1.25,1.5,2.0,0.75} :
        (params.scaleFactors.empty() ? QVector<double>{1.0} : params.scaleFactors);
    int tileWidth=base.width(), tileHeight=base.height();
    if (params.rotation360) tileWidth=tileHeight=std::min(tileWidth,tileHeight);
    for (double sc:scales) {
        if (sc>0.05 && sc<1.0) {
            tileWidth=std::min(tileWidth,int(base.width()*sc));
            tileHeight=std::min(tileHeight,int(base.height()*sc));
        }
    }
    Matches matches(tileWidth,tileHeight,maxMatches);
    std::optional<RotationIndex> rotation;
    if (params.rotation360) {
        // Key out the original before scaling or rotating. Otherwise an
        // interpolated edge could contain visible colour-key pixels.
        bool visible=false;
        const int bw = base.width(), bh = base.height();
        for (int y=0;y<bh;++y) {
            if (!control.poll()) return {};
            auto* row=reinterpret_cast<QRgb*>(base.scanLine(y));
            for (int x=0;x<bw;++x) {
                QRgb c=row[x];
                if ((params.circularMask && !isInsideEllipse(x,y,bw,bh)) ||
                    (params.useAlphaMask && qAlpha(c)<128) ||
                    (params.useTransparentColor && isColorTransparent(qRed(c),qGreen(c),qBlue(c),
                        params.transparentColor,params.colorTolerance))) row[x]=0;
                else {
                    row[x]=qRgb(qRed(c),qGreen(c),qBlue(c));
                    visible=true;
                }
            }
        }
        if (!visible) return {};
        const int minRotTol = params.legacyPixelMatch
            ? (minSim >= 0.9999 ? 0 : std::clamp(params.legacyPixelTolerance, 0, 255))
            : 0;
        rotation.emplace(hayArgb, 1 - minSim, control, minRotTol);
        if (control.cancelled) return {};
    }

    TemplateSearchParams effParams = params;
    if (!params.rotation360 && params.useTransparentColor) {
        bool keyedAny = false;
        base = preKeyColorMask(base, params, &keyedAny);
        effParams.useTransparentColor = false;
        if (keyedAny) effParams.useAlphaMask = true;
    }

    for (double sc:scales) {
        if (!std::isfinite(sc) || sc<=0.05) continue;
        const double maxSide=std::hypot(double(hw),double(hh));
        if (base.width()*sc>=maxSide+0.5 || base.height()*sc>=maxSide+0.5) continue;
        const int nw=std::max(1,qRound(base.width()*sc)), nh=std::max(1,qRound(base.height()*sc));
        if (qint64(nw)*nh>qint64(hw)*hh) continue;
        if (!rotation && (nw>hw || nh>hh)) continue;
        QImage scaled=base.scaled(nw,nh,Qt::IgnoreAspectRatio,Qt::SmoothTransformation)
                          .convertToFormat(QImage::Format_ARGB32);
        if (scaled.isNull()) continue;
        if (rotation) {
            const auto bank = getOrBuildPoseBank(scaled, control);
            if (control.cancelled) return {};
            for (int angle=0;angle<360;++angle) {
                if (!control.poll()) return {};
                if (bank) {
                    rotation->search(hayArgb, bank->poses[static_cast<size_t>(angle)], sc, angle, minSim,
                                     params.legacyPixelMatch, params.legacyPixelTolerance, matches, control);
                } else {
                    // Avoid constructing an enormous diagonal image if it cannot fit.
                    const QRectF box = QTransform().rotate(angle).mapRect(QRectF(scaled.rect()));
                    if (box.width()>hw+0.001 || box.height()>hh+0.001) continue;
                    const auto pose = buildRotatedPose(scaled,angle);
                    rotation->search(hayArgb, pose, sc, angle, minSim,
                                     params.legacyPixelMatch, params.legacyPixelTolerance, matches, control);
                }
                if (control.cancelled) return {};
                if (matches.done()) break;
            }
        } else {
            auto pts=buildMaskPoints(scaled,effParams,sc==1.0 ? 128 : 250);
            if (pts.empty() && sc!=1.0) pts=buildMaskPoints(scaled,effParams);
            if (pts.empty()) continue;
            if (params.legacyPixelMatch) {
                const int count = static_cast<int>(pts.size());
                const int tol = minSim >= 0.9999 ? 0 : std::clamp(params.legacyPixelTolerance, 0, 255);
                const int maxMismatches = static_cast<int>(std::floor((1.0 - minSim) * count + 1e-9));
                const int maxOy = hh - nh, maxOx = hw - nw;
                for (int oy = 0; oy <= maxOy; ++oy) {
                    for (int ox = 0; ox <= maxOx; ++ox) {
                        if (!(ox % 64) && !control.poll()) return {};
                        const double score = pixelMatchScoreAt(hayArgb, ox, oy, pts, tol, maxMismatches);
                        if (score >= minSim) matches.add(ox, oy, scaled.size(), score, sc, 0);
                    }
                }
            } else {
                const double maxSq=std::pow((1-minSim)*255,2)*3*pts.size()+1e-6;
                scanExact(hayArgb,scaled,pts,maxSq,control,[&](int x,int y,double score) {
                    if (score>=minSim) matches.add(x,y,scaled.size(),score,sc,0);
                    return true;
                });
            }
            if (control.cancelled) return {};
        }
        if (matches.done()) break;
    }
    return matches.take(roiOffset,std::max(1,base.height()/2),control);
}

QVector<TemplateMatch> VisionEngine::findAllOnScreen(PlatformBackend& platform,
                                                     const QImage& needle,
                                                     const TemplateSearchParams& params,
                                                     bool moveCursorTopLeft,
                                                     bool restoreCursorAfter,
                                                     int maxMatches,
                                                     const std::function<bool()>& keepGoing) {
    QVector<TemplateMatch> matches;
    if (!platform.screen || !platform.input || needle.isNull() || maxMatches <= 0) return matches;

    const QRect fullGeom = platform.screen->virtualScreenGeometry();
    const QRect captureRect = params.roi.isEmpty() ? fullGeom : params.roi.intersected(fullGeom);
    if (captureRect.isEmpty()) return matches;
    const QPoint originalCursor = platform.input->cursorPos();
    const QPoint parkPoint = safeParkPoint(fullGeom, captureRect);
    if (moveCursorTopLeft && !platform.isDryRun) {
        platform.input->moveMouse(parkPoint.x(), parkPoint.y());
        QThread::msleep(25);
    }
    const CapturedFrame frame = platform.screen->captureFrame(captureRect);
    if (moveCursorTopLeft && (restoreCursorAfter || frame.image.isNull()) && !platform.isDryRun) {
        platform.input->moveMouse(originalCursor.x(), originalCursor.y());
    }
    if (frame.image.isNull() || frame.screenBounds.isEmpty()) return matches;

    TemplateSearchParams localParams = params;
    localParams.roi = QRect();
    const double sx = std::max(1e-6, frame.scaleX);
    const double sy = std::max(1e-6, frame.scaleY);
    matches = findAllTemplates(frame.image, needle, localParams, maxMatches, keepGoing);
    if (matches.isEmpty() && moveCursorTopLeft && !restoreCursorAfter && !platform.isDryRun &&
        platform.input->cursorPos() == parkPoint) {
        platform.input->moveMouse(originalCursor.x(), originalCursor.y());
    }
    for (auto& m : matches) {
        const int lx = frame.screenBounds.x() + static_cast<int>(std::lround(m.topLeft.x() / sx));
        const int ly = frame.screenBounds.y() + static_cast<int>(std::lround(m.topLeft.y() / sy));
        const int lw = std::max(1, static_cast<int>(std::lround(m.matchSize.width() / sx)));
        const int lh = std::max(1, static_cast<int>(std::lround(m.matchSize.height() / sy)));
        m.topLeft = QPoint(lx, ly);
        m.matchSize = QSize(lw, lh);
        m.center = QPoint(lx + lw / 2, ly + lh / 2);
    }
    return matches;
}

bool VisionEngine::matchColor(const QColor& a, const QColor& b, int tolerance) {
    if (!a.isValid() || !b.isValid()) return false;
    const int tol = std::clamp(tolerance, 0, 255);
    return isColorTransparent(a.red(), a.green(), a.blue(), b, tol);
}

std::optional<QPoint> VisionEngine::findPixelColor(const QImage& haystack,
                                                   const QColor& target,
                                                   int tolerance,
                                                   const QRect& roi) {
    if (haystack.isNull() || !target.isValid()) return std::nullopt;
    const QImage img = haystack.convertToFormat(QImage::Format_ARGB32);
    const QRect area = roi.isEmpty() ? img.rect() : roi.intersected(img.rect());
    if (area.isEmpty()) return std::nullopt;
    const int tol = std::clamp(tolerance, 0, 255);

    for (int y = area.top(); y <= area.bottom(); ++y) {
        const QRgb* row = reinterpret_cast<const QRgb*>(img.constScanLine(y));
        for (int x = area.left(); x <= area.right(); ++x) {
            const QRgb px = row[x];
            if (isColorTransparent(qRed(px), qGreen(px), qBlue(px), target, tol)) {
                return QPoint(x, y);
            }
        }
    }
    return std::nullopt;
}

QImage VisionEngine::applyColorKeyMask(const QImage& src, const QColor& key, int tolerance) {
    if (src.isNull()) return {};
    QImage out = src.convertToFormat(QImage::Format_ARGB32);
    for (int y = 0; y < out.height(); ++y) {
        QRgb* row = reinterpret_cast<QRgb*>(out.scanLine(y));
        for (int x = 0; x < out.width(); ++x) {
            const QRgb p = row[x];
            if (isColorTransparent(qRed(p), qGreen(p), qBlue(p), key, tolerance)) {
                row[x] = qRgba(qRed(p), qGreen(p), qBlue(p), 0);
            }
        }
    }
    return out;
}

QImage VisionEngine::applyCircularMask(const QImage& src) {
    if (src.isNull()) return {};
    QImage out = src.convertToFormat(QImage::Format_ARGB32);
    const int w = out.width(), h = out.height();
    for (int y = 0; y < h; ++y) {
        QRgb* row = reinterpret_cast<QRgb*>(out.scanLine(y));
        for (int x = 0; x < w; ++x) {
            if (!isInsideEllipse(x, y, w, h)) {
                const QRgb p = row[x];
                row[x] = qRgba(qRed(p), qGreen(p), qBlue(p), 0);
            }
        }
    }
    return out;
}

QByteArray VisionEngine::encodePng(const QImage& image) {
    if (image.isNull()) return {};
    QByteArray data;
    QBuffer buf(&data);
    buf.open(QIODevice::WriteOnly);
    image.save(&buf, "PNG");
    return data;
}

QImage VisionEngine::decodePng(const QByteArray& bytes) {
    if (bytes.isEmpty()) return {};
    QImage img;
    img.loadFromData(bytes, "PNG");
    return img;
}

QPoint safeParkPoint(const QRect& fullGeom, const QRect& captureRect) {
    // Park away from (0,0) to avoid triggering OS hot corners (Mission Control / GNOME Activities).
    const QPoint br(std::max(fullGeom.left(), fullGeom.right() - 2),
                    std::max(fullGeom.top(), fullGeom.bottom() - 2));
    if (!captureRect.contains(br)) return br;
    const QPoint tr(std::max(fullGeom.left(), fullGeom.right() - 2),
                    std::min(fullGeom.bottom(), fullGeom.top() + 2));
    if (!captureRect.contains(tr)) return tr;
    const QPoint bl(std::min(fullGeom.right(), fullGeom.left() + 2),
                    std::max(fullGeom.top(), fullGeom.bottom() - 2));
    if (!captureRect.contains(bl)) return bl;
    return br;
}

} // namespace openamk
