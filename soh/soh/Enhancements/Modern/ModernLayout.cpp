#include "ModernLayout.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace Modern::Layout {

namespace {

constexpr float kN64Width = 320.0f;
constexpr float kN64Height = 240.0f;
constexpr float kMaxHudAspect = 16.0f / 9.0f;
constexpr float kReferenceLines = 1080.0f;
constexpr int32_t kHeartPoints = 48;

struct HeartData {
    std::array<Point, kHeartPoints> outline;
    std::array<float, 3> quarterWidths;
};

float PolygonArea(const std::vector<Point>& poly) {
    float area = 0.0f;
    for (size_t i = 0; i < poly.size(); i++) {
        const Point& a = poly[i];
        const Point& b = poly[(i + 1) % poly.size()];
        area += a.x * b.y - b.x * a.y;
    }
    return std::fabs(area) * 0.5f;
}

// Keeps the part of the polygon with x <= cut (single-plane Sutherland-Hodgman).
std::vector<Point> ClipLeftOf(const std::array<Point, kHeartPoints>& poly, float cut) {
    std::vector<Point> out;
    for (size_t i = 0; i < poly.size(); i++) {
        const Point& cur = poly[i];
        const Point& next = poly[(i + 1) % poly.size()];
        const bool curIn = cur.x <= cut;
        const bool nextIn = next.x <= cut;
        if (curIn) {
            out.push_back(cur);
        }
        if (curIn != nextIn) {
            const float t = (cut - cur.x) / (next.x - cur.x);
            out.push_back({ cut, cur.y + t * (next.y - cur.y) });
        }
    }
    return out;
}

HeartData BuildHeart() {
    HeartData data;
    std::array<Point, kHeartPoints> raw;
    float minX = 1e9f, maxX = -1e9f, minY = 1e9f, maxY = -1e9f;
    for (int32_t i = 0; i < kHeartPoints; i++) {
        const float t = 2.0f * 3.14159265f * static_cast<float>(i) / kHeartPoints;
        const float s = std::sin(t);
        const float x = 16.0f * s * s * s;
        const float y = -(13.0f * std::cos(t) - 5.0f * std::cos(2 * t) - 2.0f * std::cos(3 * t) - std::cos(4 * t));
        raw[i] = { x, y };
        minX = std::min(minX, x);
        maxX = std::max(maxX, x);
        minY = std::min(minY, y);
        maxY = std::max(maxY, y);
    }
    for (int32_t i = 0; i < kHeartPoints; i++) {
        data.outline[i] = { (raw[i].x - minX) / (maxX - minX), (raw[i].y - minY) / (maxY - minY) };
    }

    const std::vector<Point> full(data.outline.begin(), data.outline.end());
    const float totalArea = PolygonArea(full);
    for (int32_t q = 0; q < 3; q++) {
        const float target = totalArea * (q + 1) / 4.0f;
        float lo = 0.0f, hi = 1.0f;
        for (int32_t iter = 0; iter < 32; iter++) {
            const float mid = (lo + hi) * 0.5f;
            if (PolygonArea(ClipLeftOf(data.outline, mid)) < target) {
                lo = mid;
            } else {
                hi = mid;
            }
        }
        data.quarterWidths[q] = (lo + hi) * 0.5f;
    }
    return data;
}

const HeartData& GetHeart() {
    static const HeartData heart = BuildHeart();
    return heart;
}

} // namespace

Rect ComputeGameImageRect(const Rect& gameWindow, const GameImageParams& params) {
    float posX = 0.0f;
    float posY = 0.0f;
    float width = gameWindow.w;
    float height = gameWindow.h;

    if (params.lowResMode == 1) {
        const float sw = height * kN64Width / kN64Height;
        posX = std::floor(width / 2.0f - sw / 2.0f);
        width = sw;
    } else if (params.advancedResolution && params.renderWidth > 0 && params.renderHeight > 0) {
        const float renderW = static_cast<float>(params.renderWidth);
        const float renderH = static_cast<float>(params.renderHeight);
        if (!params.pixelPerfect) {
            if (!params.ignoreAspectCorrection) {
                float sWidth = height * renderW / renderH;
                float sHeight = width * renderH / renderW;
                float sPosX = std::floor(width / 2.0f - sWidth / 2.0f);
                float sPosY = std::floor(height / 2.0f - sHeight / 2.0f);
                if (sPosY < 0.0f) {
                    sPosY = 0.0f;
                    sHeight = height;
                }
                if (sPosX < 0.0f) {
                    sPosX = 0.0f;
                    sWidth = width;
                }
                posX = sPosX;
                posY = sPosY;
                width = sWidth;
                height = sHeight;
            }
        } else {
            const float factor = static_cast<float>(std::max(params.integerScaleFactor, 1));
            posX = std::floor(width / 2.0f - (renderW * factor) / 2.0f);
            posY = std::floor(height / 2.0f - (renderH * factor) / 2.0f);
            width = renderW * factor;
            height = renderH * factor;
        }
    }

    return { gameWindow.x + posX, gameWindow.y + posY, width, height };
}

Rect ComputeHudFrame(const Rect& image, bool fullWidth) {
    Rect frame = image;
    if (!fullWidth && image.h > 0.0f && image.w / image.h > kMaxHudAspect + 0.01f) {
        const float width = image.h * kMaxHudAspect;
        frame.x = image.x + (image.w - width) / 2.0f;
        frame.w = width;
    }
    return frame;
}

float ComputeUnit(const Rect& frame, float uiScale) {
    // Narrower-than-4:3 frames are limited by width so the HUD never runs off the sides.
    const float lines = std::min(frame.h, frame.w * 0.75f);
    return std::max(lines, 1.0f) / kReferenceLines * uiScale;
}

float ComputeSafeMargin(const Rect& frame) {
    return std::max(6.0f, 0.035f * std::min(frame.h, frame.w * 0.75f));
}

Point N64ToScreen(const Rect& image, float n64X, float n64Y) {
    if (image.h <= 0.0f) {
        return { image.x, image.y };
    }
    const float aspect = image.w / image.h;
    const float leftEdge = kN64Width / 2.0f - kN64Height / 2.0f * aspect;
    const float scale = image.h / kN64Height;
    return { image.x + (n64X - leftEdge) * scale, image.y + n64Y * scale };
}

const float* HeartQuarterWidthFractions() {
    return GetHeart().quarterWidths.data();
}

const Point* HeartOutline(int32_t* count) {
    *count = kHeartPoints;
    return GetHeart().outline.data();
}

} // namespace Modern::Layout
