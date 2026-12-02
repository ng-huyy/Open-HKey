#pragma once
#include <algorithm>

namespace hkey {
struct OverlayFrame {
    double centerY;
    unsigned char alpha;
    bool finished;
};

inline OverlayFrame overlayFrame(double elapsedMs, double startY, double endY) {
    const double progress = (std::max)(0.0, (std::min)(elapsedMs / 520.0, 1.0));
    const double t = progress - 1.0;
    // Chuyển động chậm dần và nảy nhẹ, vượt đích khoảng 4,5% quãng đường.
    const double eased = 1.0 + 2.1 * t * t * t + 1.1 * t * t;
    const double opacity = (std::max)(0.0, (std::min)((840.0 - elapsedMs) / 240.0, 1.0));
    return {startY + (endY - startY) * eased,
        static_cast<unsigned char>(255.0 * opacity + 0.5), elapsedMs >= 840.0};
}
}
