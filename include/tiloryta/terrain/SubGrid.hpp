#pragma once
// 타일보다 잘게 나눈 이동 · 건설 Grid. docs/TERRAIN_SYSTEM.md, docs/RTS_INTEGRATION.md
//
//   그래픽 타일 32×32, 이동 셀 8×8 픽셀 → subdivisions = 4 (타일 하나에 4×4 셀)
//
// - 고정 정보 (지형 · 비용 · 높이 · 막힘 · 건설) 와 동적 점유 (장애물) 를 따로 저장한다. 장애물을 지우면 고정 정보가 그대로
//   드러나고, 겹친 다른 장애물의 점유는 남는다.
// - 고정 정보는 만들 때 맵에서 복사한다. 맵을 고치면 refresh(영역) 을 부른다. 장애물은 그대로 남는다.
// - 셀 좌표 = 타일 좌표 × subdivisions + 타일 안의 위치. 음수도 된다. Hexagonal 은 subdivisions 1 만 된다.

#include <tiloryta/coordinate/BitGrid.hpp>
#include <tiloryta/query/MapQuery.hpp>

namespace tiloryta::inline TILORYTA_ABI_NAMESPACE {

using WalkabilityMask = BitGrid;
using BuildabilityMask = BitGrid;
using OccupancyMask = BitGrid;

// 영역에 붙은 연속 배열 (행 우선)
template <class T>
struct ValueGrid {
    GridRegion region{};
    std::vector<T> values;
    [[nodiscard]] T at(GridCoord c, T outside = {}) const noexcept {
        return region.contains(c.x, c.y) ? values[static_cast<usize>(c.y - region.y) * region.width + static_cast<usize>(c.x - region.x)] : outside;
    }
    friend bool operator==(const ValueGrid&, const ValueGrid&) = default;
};
using MovementCostGrid = ValueGrid<u16>; // 0 = 통과할 수 없음
using HeightGrid = ValueGrid<i16>;
using ClearanceGrid = ValueGrid<u16>;    // 그 셀을 왼쪽 위로 하는 가장 큰 빈 정사각형의 한 변

struct BlockerId {
    u32 index = 0xFFFF'FFFFu;
    u32 generation = 0;
    friend constexpr bool operator==(const BlockerId&, const BlockerId&) noexcept = default;
};
struct DynamicBlocker {
    GridRegion region{};
    TerrainMask blocks = TerrainMask::all(); // 막는 이동 유형 (예: 건물은 공중 유닛을 막지 않는다)
    bool blocksBuilding = true;
    u64 userData = 0;
    friend bool operator==(const DynamicBlocker&, const DynamicBlocker&) = default;
};

enum class PlacementStatus : u8 { Ok = 0, OutOfBounds = 1, NotBuildable = 2, Occupied = 3, HeightDifference = 4 };
struct PlacementResult {
    PlacementStatus status = PlacementStatus::Ok;
    GridCoord cell{}; // 처음 걸린 셀 (행 우선)
    explicit operator bool() const noexcept { return status == PlacementStatus::Ok; }
};
struct PlacementRules {
    std::optional<u16> maxHeightDifference; // 없으면 보지 않는다. 0 이면 평평해야 한다
};

struct SubGridDescriptor {
    std::optional<TileRegion> region; // 없으면 맵 전체 (무한 맵은 반드시 정해야 한다)
    u32 subdivisions = 4;             // 타일 한 변의 셀 수 (1 ~ 64)
    u64 maxCells = u64{1} << 26;      // 넘으면 OutOfRange. 셀마다 14바이트
};

class SubGrid {
public:
    [[nodiscard]] static Result<SubGrid> create(const MapQuery& query, const SubGridDescriptor& descriptor = {});

    [[nodiscard]] u32 subdivisions() const noexcept { return m_div; }
    [[nodiscard]] const TileRegion& tileRegion() const noexcept { return m_tiles; }
    [[nodiscard]] const GridRegion& region() const noexcept { return m_cells; }
    [[nodiscard]] const GridLayout& layout() const noexcept { return m_layout; }

    // --- 좌표 ---
    [[nodiscard]] GridRegion tilesToCells(const TileRegion& tiles) const noexcept;
    [[nodiscard]] TileCoord cellToTile(GridCoord c) const noexcept {
        return {static_cast<i32>(floorDiv(c.x, m_div)), static_cast<i32>(floorDiv(c.y, m_div))};
    }
    [[nodiscard]] std::optional<GridCoord> worldToCell(WorldCoord p) const noexcept;
    [[nodiscard]] WorldCoord cellCenter(GridCoord c) const noexcept;

    // --- 고정 정보 ---
    // 맵이 바뀐 영역을 다시 읽는다. 직접 칠한 값은 사라진다. query 는 만들 때와 같은 맵 · 옵션이어야 한다
    Result<void> refresh(const MapQuery& query, const TileRegion& tiles);
    // 타일보다 잘게 칠한다 (절벽 가장자리 등). 영역으로 자른다
    void setSolid(const GridRegion& cells, bool solid);
    void setBuildable(const GridRegion& cells, bool buildable);
    void setTerrain(const GridRegion& cells, TerrainId terrain, u16 movementCost = 0);
    void setHeight(const GridRegion& cells, i16 height);

    [[nodiscard]] TerrainId terrain(GridCoord c) const noexcept;
    [[nodiscard]] i16 height(GridCoord c) const noexcept;
    // 장애물을 뺀 고정 비용. 0 = 통과할 수 없음 (영역 밖 포함)
    [[nodiscard]] u16 staticCost(GridCoord c, MovementTypeId type) const noexcept {
        return m_cells.contains(c.x, c.y) ? costAt(index(c), type) : u16{0};
    }

    // --- 동적 장애물 ---
    // 영역 밖으로 나가면 OutOfRange
    Result<BlockerId> addBlocker(const DynamicBlocker& blocker);
    Result<void> removeBlocker(BlockerId id);
    // 새 자리가 잘못됐으면 옛 자리에 그대로 둔다
    Result<void> moveBlocker(BlockerId id, const GridRegion& region);
    [[nodiscard]] const DynamicBlocker* blocker(BlockerId id) const noexcept;
    [[nodiscard]] usize blockerCount() const noexcept { return m_blockerCount; }
    // fn(BlockerId, const DynamicBlocker&), 등록 자리 순
    template <class F>
    void forEachBlocker(F&& fn) const {
        for (u32 i = 0; i < m_blockers.size(); ++i) {
            if (m_blockers[i].used) {
                fn(BlockerId{i, m_blockers[i].generation}, m_blockers[i].blocker);
            }
        }
    }

    // --- 조회 (고정 + 동적) ---
    [[nodiscard]] u16 movementCost(GridCoord c, MovementTypeId type) const noexcept {
        if (!m_cells.contains(c.x, c.y)) {
            return 0;
        }
        const usize i = index(c);
        return (m_blocked[i] & TerrainMask::of(type).bits) != 0 ? u16{0} : costAt(i, type);
    }
    [[nodiscard]] bool isWalkable(GridCoord c, MovementTypeId type) const noexcept { return movementCost(c, type) != 0; }
    [[nodiscard]] bool isOccupied(GridCoord c) const noexcept { return occupancy(c) != 0; }
    [[nodiscard]] u16 occupancy(GridCoord c) const noexcept { return m_cells.contains(c.x, c.y) ? m_count[index(c)] : u16{0}; } // 겹친 장애물 수
    [[nodiscard]] bool isTileOccupied(TileCoord c) const noexcept; // 셀 하나라도
    [[nodiscard]] bool isBuildable(GridCoord c) const noexcept;    // 고정 정보와 장애물 모두
    // 왼쪽 위가 c 인 width × height 유닛이 설 수 있는가
    [[nodiscard]] bool canFit(GridCoord c, u32 width, u32 height, MovementTypeId type) const noexcept;
    [[nodiscard]] PlacementResult canPlace(const GridRegion& footprint, const PlacementRules& rules = {}) const noexcept;

    // --- 한꺼번에 꺼내기 ---
    [[nodiscard]] WalkabilityMask walkability(MovementTypeId type) const;
    [[nodiscard]] BuildabilityMask buildability() const;
    [[nodiscard]] OccupancyMask occupancyMask() const;
    [[nodiscard]] MovementCostGrid movementCosts(MovementTypeId type) const;
    [[nodiscard]] HeightGrid heights() const;
    [[nodiscard]] ClearanceGrid clearance(MovementTypeId type) const;

    // --- 변경 추적 ---
    [[nodiscard]] u64 revision() const noexcept { return m_revision; }
    // 마지막 clearDirty 뒤에 바뀐 셀을 모두 담는 영역
    [[nodiscard]] const GridRegion& dirtyRegion() const noexcept { return m_dirty; }
    void clearDirty() noexcept { m_dirty = {}; }
    [[nodiscard]] usize memoryBytes() const noexcept;

private:
    struct Cell {
        u16 terrain = 0;
        u16 cost = 0; // 0 = 지형의 비용
        i16 height = 0;
        u8 flags = 0;
    };
    static constexpr u8 kSolid = 1;
    static constexpr u8 kBuildable = 2;
    static constexpr u32 kBuildingBit = 1u << kMaxMovementTypes;
    struct TerrainRule {
        TerrainMask passable{};
        TerrainCost cost{};
    };
    struct BlockerSlot {
        DynamicBlocker blocker{};
        u32 generation = 0;
        bool used = false;
    };
    SubGrid() = default;
    [[nodiscard]] usize index(GridCoord c) const noexcept {
        return static_cast<usize>(c.y - m_cells.y) * m_cells.width + static_cast<usize>(c.x - m_cells.x);
    }
    [[nodiscard]] u16 costAt(usize i, MovementTypeId type) const noexcept {
        const Cell& c = m_static[i];
        if ((c.flags & kSolid) != 0) {
            return 0;
        }
        if (c.terrain == 0) {
            return c.cost != 0 ? c.cost : u16{1};
        }
        const TerrainRule& r = c.terrain < m_rules.size() ? m_rules[c.terrain] : m_unknown;
        return !r.passable.has(type) ? u16{0} : c.cost != 0 ? c.cost : r.cost.of(type);
    }
    template <class F>
    void editStatic(const GridRegion& cells, F&& fn);
    void copyRules(const TerrainRegistry& terrains);
    void readTile(const MapQuery& query, TileCoord t);
    void markDirty(const GridRegion& r) noexcept;
    void applyBlocker(const DynamicBlocker& b) noexcept;
    void withdrawBlocker(u32 slot) noexcept;
    [[nodiscard]] bool canCount(const GridRegion& r) const noexcept;

    TileRegion m_tiles{};
    GridRegion m_cells{};
    u32 m_div = 1;
    GridLayout m_layout{};
    std::vector<Cell> m_static;
    std::vector<TerrainRule> m_rules; // TerrainId 로 찾는다
    TerrainRule m_unknown{};          // 등록되지 않은 지형은 아무도 지나가지 못한다
    std::vector<u16> m_count;         // 셀에 겹친 장애물 수
    std::vector<u32> m_blocked;       // 막힌 이동 유형 + kBuildingBit
    std::vector<BlockerSlot> m_blockers;
    std::vector<u32> m_freeBlockers;
    usize m_blockerCount = 0;
    GridRegion m_dirty{};
    u64 m_revision = 0;
};

} // namespace tiloryta
