#include <algorithm>
#include <cmath>

#include <tiloryta/tile/Tile.hpp>

namespace tiloryta::inline TILORYTA_ABI_NAMESPACE {

Result<void> TileCollision::validate() const {
    const auto finite = [](f32 v) { return std::isfinite(v); };
    if (kind > Kind::Polygon) {
        return makeError(ErrorCode::InvalidArgument, "unknown collision kind");
    }
    if ((kind == Kind::Rects) != !rects.empty() || (kind == Kind::Polygon) != !polygon.empty()) {
        return makeError(ErrorCode::InvalidArgument, "collision data does not match its kind");
    }
    for (const RectF& r : rects) {
        if (!finite(r.x) || !finite(r.y) || !finite(r.width) || !finite(r.height) || r.width <= 0.0f || r.height <= 0.0f) {
            return makeError(ErrorCode::InvalidArgument, "collision rectangle must be finite and not empty");
        }
        if (r.x < 0.0f || r.y < 0.0f || r.x + r.width > 1.0f || r.y + r.height > 1.0f) {
            return makeError(ErrorCode::InvalidArgument, "collision rectangle must stay inside the tile (0 to 1)");
        }
    }
    if (kind == Kind::Polygon && polygon.size() < 3) {
        return makeError(ErrorCode::InvalidArgument, "collision polygon needs at least 3 points");
    }
    if (!std::all_of(polygon.begin(), polygon.end(), [&](Vec2 p) { return p.x >= 0.0f && p.y >= 0.0f && p.x <= 1.0f && p.y <= 1.0f; })) {
        return makeError(ErrorCode::InvalidArgument, "collision polygon must stay inside the tile (0 to 1)");
    }
    return {};
}

bool pointInPolygon(std::span<const Vec2> polygon, Vec2 p) noexcept {
    bool inside = false;
    for (usize i = 0, j = polygon.size() - 1; i < polygon.size(); j = i++) {
        const Vec2 a = polygon[i];
        const Vec2 b = polygon[j];
        if ((a.y > p.y) != (b.y > p.y) && p.x < (b.x - a.x) * (p.y - a.y) / (b.y - a.y) + a.x) {
            inside = !inside;
        }
    }
    return inside;
}

bool TileCollision::blocks(TileTransform transform, f32 x0, f32 y0, f32 x1, f32 y1) const noexcept {
    switch (kind) {
    case Kind::None: return false;
    case Kind::Full: return true;
    case Kind::Rects:
        return std::any_of(rects.begin(), rects.end(), [&](const RectF& r) {
            const Vec2 a = transform.apply({r.x, r.y});
            const Vec2 b = transform.apply({r.x + r.width, r.y + r.height});
            return std::min(a.x, b.x) < x1 && x0 < std::max(a.x, b.x) && std::min(a.y, b.y) < y1 && y0 < std::max(a.y, b.y);
        });
    case Kind::Polygon: {
        // 다각형 대신 점을 거꾸로 돌린다: 역변환 = 회전을 되돌린 뒤 반전
        Vec2 p{(x0 + x1) * 0.5f, (y0 + y1) * 0.5f};
        p = TileTransform::make(4u - transform.rotation()).apply(p);
        p = TileTransform::make(0, transform.flipX(), transform.flipY()).apply(p);
        return pointInPolygon(polygon, p);
    }
    }
    return false;
}

u64 TileAnimation::totalMs() const noexcept {
    u64 t = 0;
    for (const Frame& f : frames) {
        t += f.durationMs;
    }
    return t;
}

std::optional<u32> TileAnimation::localAt(u64 timeMs) const noexcept {
    const u64 total = totalMs();
    if (total == 0) {
        return frames.empty() ? std::nullopt : std::optional<u32>(frames.front().local);
    }
    u64 t = timeMs % total;
    for (const Frame& f : frames) {
        if (t < f.durationMs) {
            return f.local;
        }
        t -= f.durationMs;
    }
    return frames.back().local;
}

} // namespace tiloryta
