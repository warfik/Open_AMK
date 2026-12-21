#pragma once

#include "core/Vision.hpp"

namespace openamk {

// Distances are measured between centres, in screen coordinates. Both templates
// are matched against one immutable frame, including during tracking.
struct TargetQuery {
    enum class Neighbor { None, Required, Excluded };
    TemplateSearchParams primary;
    QList<QPair<QImage,double>> variants;
    Neighbor neighbor = Neighbor::None;
    double neighborSimilarity = 0.90;
    bool neighborCircularMask = false;
    int radius = 40;
    int index = 1;
    bool countAll = false;
    bool onlyMoving = false;
    int maxJump = 32;
    int minMotion = 2;

    static TargetQuery fromParams(const QVariantMap& p);
    bool acceptsMarker(const QImage& marker) const;
    QRect trackingArea(QPoint last, QSize image, QSize marker, QRect bounds) const;
};

struct TargetResult {
    TemplateMatch match;
    std::optional<QPoint> marker;
    int count = 0;
    int primaryCount = 0;
};

// On initial acquisition, index/count are applied AFTER filtering. Once locked,
// associate the closest primary first. A failed marker check ends the lock.
TargetResult locateTarget(const QImage& frame, const QRect& capture,
                          const QImage& image, const QImage& marker,
                          const TargetQuery& query,
                          const std::optional<QPoint>& last = {},
                          const QImage& previousFrame = {},
                          const std::function<bool()>& keepGoing = {});

} // namespace openamk
