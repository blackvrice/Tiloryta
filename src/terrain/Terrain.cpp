#include <algorithm>

#include <tiloryta/terrain/Terrain.hpp>

#include "core/Internal.hpp"

namespace tiloryta::inline TILORYTA_ABI_NAMESPACE {

Result<MovementTypeId> TerrainRegistry::addMovementType(std::string_view name) {
    return detail::guarded([&]() -> Result<MovementTypeId> {
        if (name.empty()) {
            return makeError(ErrorCode::InvalidArgument, "movement type name is empty");
        }
        if (findMovementType(name)) {
            return makeError(ErrorCode::AlreadyExists, "movement type already exists", std::string(name));
        }
        if (m_movementTypes.size() >= kMaxMovementTypes) {
            return makeError(ErrorCode::OutOfRange, "at most 31 movement types are supported", std::string(name));
        }
        m_movementTypes.emplace_back(name);
        return MovementTypeId{static_cast<u8>(m_movementTypes.size() - 1)};
    });
}

std::optional<MovementTypeId> TerrainRegistry::findMovementType(std::string_view name) const noexcept {
    for (usize i = 0; i < m_movementTypes.size(); ++i) {
        if (m_movementTypes[i] == name) {
            return MovementTypeId{static_cast<u8>(i)};
        }
    }
    return std::nullopt;
}

Result<void> TerrainRegistry::check(const TerrainDefinition& d, bool replacing) const {
    if (d.name.empty()) {
        return makeError(ErrorCode::InvalidArgument, "terrain name is empty");
    }
    if (d.properties.cost.base == 0) {
        return makeError(ErrorCode::InvalidArgument, "terrain cost must be at least 1 (use passable to block movement)", d.name);
    }
    if ((d.properties.passable.bits & ~TerrainMask::all().bits) != 0) {
        return makeError(ErrorCode::InvalidArgument, "terrain mask uses an unsupported movement type", d.name);
    }
    if (const TerrainDefinition* same = find(d.name); same != nullptr && !(replacing && same->id == d.id)) {
        return makeError(ErrorCode::AlreadyExists, "terrain name already exists", d.name);
    }
    if (d.id.valid() && (find(d.id) != nullptr) != replacing) {
        return replacing ? makeError(ErrorCode::NotFound, "terrain id does not exist", d.name)
                         : makeError(ErrorCode::AlreadyExists, "terrain id already exists: " + std::to_string(d.id.value), d.name);
    }
    return {};
}

void TerrainRegistry::reindex() {
    std::fill(m_slots.begin(), m_slots.end(), 0u);
    for (usize i = 0; i < m_definitions.size(); ++i) {
        m_slots[m_definitions[i].id.value] = static_cast<u32>(i + 1);
    }
}

Result<TerrainId> TerrainRegistry::add(TerrainDefinition definition) {
    return detail::guarded([&]() -> Result<TerrainId> {
        if (auto r = check(definition, false); !r) {
            return r.failure();
        }
        if (!definition.id.valid()) {
            u32 next = 1;
            for (const TerrainDefinition& d : m_definitions) {
                if (d.id.value != next) {
                    break;
                }
                ++next;
            }
            if (next > 0xFFFF) {
                return makeError(ErrorCode::OutOfRange, "no free terrain id", definition.name);
            }
            definition.id.value = static_cast<u16>(next);
        }
        const TerrainId id = definition.id;
        if (m_slots.size() <= id.value) {
            m_slots.resize(usize{id.value} + 1, 0u);
        }
        const auto at = std::lower_bound(m_definitions.begin(), m_definitions.end(), id,
                                         [](const TerrainDefinition& d, TerrainId v) { return d.id < v; });
        m_definitions.insert(at, std::move(definition));
        reindex();
        return id;
    });
}

Result<void> TerrainRegistry::replace(TerrainDefinition definition) {
    if (!definition.id.valid()) {
        return makeError(ErrorCode::InvalidArgument, "terrain id is empty", definition.name);
    }
    if (auto r = check(definition, true); !r) {
        return r;
    }
    m_definitions[m_slots[definition.id.value] - 1] = std::move(definition);
    return {};
}

Result<void> TerrainRegistry::remove(TerrainId id) {
    if (find(id) == nullptr) {
        return makeError(ErrorCode::NotFound, "terrain id does not exist: " + std::to_string(id.value));
    }
    m_definitions.erase(m_definitions.begin() + static_cast<std::ptrdiff_t>(m_slots[id.value] - 1));
    reindex();
    return {};
}

const TerrainDefinition* TerrainRegistry::find(std::string_view name) const noexcept {
    for (const TerrainDefinition& d : m_definitions) {
        if (d.name == name) {
            return &d;
        }
    }
    return nullptr;
}

} // namespace tiloryta
