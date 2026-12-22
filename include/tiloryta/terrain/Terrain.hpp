#pragma once
// 지형 정의와 이동 유형. docs/TERRAIN_SYSTEM.md
//
// 지형 · 이동 유형의 이름과 개수는 모두 사용자가 정한다 — SDK 는 "Grass" 나 "Ground" 를 모른다.
// 경로 탐색은 하지 않는다 (Navoryta 의 일).

#include <array>
#include <span>

#include <tiloryta/core/Properties.hpp>

namespace tiloryta::inline TILORYTA_ABI_NAMESPACE {

// 0 = 지형 없음
struct TerrainId {
    u16 value = 0;
    [[nodiscard]] constexpr bool valid() const noexcept { return value != 0; }
    friend constexpr auto operator<=>(const TerrainId&, const TerrainId&) noexcept = default;
};

// 이동 유형 번호 (0 ~ kMaxMovementTypes - 1). TerrainRegistry::addMovementType 이 등록 순서대로 준다
struct MovementTypeId {
    u8 value = 0;
    friend constexpr auto operator<=>(const MovementTypeId&, const MovementTypeId&) noexcept = default;
};
inline constexpr u32 kMaxMovementTypes = 31;

// 이동 유형의 집합
struct TerrainMask {
    u32 bits = 0;
    [[nodiscard]] static constexpr TerrainMask none() noexcept { return {}; }
    [[nodiscard]] static constexpr TerrainMask all() noexcept { return {(1u << kMaxMovementTypes) - 1}; }
    [[nodiscard]] static constexpr TerrainMask of(MovementTypeId t) noexcept {
        return {t.value < kMaxMovementTypes ? 1u << t.value : 0u};
    }
    [[nodiscard]] constexpr bool has(MovementTypeId t) const noexcept { return (bits & of(t).bits) != 0; }
    friend constexpr TerrainMask operator|(TerrainMask a, TerrainMask b) noexcept { return {a.bits | b.bits}; }
    friend constexpr TerrainMask operator&(TerrainMask a, TerrainMask b) noexcept { return {a.bits & b.bits}; }
    friend constexpr bool operator==(const TerrainMask&, const TerrainMask&) noexcept = default;
};

// 이동 비용. base 는 모든 이동 유형의 기본값, overrides 는 유형별 값 (0 = base 를 쓴다)
struct TerrainCost {
    u16 base = 1;
    std::array<u16, kMaxMovementTypes> overrides{};
    [[nodiscard]] constexpr u16 of(MovementTypeId t) const noexcept {
        return t.value < kMaxMovementTypes && overrides[t.value] != 0 ? overrides[t.value] : base;
    }
    friend constexpr bool operator==(const TerrainCost&, const TerrainCost&) noexcept = default;
};

struct TerrainProperties {
    TerrainMask passable = TerrainMask::all(); // 통과할 수 있는 이동 유형
    TerrainCost cost{};
    bool buildable = true;
    bool blocksVision = false;
    bool blocksProjectiles = false;
    i16 height = 0;
    Properties custom{};

    // 0 = 통과할 수 없음
    [[nodiscard]] constexpr u16 movementCost(MovementTypeId t) const noexcept { return passable.has(t) ? cost.of(t) : u16{0}; }
    friend bool operator==(const TerrainProperties&, const TerrainProperties&) = default;
};

struct TerrainDefinition {
    TerrainId id{};
    std::string name;
    TerrainProperties properties{};
    friend bool operator==(const TerrainDefinition&, const TerrainDefinition&) = default;
};

class TerrainRegistry {
public:
    // 이름은 비어 있으면 안 되고 하나뿐이어야 한다. base 비용 0 은 InvalidArgument (못 지나가면 passable 을 쓴다)
    Result<MovementTypeId> addMovementType(std::string_view name);
    [[nodiscard]] std::optional<MovementTypeId> findMovementType(std::string_view name) const noexcept;
    [[nodiscard]] std::span<const std::string> movementTypes() const noexcept { return m_movementTypes; }

    // id 가 0 이면 비어 있는 가장 작은 id 를 준다
    Result<TerrainId> add(TerrainDefinition definition);
    // 같은 id 의 정의를 바꾼다
    Result<void> replace(TerrainDefinition definition);
    Result<void> remove(TerrainId id);

    [[nodiscard]] const TerrainDefinition* find(TerrainId id) const noexcept {
        const u32 slot = id.value < m_slots.size() ? m_slots[id.value] : 0;
        return slot == 0 ? nullptr : &m_definitions[slot - 1];
    }
    [[nodiscard]] const TerrainDefinition* find(std::string_view name) const noexcept;
    [[nodiscard]] std::span<const TerrainDefinition> definitions() const noexcept { return m_definitions; } // id 순
    // 0 = 통과할 수 없음 (없는 지형 포함)
    [[nodiscard]] u16 movementCost(TerrainId id, MovementTypeId type) const noexcept {
        const TerrainDefinition* d = find(id);
        return d == nullptr ? u16{0} : d->properties.movementCost(type);
    }
    friend bool operator==(const TerrainRegistry& a, const TerrainRegistry& b) {
        return a.m_movementTypes == b.m_movementTypes && a.m_definitions == b.m_definitions;
    }

private:
    Result<void> check(const TerrainDefinition& d, bool replacing) const;
    void reindex();
    std::vector<std::string> m_movementTypes;
    std::vector<TerrainDefinition> m_definitions; // id 순
    std::vector<u32> m_slots;                     // id → m_definitions 의 위치 + 1
};

} // namespace tiloryta
