#pragma once
// 좌표 자료형과 변환. 규칙 전체는 docs/COORDINATES.md
//
// - 논리 좌표는 정수 TileCoord 이고 렌더러와 무관하다. 월드 좌표는 f64 (+X 오른쪽, +Y 아래).
// - 음수 좌표의 청크 계산은 내림 나눗셈과 0 이상의 나머지를 쓴다.
// - 타일 영역은 왼쪽 · 위 경계를 포함하고 오른쪽 · 아래 경계를 포함하지 않는다. Hex 의 변 위 점은 cube 반올림 규칙으로
//   정확히 한 타일에 속한다.
// - Hex 의 TileCoord 는 오프셋 좌표 (x = 열, y = 행) 다. Axial · Cube 로 바꿀 수 있다.

#include <algorithm>
#include <array>
#include <functional>
#include <limits>

#include <tiloryta/core/Base.hpp>

namespace tiloryta::inline TILORYTA_ABI_NAMESPACE {

// 타일 좌표의 절댓값 한계. 이웃 · 영역 계산이 i32 를 넘지 않게 여유를 둔다. 이보다 먼 좌표의 쓰기는 OutOfRange
inline constexpr i32 kMaxTileCoord = 1 << 30;

[[nodiscard]] constexpr i64 floorDiv(i64 a, i64 b) noexcept { // b > 0
    const i64 q = a / b;
    return a % b < 0 ? q - 1 : q;
}
[[nodiscard]] constexpr i64 floorMod(i64 a, i64 b) noexcept { // b > 0, 결과 [0, b)
    const i64 r = a % b;
    return r < 0 ? r + b : r;
}

struct TileCoord {
    i32 x = 0;
    i32 y = 0;
    friend constexpr auto operator<=>(const TileCoord&, const TileCoord&) noexcept = default;
};
[[nodiscard]] constexpr bool isSupported(TileCoord c) noexcept {
    return c.x >= -kMaxTileCoord && c.x <= kMaxTileCoord && c.y >= -kMaxTileCoord && c.y <= kMaxTileCoord;
}
// 세부 Grid (SubGrid) 의 셀 좌표
struct GridCoord {
    i32 x = 0;
    i32 y = 0;
    friend constexpr auto operator<=>(const GridCoord&, const GridCoord&) noexcept = default;
};
struct ChunkCoord {
    i32 x = 0;
    i32 y = 0;
    friend constexpr bool operator==(const ChunkCoord&, const ChunkCoord&) noexcept = default;
    // 순회 순서: 행 (y) → 열 (x)
    friend constexpr std::strong_ordering operator<=>(const ChunkCoord& a, const ChunkCoord& b) noexcept {
        return a.y != b.y ? a.y <=> b.y : a.x <=> b.x;
    }
};
// 청크 안의 셀 좌표 [0, chunkSize)
struct LocalCoord {
    u16 x = 0;
    u16 y = 0;
    friend constexpr bool operator==(const LocalCoord&, const LocalCoord&) noexcept = default;
};
struct WorldCoord {
    f64 x = 0.0;
    f64 y = 0.0;
    friend constexpr bool operator==(const WorldCoord&, const WorldCoord&) noexcept = default;
    friend constexpr WorldCoord operator+(WorldCoord a, WorldCoord b) noexcept { return {a.x + b.x, a.y + b.y}; }
    friend constexpr WorldCoord operator-(WorldCoord a, WorldCoord b) noexcept { return {a.x - b.x, a.y - b.y}; }
};
struct WorldRect {
    f64 x = 0.0;
    f64 y = 0.0;
    f64 width = 0.0;
    f64 height = 0.0;
    // 면적이 있는 겹침만 센다 (맞닿기만 한 것은 겹침이 아니다)
    [[nodiscard]] constexpr bool intersects(const WorldRect& o) const noexcept {
        return x < o.x + o.width && o.x < x + width && y < o.y + o.height && o.y < y + height;
    }
    friend constexpr bool operator==(const WorldRect&, const WorldRect&) noexcept = default;
};
struct AxialCoord {
    i32 q = 0;
    i32 r = 0;
    friend constexpr bool operator==(const AxialCoord&, const AxialCoord&) noexcept = default;
};
// q + r + s = 0
struct CubeCoord {
    i32 q = 0;
    i32 r = 0;
    i32 s = 0;
    friend constexpr bool operator==(const CubeCoord&, const CubeCoord&) noexcept = default;
};

// 타일 사각형. 반열린 구간. 계산은 i64 라 넘치지 않는다
struct TileRegion {
    i32 x = 0;
    i32 y = 0;
    u32 width = 0;
    u32 height = 0;

    [[nodiscard]] constexpr bool empty() const noexcept { return width == 0 || height == 0; }
    [[nodiscard]] constexpr i64 right() const noexcept { return i64{x} + width; }
    [[nodiscard]] constexpr i64 bottom() const noexcept { return i64{y} + height; }
    [[nodiscard]] constexpr u64 cellCount() const noexcept { return u64{width} * height; }
    [[nodiscard]] constexpr bool contains(i64 cx, i64 cy) const noexcept {
        return cx >= x && cy >= y && cx < right() && cy < bottom();
    }
    [[nodiscard]] constexpr bool contains(TileCoord c) const noexcept { return contains(i64{c.x}, i64{c.y}); }
    [[nodiscard]] constexpr bool contains(const TileRegion& o) const noexcept {
        return o.empty() || (o.x >= x && o.y >= y && o.right() <= right() && o.bottom() <= bottom());
    }
    // 영역 전체가 지원 범위 (kMaxTileCoord) 안인가
    [[nodiscard]] constexpr bool supported() const noexcept {
        return isSupported({x, y}) && right() - 1 <= kMaxTileCoord && bottom() - 1 <= kMaxTileCoord;
    }
    // [x0, x1) × [y0, y1). 끝을 i32 로 잘라 낸다. 비었으면 {}
    [[nodiscard]] static constexpr TileRegion fromBounds(i64 x0, i64 y0, i64 x1, i64 y1) noexcept {
        constexpr i64 lo = std::numeric_limits<i32>::min();
        constexpr i64 hi = std::numeric_limits<i32>::max(); // 너비가 u32 를 넘지 않는다
        x0 = std::clamp(x0, lo, hi);
        y0 = std::clamp(y0, lo, hi);
        x1 = std::clamp(x1, lo, hi);
        y1 = std::clamp(y1, lo, hi);
        if (x1 <= x0 || y1 <= y0) {
            return {};
        }
        return {static_cast<i32>(x0), static_cast<i32>(y0), static_cast<u32>(x1 - x0), static_cast<u32>(y1 - y0)};
    }
    [[nodiscard]] constexpr TileRegion intersected(const TileRegion& o) const noexcept {
        return fromBounds(std::max<i64>(x, o.x), std::max<i64>(y, o.y), std::min(right(), o.right()), std::min(bottom(), o.bottom()));
    }
    // 둘을 모두 담는 가장 작은 사각형. 빈 영역은 무시한다
    [[nodiscard]] constexpr TileRegion united(const TileRegion& o) const noexcept {
        if (empty()) {
            return o;
        }
        if (o.empty()) {
            return *this;
        }
        return fromBounds(std::min<i64>(x, o.x), std::min<i64>(y, o.y), std::max(right(), o.right()), std::max(bottom(), o.bottom()));
    }
    [[nodiscard]] constexpr TileRegion expanded(u32 n) const noexcept {
        return empty() ? TileRegion{} : fromBounds(i64{x} - n, i64{y} - n, right() + n, bottom() + n);
    }
    friend constexpr bool operator==(const TileRegion&, const TileRegion&) noexcept = default;
};

// 최소 · 최대 (둘 다 포함) 로 나타낸 범위
struct TileBounds {
    TileCoord min{};
    TileCoord max{};
    [[nodiscard]] constexpr TileRegion region() const noexcept {
        return TileRegion::fromBounds(min.x, min.y, i64{max.x} + 1, i64{max.y} + 1);
    }
    friend constexpr bool operator==(const TileBounds&, const TileBounds&) noexcept = default;
};

enum class GridType : u8 { Orthogonal = 0, Isometric = 1, Hexagonal = 2 };
enum class HexOrientation : u8 { PointyTop = 0, FlatTop = 1 };
// 반 칸 밀리는 줄: PointyTop 은 행, FlatTop 은 열
enum class HexOffset : u8 { Odd = 0, Even = 1 };

struct GridLayout {
    GridType type = GridType::Orthogonal;
    HexOrientation hexOrientation = HexOrientation::PointyTop;
    HexOffset hexOffset = HexOffset::Odd;
    f64 tileWidth = 32.0; // 타일을 둘러싼 사각형의 크기 (월드 단위)
    f64 tileHeight = 32.0;
    WorldCoord origin{}; // 타일 (0, 0) 을 둘러싼 사각형의 왼쪽 위. Isometric 은 위쪽 꼭짓점

    // 크기가 양의 유한수이고 원점이 유한한가
    [[nodiscard]] Result<void> validate() const;
    friend bool operator==(const GridLayout&, const GridLayout&) = default;
};

[[nodiscard]] constexpr bool isValidChunkSize(u32 size) noexcept {
    return size == 8 || size == 16 || size == 32 || size == 64 || size == 128;
}
inline constexpr u32 kDefaultChunkSize = 32;

[[nodiscard]] constexpr ChunkCoord tileToChunk(TileCoord c, u32 chunkSize) noexcept {
    return {static_cast<i32>(floorDiv(c.x, chunkSize)), static_cast<i32>(floorDiv(c.y, chunkSize))};
}
[[nodiscard]] constexpr LocalCoord globalToLocal(TileCoord c, u32 chunkSize) noexcept {
    return {static_cast<u16>(floorMod(c.x, chunkSize)), static_cast<u16>(floorMod(c.y, chunkSize))};
}
// 청크의 첫 타일. 지원 범위 밖의 청크 좌표는 i32 로 잘린다
[[nodiscard]] constexpr TileCoord chunkToTile(ChunkCoord c, u32 chunkSize) noexcept {
    constexpr i64 lo = std::numeric_limits<i32>::min();
    constexpr i64 hi = std::numeric_limits<i32>::max();
    return {static_cast<i32>(std::clamp(i64{c.x} * chunkSize, lo, hi)), static_cast<i32>(std::clamp(i64{c.y} * chunkSize, lo, hi))};
}
[[nodiscard]] constexpr TileCoord localToGlobal(ChunkCoord c, LocalCoord l, u32 chunkSize) noexcept {
    const TileCoord o = chunkToTile(c, chunkSize);
    return {o.x + l.x, o.y + l.y};
}

[[nodiscard]] AxialCoord offsetToAxial(TileCoord c, HexOrientation orientation, HexOffset offset) noexcept;
[[nodiscard]] TileCoord axialToOffset(AxialCoord a, HexOrientation orientation, HexOffset offset) noexcept;
[[nodiscard]] constexpr CubeCoord axialToCube(AxialCoord a) noexcept { return {a.q, a.r, -a.q - a.r}; }
[[nodiscard]] constexpr AxialCoord cubeToAxial(CubeCoord c) noexcept { return {c.q, c.r}; }

enum class Neighborhood : u8 {
    Edge = 0,         // 변을 맞댄 이웃: 4 (Orthogonal · Isometric), 6 (Hexagonal)
    EdgeAndCorner = 1 // 꼭짓점까지: 8. Hexagonal 은 Edge 와 같다
};
struct NeighborList {
    std::array<TileCoord, 8> coords{};
    u32 count = 0;
    [[nodiscard]] const TileCoord* begin() const noexcept { return coords.data(); }
    [[nodiscard]] const TileCoord* end() const noexcept { return coords.data() + count; }
};
struct CornerList {
    std::array<WorldCoord, 6> points{};
    u32 count = 0;
    [[nodiscard]] const WorldCoord* begin() const noexcept { return points.data(); }
    [[nodiscard]] const WorldCoord* end() const noexcept { return points.data() + count; }
};

class CoordinateConverter {
public:
    explicit CoordinateConverter(const GridLayout& layout, u32 chunkSize = kDefaultChunkSize) noexcept
        : m_layout(layout), m_chunkSize(chunkSize) {}

    [[nodiscard]] const GridLayout& layout() const noexcept { return m_layout; }
    [[nodiscard]] u32 chunkSize() const noexcept { return m_chunkSize; }

    // 타일을 둘러싼 사각형의 왼쪽 위
    [[nodiscard]] WorldCoord tileToWorld(TileCoord c) const noexcept;
    [[nodiscard]] WorldRect tileBounds(TileCoord c) const noexcept;
    [[nodiscard]] WorldCoord tileCenter(TileCoord c) const noexcept;
    // 위 (또는 왼쪽 위) 꼭짓점부터 화면에서 시계 방향
    [[nodiscard]] CornerList tileCorners(TileCoord c) const noexcept;

    // 점이 속한 타일 (Picking). 유한하지 않거나 지원 범위 밖이면 nullopt
    [[nodiscard]] std::optional<TileCoord> worldToTile(WorldCoord p) const noexcept;
    // 타일 단위의 연속 좌표 (타일 (x, y) = [x, x+1) × [y, y+1)). Orthogonal · Isometric 만 뜻이 있다. Hexagonal 은 nullopt
    [[nodiscard]] std::optional<WorldCoord> worldToTileSpace(WorldCoord p) const noexcept;
    [[nodiscard]] std::optional<WorldCoord> tileSpaceToWorld(WorldCoord t) const noexcept;

    [[nodiscard]] ChunkCoord tileToChunk(TileCoord c) const noexcept { return tiloryta::tileToChunk(c, m_chunkSize); }
    [[nodiscard]] TileCoord chunkToTile(ChunkCoord c) const noexcept { return tiloryta::chunkToTile(c, m_chunkSize); }
    [[nodiscard]] LocalCoord globalToLocal(TileCoord c) const noexcept { return tiloryta::globalToLocal(c, m_chunkSize); }
    [[nodiscard]] TileCoord localToGlobal(ChunkCoord c, LocalCoord l) const noexcept {
        return tiloryta::localToGlobal(c, l, m_chunkSize);
    }

    [[nodiscard]] AxialCoord toAxial(TileCoord c) const noexcept {
        return offsetToAxial(c, m_layout.hexOrientation, m_layout.hexOffset);
    }
    [[nodiscard]] TileCoord fromAxial(AxialCoord a) const noexcept {
        return axialToOffset(a, m_layout.hexOrientation, m_layout.hexOffset);
    }

    // 순서: Orthogonal · Isometric 은 북 · 동 · 남 · 서 (· 북동 · 남동 · 남서 · 북서), Hexagonal 은 axial (+1,0) 부터 (+1,-1) 방향으로
    [[nodiscard]] NeighborList neighbors(TileCoord c, Neighborhood mode = Neighborhood::Edge) const noexcept;
    // 이웃을 건너는 최소 걸음 수. Edge: 맨해튼 / Hex 거리, EdgeAndCorner: 체비쇼프
    [[nodiscard]] u32 gridDistance(TileCoord a, TileCoord b, Neighborhood mode = Neighborhood::Edge) const noexcept;
    // 영역의 모든 타일을 둘러싼 월드 사각형
    [[nodiscard]] WorldRect regionBounds(const TileRegion& r) const noexcept;
    // 사각형과 겹치는 모든 타일을 담는 영역 (Isometric · Hexagonal 은 겹치지 않는 타일도 섞인다)
    [[nodiscard]] TileRegion tilesInWorldRect(const WorldRect& r) const noexcept;

private:
    GridLayout m_layout;
    u32 m_chunkSize;
};

} // namespace tiloryta

template <>
struct std::hash<tiloryta::TileCoord> {
    std::size_t operator()(const tiloryta::TileCoord& c) const noexcept {
        std::uint64_t v = (std::uint64_t{static_cast<std::uint32_t>(c.y)} << 32) | static_cast<std::uint32_t>(c.x);
        v = (v ^ (v >> 31)) * 0x9E37'79B9'7F4A'7C15ull;
        return static_cast<std::size_t>(v ^ (v >> 29));
    }
};
template <>
struct std::hash<tiloryta::ChunkCoord> {
    std::size_t operator()(const tiloryta::ChunkCoord& c) const noexcept {
        return std::hash<tiloryta::TileCoord>{}({c.x, c.y});
    }
};
