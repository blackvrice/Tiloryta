#pragma once
// 충돌 · 이동 데이터. 경로 탐색 (Navoryta) 과 물리 (Dynamoryta) 가 읽을 자료만 만든다. docs/RTS_INTEGRATION.md

#include <tiloryta/terrain/SubGrid.hpp>

namespace tiloryta::inline TILORYTA_ABI_NAMESPACE {

// 켜진 셀을 겹치지 않는 사각형으로 나눈다 (가로로 가장 길게 잡고 아래로 늘린다). 결과를 out 에 덧붙인다. 순서는 언제나 같다
void mergeRegions(const BitGrid& bits, std::vector<TileRegion>& out);

struct CollisionRect {
    WorldRect bounds{};
    TileRegion tiles{}; // 이 사각형이 나온 타일
    friend bool operator==(const CollisionRect&, const CollisionRect&) = default;
};
struct CollisionPolygon {
    std::vector<WorldCoord> points;
    TileRegion tiles{};
    friend bool operator==(const CollisionPolygon&, const CollisionPolygon&) = default;
};
struct CollisionShapes {
    std::vector<CollisionRect> rects;
    std::vector<CollisionPolygon> polygons;
};

// 타일 단위의 충돌. 타일의 충돌 모양 · 상태 · Override 와 movementBlockLayers 를 본다.
// 지형은 이동 유형마다 다르므로 보지 않는다 → NavigationGrid, 또는 SubGrid::walkability + mergeRegions
class CollisionGrid {
public:
    // 무한 맵은 region 을 정해야 한다
    [[nodiscard]] static Result<CollisionGrid> build(const MapQuery& query, std::optional<TileRegion> region = {});
    [[nodiscard]] const TileRegion& region() const noexcept { return m_full.region(); }
    [[nodiscard]] const BitGrid& full() const noexcept { return m_full; }       // 칸 전체가 막힌 타일
    [[nodiscard]] const BitGrid& partial() const noexcept { return m_partial; } // 일부만 막힌 타일
    [[nodiscard]] bool isSolid(TileCoord c) const noexcept { return m_full.test(c) || m_partial.test(c); }
    // 바뀐 영역을 다시 읽는다. 달라진 타일을 모두 담는 영역을 돌려준다
    TileRegion update(const MapQuery& query, const TileRegion& changed);
    // 월드 좌표의 모양. 전체가 막힌 타일은 합친다: Orthogonal → 사각형, Isometric → 마름모 다각형, Hexagonal → 타일마다 육각형.
    // 일부만 막힌 타일은 그 모양 그대로 (Hexagonal 은 칸의 사각형 안에서 옮긴다)
    [[nodiscard]] CollisionShapes shapes(const MapQuery& query) const;

private:
    BitGrid m_full;
    BitGrid m_partial;
};

struct NavigationCell {
    u16 cost = 0; // 0 = 통과할 수 없음
    i16 height = 0;
    friend bool operator==(const NavigationCell&, const NavigationCell&) = default;
};
// 다른 SDK 로 넘기는 읽기 전용 보기
struct NavigationGridView {
    GridRegion region{};
    std::span<const NavigationCell> cells; // 행 우선, region 크기
    WorldCoord origin{};  // region 왼쪽 위 셀의 왼쪽 위 (Isometric 은 위쪽 꼭짓점)
    WorldCoord axisX{};   // 셀 하나 오른쪽 · 아래로 갈 때의 월드 이동
    WorldCoord axisY{};
};

struct NavigationOptions {
    MovementTypeId type{};
    u32 unitSize = 1;           // 유닛 한 변의 셀 수. 셀의 값은 "왼쪽 위가 여기인 유닛" 의 비용 (밟는 셀의 최댓값)
    bool includeBlockers = true; // 동적 장애물
};

// 이동 유형 하나의 비용 표
class NavigationGrid {
public:
    // Hexagonal 은 셀의 배치가 사각형이 아니므로 Unsupported
    [[nodiscard]] static Result<NavigationGrid> build(const SubGrid& grid, const NavigationOptions& options);
    [[nodiscard]] const GridRegion& region() const noexcept { return m_region; }
    [[nodiscard]] const NavigationOptions& options() const noexcept { return m_options; }
    [[nodiscard]] NavigationCell cell(GridCoord c) const noexcept {
        return m_region.contains(c.x, c.y) ? m_cells[static_cast<usize>(c.y - m_region.y) * m_region.width + static_cast<usize>(c.x - m_region.x)]
                                           : NavigationCell{};
    }
    // grid 의 바뀐 영역 (SubGrid::dirtyRegion) 을 반영한다. 값이 달라진 셀을 모두 담는 영역을 돌려준다 (비었으면 바뀐 것이 없다)
    GridRegion update(const SubGrid& grid, const GridRegion& changed);
    [[nodiscard]] NavigationGridView view() const noexcept { return {m_region, m_cells, m_origin, m_axisX, m_axisY}; }
    [[nodiscard]] usize memoryBytes() const noexcept { return sizeof(*this) + m_cells.capacity() * sizeof(NavigationCell) + m_window.capacity() * sizeof(u32); }

private:
    NavigationGrid() = default;
    GridRegion m_region{};
    NavigationOptions m_options{};
    std::vector<NavigationCell> m_cells;
    std::vector<u32> m_window; // 큰 유닛의 계산에 쓰는 버퍼. 다시 쓴다
    WorldCoord m_origin{}, m_axisX{}, m_axisY{};
};

// 변으로 이어진 통과 가능 셀의 덩어리. 서로 다른 덩어리 사이에는 길이 없다
struct NavigationRegion {
    u32 id = 0; // 1 부터, 처음 나온 순서 (행 우선)
    u64 cellCount = 0;
    GridRegion bounds{};
    GridCoord first{};
    friend bool operator==(const NavigationRegion&, const NavigationRegion&) = default;
};
struct NavigationRegions {
    ValueGrid<u32> labels; // 셀 → id. 0 = 통과할 수 없음
    std::vector<NavigationRegion> regions;
    [[nodiscard]] bool connected(GridCoord a, GridCoord b) const noexcept { return labels.at(a) != 0 && labels.at(a) == labels.at(b); }
};
[[nodiscard]] NavigationRegions findNavigationRegions(const NavigationGrid& grid);

// 동적 장애물의 월드 모양
struct ObstacleData {
    BlockerId id{};
    GridRegion cells{};
    std::array<WorldCoord, 4> corners{}; // 화면에서 시계 방향
    TerrainMask blocks{};
    u64 userData = 0;
};
// out 을 비우고 채운다
void collectObstacles(const SubGrid& grid, std::vector<ObstacleData>& out);

} // namespace tiloryta
