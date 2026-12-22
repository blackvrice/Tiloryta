#include <cmath>

#include <tiloryta/coordinate/Coordinate.hpp>

namespace tiloryta::inline TILORYTA_ABI_NAMESPACE {
namespace {

// 밀린 줄이면 1
constexpr i64 shifted(i64 line, HexOffset offset) noexcept { return floorMod(line, 2) == (offset == HexOffset::Odd ? 1 : 0) ? 1 : 0; }

// 내림한 값이 지원 범위 안이면 정수로 바꾼다 (NaN 은 비교에서 걸러진다)
std::optional<i32> toCoord(f64 v) noexcept {
    const f64 f = std::floor(v);
    if (!(f >= -f64{kMaxTileCoord} && f <= f64{kMaxTileCoord})) {
        return std::nullopt;
    }
    return static_cast<i32>(f);
}
i64 clampedFloor(f64 v) noexcept {
    constexpr f64 limit = 4.0 * kMaxTileCoord;
    return std::isnan(v) ? 0 : static_cast<i64>(std::floor(std::clamp(v, -limit, limit)));
}

} // namespace

Result<void> GridLayout::validate() const {
    if (!(std::isfinite(tileWidth) && tileWidth > 0.0 && std::isfinite(tileHeight) && tileHeight > 0.0)) {
        return makeError(ErrorCode::InvalidArgument, "tile size must be positive and finite");
    }
    if (!std::isfinite(origin.x) || !std::isfinite(origin.y)) {
        return makeError(ErrorCode::InvalidArgument, "grid origin must be finite");
    }
    if (type > GridType::Hexagonal || hexOrientation > HexOrientation::FlatTop || hexOffset > HexOffset::Even) {
        return makeError(ErrorCode::InvalidArgument, "unknown grid type");
    }
    return {};
}

AxialCoord offsetToAxial(TileCoord c, HexOrientation orientation, HexOffset offset) noexcept {
    // Odd: q = x - (y - (y&1)) / 2,  Even: q = x - (y + (y&1)) / 2
    const bool pointy = orientation == HexOrientation::PointyTop;
    const i64 line = pointy ? c.y : c.x;
    const i64 other = pointy ? c.x : c.y;
    const i64 half = offset == HexOffset::Odd ? floorDiv(line, 2) : floorDiv(line + 1, 2);
    const i32 a = static_cast<i32>(other - half);
    return pointy ? AxialCoord{a, c.y} : AxialCoord{c.x, a};
}

TileCoord axialToOffset(AxialCoord a, HexOrientation orientation, HexOffset offset) noexcept {
    const bool pointy = orientation == HexOrientation::PointyTop;
    const i64 line = pointy ? a.r : a.q;
    const i64 other = pointy ? a.q : a.r;
    const i64 half = offset == HexOffset::Odd ? floorDiv(line, 2) : floorDiv(line + 1, 2);
    const i32 v = static_cast<i32>(other + half);
    return pointy ? TileCoord{v, a.r} : TileCoord{a.q, v};
}

WorldCoord CoordinateConverter::tileToWorld(TileCoord c) const noexcept {
    const f64 w = m_layout.tileWidth;
    const f64 h = m_layout.tileHeight;
    const f64 x = c.x;
    const f64 y = c.y;
    switch (m_layout.type) {
    case GridType::Orthogonal: return {m_layout.origin.x + x * w, m_layout.origin.y + y * h};
    case GridType::Isometric:
        // 위 꼭짓점은 ((x - y) w/2, (x + y) h/2). 둘러싼 사각형은 거기서 왼쪽으로 반 칸
        return {m_layout.origin.x + (x - y - 1.0) * (w * 0.5), m_layout.origin.y + (x + y) * (h * 0.5)};
    case GridType::Hexagonal:
        if (m_layout.hexOrientation == HexOrientation::PointyTop) {
            return {m_layout.origin.x + (x + 0.5 * static_cast<f64>(shifted(c.y, m_layout.hexOffset))) * w,
                    m_layout.origin.y + y * (h * 0.75)};
        }
        return {m_layout.origin.x + x * (w * 0.75),
                m_layout.origin.y + (y + 0.5 * static_cast<f64>(shifted(c.x, m_layout.hexOffset))) * h};
    }
    return {};
}

WorldRect CoordinateConverter::tileBounds(TileCoord c) const noexcept {
    const WorldCoord p = tileToWorld(c);
    return {p.x, p.y, m_layout.tileWidth, m_layout.tileHeight};
}

WorldCoord CoordinateConverter::tileCenter(TileCoord c) const noexcept {
    const WorldCoord p = tileToWorld(c);
    return {p.x + m_layout.tileWidth * 0.5, p.y + m_layout.tileHeight * 0.5};
}

CornerList CoordinateConverter::tileCorners(TileCoord c) const noexcept {
    const WorldCoord p = tileToWorld(c);
    const f64 w = m_layout.tileWidth;
    const f64 h = m_layout.tileHeight;
    const auto at = [&](f64 fx, f64 fy) { return WorldCoord{p.x + fx * w, p.y + fy * h}; };
    CornerList l;
    switch (m_layout.type) {
    case GridType::Orthogonal:
        l.count = 4;
        l.points = {at(0, 0), at(1, 0), at(1, 1), at(0, 1)};
        break;
    case GridType::Isometric:
        l.count = 4;
        l.points = {at(0.5, 0), at(1, 0.5), at(0.5, 1), at(0, 0.5)};
        break;
    case GridType::Hexagonal:
        l.count = 6;
        if (m_layout.hexOrientation == HexOrientation::PointyTop) {
            l.points = {at(0.5, 0), at(1, 0.25), at(1, 0.75), at(0.5, 1), at(0, 0.75), at(0, 0.25)};
        } else {
            l.points = {at(0.25, 0), at(0.75, 0), at(1, 0.5), at(0.75, 1), at(0.25, 1), at(0, 0.5)};
        }
        break;
    }
    return l;
}

std::optional<WorldCoord> CoordinateConverter::worldToTileSpace(WorldCoord p) const noexcept {
    const f64 u = (p.x - m_layout.origin.x) / m_layout.tileWidth;
    const f64 v = (p.y - m_layout.origin.y) / m_layout.tileHeight;
    switch (m_layout.type) {
    case GridType::Orthogonal: return WorldCoord{u, v};
    case GridType::Isometric: return WorldCoord{v + u, v - u};
    case GridType::Hexagonal: break;
    }
    return std::nullopt;
}

std::optional<WorldCoord> CoordinateConverter::tileSpaceToWorld(WorldCoord t) const noexcept {
    const f64 w = m_layout.tileWidth;
    const f64 h = m_layout.tileHeight;
    switch (m_layout.type) {
    case GridType::Orthogonal: return WorldCoord{m_layout.origin.x + t.x * w, m_layout.origin.y + t.y * h};
    case GridType::Isometric:
        return WorldCoord{m_layout.origin.x + (t.x - t.y) * (w * 0.5), m_layout.origin.y + (t.x + t.y) * (h * 0.5)};
    case GridType::Hexagonal: break;
    }
    return std::nullopt;
}

std::optional<TileCoord> CoordinateConverter::worldToTile(WorldCoord p) const noexcept {
    if (const auto t = worldToTileSpace(p)) {
        const auto x = toCoord(t->x);
        const auto y = toCoord(t->y);
        return x && y ? std::optional<TileCoord>({*x, *y}) : std::nullopt;
    }
    // 가장 가까운 육각형: 크기 1 로 정규화한 뒤 cube 반올림. cube 좌표는 선형이라 늘린 육각형에도 맞다
    const f64 u = (p.x - m_layout.origin.x) / m_layout.tileWidth;
    const f64 v = (p.y - m_layout.origin.y) / m_layout.tileHeight;
    const bool pointy = m_layout.hexOrientation == HexOrientation::PointyTop;
    // 타일 axial (0, 0) 의 중심. Even 은 0번 줄이 반 칸 밀려 있다
    const f64 lineShift = m_layout.hexOffset == HexOffset::Even ? 0.5 : 0.0;
    const f64 along = (pointy ? u : v) - 0.5 - lineShift;
    const f64 line = ((pointy ? v : u) - 0.5) / 0.75;
    const f64 fa = along - line * 0.5; // 줄 방향 축 (pointy: q, flat: r)
    const f64 fs = -fa - line;
    f64 ra = std::floor(fa + 0.5);
    f64 rl = std::floor(line + 0.5);
    const f64 rs = std::floor(fs + 0.5);
    const f64 da = std::fabs(ra - fa);
    const f64 dl = std::fabs(rl - line);
    const f64 ds = std::fabs(rs - fs);
    if (da > dl && da > ds) {
        ra = -rl - rs;
    } else if (dl > ds) {
        rl = -ra - rs;
    }
    constexpr f64 limit = 1.5 * kMaxTileCoord; // axial 은 오프셋보다 절반만큼 더 커질 수 있다
    if (!(std::fabs(ra) <= limit && std::fabs(rl) <= f64{kMaxTileCoord})) {
        return std::nullopt;
    }
    const i32 a = static_cast<i32>(ra);
    const i32 l = static_cast<i32>(rl);
    const TileCoord c = fromAxial(pointy ? AxialCoord{a, l} : AxialCoord{l, a});
    return isSupported(c) ? std::optional<TileCoord>(c) : std::nullopt;
}

NeighborList CoordinateConverter::neighbors(TileCoord c, Neighborhood mode) const noexcept {
    NeighborList l;
    const auto add = [&](i64 x, i64 y) {
        if (x >= std::numeric_limits<i32>::min() && x <= std::numeric_limits<i32>::max() && y >= std::numeric_limits<i32>::min() &&
            y <= std::numeric_limits<i32>::max()) {
            l.coords[l.count++] = {static_cast<i32>(x), static_cast<i32>(y)};
        }
    };
    if (m_layout.type == GridType::Hexagonal) {
        const AxialCoord a = toAxial(c);
        constexpr std::array<std::array<i32, 2>, 6> d{{{1, 0}, {1, -1}, {0, -1}, {-1, 0}, {-1, 1}, {0, 1}}};
        for (const auto& [dq, dr] : d) {
            const TileCoord n = fromAxial({a.q + dq, a.r + dr});
            add(n.x, n.y);
        }
        return l;
    }
    constexpr std::array<std::array<i32, 2>, 8> d{{{0, -1}, {1, 0}, {0, 1}, {-1, 0}, {1, -1}, {1, 1}, {-1, 1}, {-1, -1}}};
    const usize n = mode == Neighborhood::Edge ? 4 : 8;
    for (usize i = 0; i < n; ++i) {
        add(i64{c.x} + d[i][0], i64{c.y} + d[i][1]);
    }
    return l;
}

u32 CoordinateConverter::gridDistance(TileCoord a, TileCoord b, Neighborhood mode) const noexcept {
    const auto abs64 = [](i64 v) { return v < 0 ? -v : v; };
    i64 d = 0;
    if (m_layout.type == GridType::Hexagonal) {
        const AxialCoord p = toAxial(a);
        const AxialCoord q = toAxial(b);
        const i64 dq = i64{p.q} - q.q;
        const i64 dr = i64{p.r} - q.r;
        d = (abs64(dq) + abs64(dr) + abs64(dq + dr)) / 2;
    } else {
        const i64 dx = abs64(i64{a.x} - b.x);
        const i64 dy = abs64(i64{a.y} - b.y);
        d = mode == Neighborhood::Edge ? dx + dy : std::max(dx, dy);
    }
    return static_cast<u32>(std::min<i64>(d, std::numeric_limits<u32>::max()));
}

WorldRect CoordinateConverter::regionBounds(const TileRegion& r) const noexcept {
    if (r.empty()) {
        return {};
    }
    const i32 x1 = static_cast<i32>(r.right() - 1);
    const i32 y1 = static_cast<i32>(r.bottom() - 1);
    WorldRect b = tileBounds({r.x, r.y});
    const auto add = [&](TileCoord c) {
        const WorldRect t = tileBounds(c);
        const f64 right = std::max(b.x + b.width, t.x + t.width);
        const f64 bottom = std::max(b.y + b.height, t.y + t.height);
        b.x = std::min(b.x, t.x);
        b.y = std::min(b.y, t.y);
        b.width = right - b.x;
        b.height = bottom - b.y;
    };
    add({x1, r.y});
    add({r.x, y1});
    add({x1, y1});
    if (m_layout.type == GridType::Hexagonal) { // 밀린 줄과 밀리지 않은 줄이 모두 들어가야 한다
        if (r.height > 1) {
            add({r.x, r.y + 1});
            add({x1, r.y + 1});
        }
        if (r.width > 1) {
            add({r.x + 1, r.y});
            add({r.x + 1, y1});
        }
    }
    return b;
}

TileRegion CoordinateConverter::tilesInWorldRect(const WorldRect& r) const noexcept {
    if (!(r.width > 0.0 && r.height > 0.0)) {
        return {};
    }
    const f64 u0 = (r.x - m_layout.origin.x) / m_layout.tileWidth;
    const f64 v0 = (r.y - m_layout.origin.y) / m_layout.tileHeight;
    const f64 u1 = u0 + r.width / m_layout.tileWidth;
    const f64 v1 = v0 + r.height / m_layout.tileHeight;
    const auto ceilExclusive = [](f64 v) { return clampedFloor(std::ceil(v)); };
    switch (m_layout.type) {
    case GridType::Orthogonal: return TileRegion::fromBounds(clampedFloor(u0), clampedFloor(v0), ceilExclusive(u1), ceilExclusive(v1));
    case GridType::Isometric:
        // x = v + u, y = v - u. 네 모서리의 최소 · 최대
        return TileRegion::fromBounds(clampedFloor(v0 + u0), clampedFloor(v0 - u1), ceilExclusive(v1 + u1), ceilExclusive(v1 - u0));
    case GridType::Hexagonal:
        if (m_layout.hexOrientation == HexOrientation::PointyTop) {
            return TileRegion::fromBounds(clampedFloor(u0 - 0.5), clampedFloor((v0 - 0.25) / 0.75), ceilExclusive(u1), ceilExclusive(v1 / 0.75));
        }
        return TileRegion::fromBounds(clampedFloor((u0 - 0.25) / 0.75), clampedFloor(v0 - 0.5), ceilExclusive(u1 / 0.75), ceilExclusive(v1));
    }
    return {};
}

} // namespace tiloryta
