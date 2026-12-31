#include "core/TargetFinder.hpp"

#include <QLineF>
#include <algorithm>
#include <cmath>

namespace openamk {

TargetQuery TargetQuery::fromParams(const QVariantMap& p) {
    TargetQuery q;
    for (const auto& item:p.value("variants").toList().mid(0,9)) {
        const auto v=item.toMap();
        const auto png=QByteArray::fromBase64(v.value("png").toString().toLatin1());
        q.variants.append({VisionEngine::decodePng(png),std::clamp(v.value("similarity",95).toInt(),1,100)/100.});
    }
    auto& t = q.primary;
    t.minSimilarity = std::clamp(p.value("similarity",90).toDouble(),1.,100.) / 100.;
    t.useAlphaMask = p.value("useAlphaMask",true).toBool();
    t.useTransparentColor = p.value("useTransparentColor",false).toBool();
    t.transparentColor = QColor(p.value("transparentColor","#ff00ff").toString());
    t.colorTolerance = p.value("colorTolerance",10).toInt();
    t.multiScaleHiDpi = p.value("multiScaleHiDpi").toBool();
    t.rotation360 = p.value("rotation360").toBool();
    t.circularMask = p.value("circularMask").toBool();
    t.legacyPixelMatch = p.value("legacyPixelMatch", false).toBool();
    if (p.contains("legacyPixelTolerance"))
        t.legacyPixelTolerance = std::clamp(p.value("legacyPixelTolerance", 16).toInt(), 0, 255);
    if (p.value("roiW").toInt() > 0 && p.value("roiH").toInt() > 0)
        t.roi = QRect(p.value("roiX").toInt(),p.value("roiY").toInt(),
                      p.value("roiW").toInt(),p.value("roiH").toInt());
    const auto mode = p.value("neighborMode").toString();
    if (mode == "required") q.neighbor = Neighbor::Required;
    if (mode == "excluded") q.neighbor = Neighbor::Excluded;
    q.neighborSimilarity = std::clamp(p.value("neighborSimilarity",90).toDouble(),1.,100.) / 100.;
    q.neighborCircularMask = p.value("neighborCircularMask").toBool();
    q.radius = std::clamp(p.value("neighborRadius",40).toInt(),1,4096);
    q.index = std::clamp(p.value("matchIndex",1).toInt(),1,64);
    q.countAll = !p.value("varCount").toString().trimmed().isEmpty();
    q.onlyMoving = p.value("onlyMoving").toBool();
    q.maxJump = std::clamp(p.value("maxJump",32).toInt(),1,1024);
    q.minMotion = std::clamp(p.value("minMotion",2).toInt(),1,q.maxJump);
    return q;
}

bool TargetQuery::acceptsMarker(const QImage& marker) const {
    if (neighbor == Neighbor::None) return true;
    if (marker.isNull()) return false;
    if (!marker.hasAlphaChannel() ||
        marker.pixelColor(marker.width()/2,marker.height()/2).alpha() >= 128) return true;
    const auto masked = neighborCircularMask ? VisionEngine::applyCircularMask(marker) : marker;
    for (int y=0; y<masked.height(); ++y)
        for (int x=0; x<masked.width(); ++x)
            if (masked.pixelColor(x,y).alpha() >= 128) return true;
    return false;
}

QRect TargetQuery::trackingArea(QPoint last, QSize image, QSize marker, QRect bounds) const {
    // Include all possible rotations, and the complete local neighborhood even
    // when the marker is outside the smaller tracking window of the main image.
    const double scale = primary.multiScaleHiDpi ? 2. : 1.;
    for(const auto& item:variants) image=image.expandedTo(item.first.size());
    const int extent = qCeil(scale * std::hypot(image.width(),image.height()) * .5);
    int pad = maxJump + extent + 2;
    if (neighbor != Neighbor::None)
        pad = std::max(pad, maxJump + radius + qCeil(scale * std::max(marker.width(),marker.height()) * .5) + 2);
    return QRect(last.x()-pad,last.y()-pad,pad*2+1,pad*2+1).intersected(bounds);
}

TargetResult locateTarget(const QImage& frame, const QRect& capture,
                          const QImage& image, const QImage& marker,
                          const TargetQuery& query, const std::optional<QPoint>& last,
                          const QImage& previousFrame, const std::function<bool()>& keepGoing) {
    using N = TargetQuery::Neighbor;
    TargetResult result;
    if (frame.isNull() || capture.isEmpty() || image.isNull() ||
        !query.acceptsMarker(marker)) return {};
    const auto cancelled = [&]{ return keepGoing && !keepGoing(); };
    const auto sx = std::max(1e-6, double(frame.width()) / capture.width());
    const auto sy = std::max(1e-6, double(frame.height()) / capture.height());
    auto screenPoint = [&](QPoint p) {
        return capture.topLeft() + QPoint(qRound(p.x()/sx),qRound(p.y()/sy));
    };
    auto normalized = [&](TemplateMatch m) {
        m.topLeft = screenPoint(m.topLeft);
        m.matchSize = QSize(qMax(1,qRound(m.matchSize.width()/sx)),qMax(1,qRound(m.matchSize.height()/sy)));
        m.center = screenPoint(m.center);
        return m;
    };

    struct TemplateSpec {
        QImage img;
        double minSim;
    };
    QVector<TemplateSpec> specs;
    specs.reserve(1 + query.variants.size());
    specs.append({image, query.primary.minSimilarity});
    int minTemplateHeight = image.height();
    for (const auto& item : query.variants) {
        if (!item.first.isNull()) {
            specs.append({item.first, item.second});
            minTemplateHeight = std::min(minTemplateHeight, item.first.height());
        }
    }

    auto p = query.primary;
    p.roi = {}; // capture is already intersected with the user-defined ROI
    const bool requireMotion = !last && query.onlyMoving;
    if (specs.size() == 1 && p.legacyPixelMatch && !last && query.index == 1 && !query.countAll &&
        query.neighbor == N::None && !requireMotion) {
        const auto best = VisionEngine::findTemplate(frame, image, p, keepGoing);
        if (cancelled()) return {};
        if (best.found) {
            result.primaryCount = 1;
            result.count = 1;
            result.match = normalized(best);
        }
        return result;
    }

    const int rowHeight = std::max(1, minTemplateHeight / 2);
    auto collectCandidates = [&](const QImage& targetFrame) -> QVector<TemplateMatch> {
        if (specs.size() == 1) {
            return VisionEngine::findAllTemplates(targetFrame, specs.first().img, p, 256, keepGoing);
        }
        QVector<TemplateMatch> raw;
        for (const auto& spec : specs) {
            if (cancelled()) return {};
            TemplateSearchParams sp = p;
            sp.minSimilarity = spec.minSim;
            auto hits = VisionEngine::findAllTemplates(targetFrame, spec.img, sp, 256, keepGoing);
            if (cancelled()) return {};
            for (auto& h : hits) raw.append(std::move(h));
        }
        if (raw.isEmpty()) return {};
        const auto position = [](const TemplateMatch& a, const TemplateMatch& b) {
            if (a.topLeft.y() != b.topLeft.y()) return a.topLeft.y() < b.topLeft.y();
            return a.topLeft.x() < b.topLeft.x();
        };
        std::sort(raw.begin(), raw.end(), [&](const TemplateMatch& a, const TemplateMatch& b) {
            if (a.similarity != b.similarity) return a.similarity > b.similarity;
            return position(a, b);
        });
        QVector<TemplateMatch> deduped;
        deduped.reserve(std::min<qsizetype>(raw.size(), 256));
        for (const auto& m : raw) {
            const bool overlaps = std::any_of(deduped.cbegin(), deduped.cend(), [&](const TemplateMatch& kept) {
                const QPoint dist = kept.center - m.center;
                const QSize size = kept.matchSize.expandedTo(m.matchSize);
                return std::abs(dist.x()) < std::max(1, size.width() / 2) &&
                       std::abs(dist.y()) < std::max(1, size.height() / 2);
            });
            if (overlaps) continue;
            deduped.append(m);
            if (deduped.size() >= 256) break;
        }
        std::sort(deduped.begin(), deduped.end(), position);
        for (auto first = deduped.begin(); first != deduped.end();) {
            auto lastIt = first + 1;
            while (lastIt != deduped.end() && lastIt->topLeft.y() - first->topLeft.y() < rowHeight) ++lastIt;
            std::stable_sort(first, lastIt, [](const TemplateMatch& a, const TemplateMatch& b) {
                return a.topLeft.x() < b.topLeft.x();
            });
            first = lastIt;
        }
        return deduped;
    };

    // Keep the same spatial ordering for every index, even when the caller
    // does not request the total count.
    QVector<TemplateMatch> before;
    if (requireMotion) {
        if (previousFrame.size() != frame.size()) return {};
        before = collectCandidates(previousFrame);
        if (before.isEmpty() || cancelled()) return {};
    }
    auto candidates = collectCandidates(frame);
    if (cancelled()) return {};
    result.primaryCount = int(candidates.size());
    if (last) {
        // Filtering first can transfer the lock (and the pending click) to
        // another object when the original gains or loses its marker.
        int closest = -1;
        double best = query.maxJump + 1.;
        for (int i=0; i<candidates.size(); ++i) {
            const auto distance = QLineF(*last,screenPoint(candidates.at(i).center)).length();
            if (distance > query.maxJump || distance > best) continue;
            closest = distance == best ? -1 : i;
            best = distance;
        }
        if (closest < 0 || cancelled()) return result;
        const auto locked = candidates.at(closest);
        candidates = {locked};
    }
    for (const auto& candidate : candidates) {
        if (cancelled()) return {};
        const auto m = normalized(candidate);
        if (requireMotion) {
            double nearest = query.maxJump + 1.;
            for (const auto& old : before)
                nearest = std::min(nearest,QLineF(screenPoint(old.center),m.center).length());
            if (nearest < query.minMotion || nearest > query.maxJump) continue;
        }

        std::optional<QPoint> mark;
        if (query.neighbor != N::None) {
            TemplateSearchParams check;
            check.minSimilarity = query.neighborSimilarity;
            check.multiScaleHiDpi = p.multiScaleHiDpi;
            check.circularMask = query.neighborCircularMask;
            const int w = qCeil(query.radius*sx) + marker.width();
            const int h = qCeil(query.radius*sy) + marker.height();
            check.roi = QRect(candidate.center.x()-w,candidate.center.y()-h,w*2+1,h*2+1).intersected(frame.rect());
            const auto markers = VisionEngine::findAllTemplates(frame,marker,check,256,keepGoing);
            if (cancelled()) return {};
            double nearest = query.radius + 1.;
            for (const auto& item : markers) {
                const auto point = screenPoint(item.center);
                const auto d = QLineF(m.center,point).length();
                if (d <= query.radius && d < nearest) {
                    mark = point;
                    nearest = d;
                }
            }
            // Never infer absence when the secondary scan hit its result cap.
            if (query.neighbor == N::Excluded && (mark || markers.size() >= 256)) continue;
            if (query.neighbor == N::Required && !mark) continue;
        }
        ++result.count;
        if (last || result.count == query.index) {
            result.match = m;
            result.marker = mark;
            if (!last && !query.countAll) break;
        }
        if (!last && result.count >= 64) break;
    }
    if (last) result.count = result.match.found ? 1 : 0;
    return result;
}
} // namespace openamk
