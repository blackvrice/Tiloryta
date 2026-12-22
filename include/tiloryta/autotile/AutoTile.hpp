#pragma once
// Auto-Tiling: 이웃의 지형에 따라 타일을 고른다. docs/AUTO_TILING.md
//
// - 셀이 어느 묶음에 속하는지는 타일의 "지형" 으로 정한다 (TileProperties::terrain, 셀 Override 가 먼저).
// - 규칙이 고르는 타일은 모두 같은 지형이어야 한다 → 결과를 써도 이웃의 판정이 바뀌지 않으므로 한 번만 계산하면 되고,
//   계산 순서 · 청크 경계와 관계없이 같은 결과가 나온다.
// - 대각선은 그 양옆의 변이 모두 이어져 있을 때만 이어진 것으로 본다.
// - 셀 하나의 변경은 자신과 8 이웃에만 영향을 준다.
// - Hexagonal 은 지원하지 않는다 (0.1.0).

#include <tiloryta/map/Tilemap.hpp>

namespace tiloryta::inline TILORYTA_ABI_NAMESPACE {

// 이웃 비트. 앞의 넷만 쓰면 0 ~ 15 (16종 패턴)
using NeighborMask = u8;
namespace neighbor {
inline constexpr NeighborMask N = 1, E = 2, S = 4, W = 8, NE = 16, SE = 32, SW = 64, NW = 128;
inline constexpr NeighborMask Edges = N | E | S | W;
} // namespace neighbor

// 양옆의 변이 모두 있지 않은 대각선을 지운다. 결과는 정확히 47가지
[[nodiscard]] constexpr NeighborMask reduceCorners(NeighborMask m) noexcept {
    using namespace neighbor;
    const auto keep = [m](NeighborMask corner, NeighborMask edges) { return (m & edges) == edges ? static_cast<u32>(m & corner) : 0u; };
    return static_cast<NeighborMask>((m & Edges) | keep(NE, N | E) | keep(SE, S | E) | keep(SW, S | W) | keep(NW, N | W));
}
inline constexpr u32 kBlobPatternCount = 47;
// 줄인 마스크를 작은 값부터 센 번호 (0 ~ 46) 와 그 반대
[[nodiscard]] u32 blobIndex(NeighborMask mask) noexcept;
[[nodiscard]] NeighborMask blobMask(u32 index) noexcept; // index < 47

enum class NeighborMode : u8 {
    Edges = 0,           // 4방향
    EdgesAndCorners = 1, // 8방향 (reduceCorners 적용)
};

struct AutoTileVariant {
    TileInstance tile{}; // id 와 transform 을 쓴다. height · flags 는 셀의 값을 남긴다
    u32 weight = 1;
    friend bool operator==(const AutoTileVariant&, const AutoTileVariant&) = default;
};

// required 의 이웃은 모두 이어지고 forbidden 의 이웃은 모두 끊겨 있으면 맞는다
struct AutoTileRule {
    NeighborMask required = 0;
    NeighborMask forbidden = 0;
    i32 priority = 0; // 큰 것이 먼저. 같으면 조건이 많은 것, 그다음 앞의 것
    std::vector<AutoTileVariant> variants;
    [[nodiscard]] static AutoTileRule exact(NeighborMask mask, NeighborMode mode, std::vector<AutoTileVariant> variants);
    friend bool operator==(const AutoTileRule&, const AutoTileRule&) = default;
};

// 이웃에 특정 지형이 있을 때만 쓰는 규칙 (풀 ↔ 모래의 경계와 풀 ↔ 물의 경계를 다르게 그린다)
struct TerrainTransition {
    TerrainId to{};
    i32 priority = 0; // 여러 지형과 맞닿으면 큰 것
    std::vector<AutoTileRule> rules;
    friend bool operator==(const TerrainTransition&, const TerrainTransition&) = default;
};

struct AutoTileRuleSet {
    std::string name;
    TerrainId terrain{};                    // 이 지형의 타일에 적용한다
    std::vector<TerrainId> connects;        // 같은 지형처럼 이어지는 다른 지형 (길 ↔ 다리)
    NeighborMode mode = NeighborMode::EdgesAndCorners;
    bool connectsOutside = true;            // 유한 맵의 밖을 이어진 것으로 본다
    std::vector<AutoTileRule> rules;        // 맞는 것이 없으면 타일을 그대로 둔다
    std::vector<TerrainTransition> transitions; // rules 보다 먼저 본다. 맞는 것이 없으면 rules

    // tiles[마스크] (N=1, E=2, S=4, W=8). 16개가 아니면 InvalidArgument
    [[nodiscard]] static Result<AutoTileRuleSet> edge16(std::string name, TerrainId terrain, std::span<const TileInstance> tiles);
    // tiles[blobIndex]. 47개가 아니면 InvalidArgument
    [[nodiscard]] static Result<AutoTileRuleSet> blob47(std::string name, TerrainId terrain, std::span<const TileInstance> tiles);
    // 변형이 없거나 weight 합이 0 이거나, 조건이 서로 어긋나거나, 고르는 타일의 지형이 다르면 ValidationFailed
    [[nodiscard]] Result<void> validate(const TilesetRegistry& tilesets) const;
    friend bool operator==(const AutoTileRuleSet&, const AutoTileRuleSet&) = default;
};

class AutoTileResolver {
public:
    // 지형마다 RuleSet 하나. tilesets 는 resolver 보다 오래 살아야 한다
    [[nodiscard]] static Result<AutoTileResolver> create(std::vector<AutoTileRuleSet> ruleSets, const TilesetRegistry& tilesets, u64 seed = 0);

    [[nodiscard]] std::span<const AutoTileRuleSet> ruleSets() const noexcept { return m_sets; }
    [[nodiscard]] u64 seed() const noexcept { return m_seed; }
    // 바뀐 영역 때문에 다시 계산해야 하는 영역
    [[nodiscard]] static TileRegion affected(const TileRegion& changed) noexcept { return changed.expanded(1); }

    // 이웃 마스크. 그 지형의 RuleSet 이 없으면 0
    [[nodiscard]] NeighborMask maskAt(const Tilemap& map, LayerId layer, TileCoord c) const noexcept;
    // 달라져야 하는 셀을 out 에 덧붙인다. 맵은 바꾸지 않는다
    Result<void> resolve(const Tilemap& map, LayerId layer, const TileRegion& region, std::vector<TileWrite>& out) const;
    // resolve 하고 쓴다. 바뀐 셀 수
    Result<u64> apply(Tilemap& map, LayerId layer, const TileRegion& region) const;

private:
    AutoTileResolver() = default;
    [[nodiscard]] const AutoTileRuleSet* setFor(TerrainId t) const noexcept {
        const u32 slot = t.value < m_slots.size() ? m_slots[t.value] : 0;
        return slot == 0 ? nullptr : &m_sets[slot - 1];
    }
    std::vector<AutoTileRuleSet> m_sets; // 규칙은 적용 순서로 정렬돼 있다
    std::vector<u32> m_slots;            // TerrainId → m_sets 의 위치 + 1
    const TilesetRegistry* m_tilesets = nullptr;
    u64 m_seed = 0;
};

} // namespace tiloryta
