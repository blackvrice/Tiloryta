#include <algorithm>
#include <map>
#include <set>

#include <tiloryta/validation/Validation.hpp>

#include "core/Internal.hpp"

namespace tiloryta::inline TILORYTA_ABI_NAMESPACE {

std::string_view validationCodeName(ValidationCode code) noexcept {
    switch (code) {
    case ValidationCode::UnknownTileset: return "UnknownTileset";
    case ValidationCode::UnknownTile: return "UnknownTile";
    case ValidationCode::UndeclaredTileset: return "UndeclaredTileset";
    case ValidationCode::TilesetNameMismatch: return "TilesetNameMismatch";
    case ValidationCode::UnknownTerrain: return "UnknownTerrain";
    case ValidationCode::OverrideOnEmptyCell: return "OverrideOnEmptyCell";
    case ValidationCode::DuplicateLayerName: return "DuplicateLayerName";
    case ValidationCode::ObjectOutsideMap: return "ObjectOutsideMap";
    case ValidationCode::EmptyChunk: return "EmptyChunk";
    case ValidationCode::UnusedTileset: return "UnusedTileset";
    }
    return "Unknown";
}
std::string_view validationSeverityName(ValidationSeverity s) noexcept {
    return s == ValidationSeverity::Error ? "error" : s == ValidationSeverity::Warning ? "warning" : "info";
}
usize ValidationReport::count(ValidationSeverity s) const noexcept {
    return static_cast<usize>(std::count_if(issues.begin(), issues.end(), [&](const ValidationIssue& i) { return i.severity == s; }));
}

namespace {
class Checker {
public:
    Checker(const Tilemap& map, const TilesetRegistry* tilesets, const TerrainRegistry* terrains) : m_map(map), m_tilesets(tilesets), m_terrains(terrains) {}

    ValidationReport run() {
        std::set<u16> declared;
        for (const TilesetReference& r : m_map.tilesets()) {
            declared.insert(r.id.value);
            if (m_tilesets == nullptr) {
                continue;
            }
            const Tileset* t = m_tilesets->find(r.id);
            if (t == nullptr) {
                add(ValidationSeverity::Error, ValidationCode::UnknownTileset, "tileset '" + r.name + "' is not registered", {}, {}, r.id.value);
            } else if (t->name() != r.name) {
                add(ValidationSeverity::Warning, ValidationCode::TilesetNameMismatch,
                    "tileset " + std::to_string(r.id.value) + " is '" + t->name() + "', the map expects '" + r.name + "'", {}, {}, r.id.value);
            }
        }
        std::set<std::string_view> names;
        for (const Layer& l : m_map.layers()) {
            if (!names.insert(l.name()).second) {
                add(ValidationSeverity::Warning, ValidationCode::DuplicateLayerName, "layer name '" + l.name() + "' is used more than once", l.id(), {}, 0);
            }
            if (l.tiles() != nullptr) {
                tiles(l, declared);
            } else if (l.values() != nullptr) {
                l.values()->storage().forEachChunk([&](const PropertyChunk& k) { emptyChunk(l, k); });
            } else if (l.objects() != nullptr) {
                objects(l);
            }
        }
        for (const TilesetReference& r : m_map.tilesets()) {
            if (!m_used.contains(r.id.value)) {
                add(ValidationSeverity::Info, ValidationCode::UnusedTileset, "tileset '" + r.name + "' is not used by any tile", {}, {}, r.id.value);
            }
        }
        return std::move(m_report);
    }

private:
    // 같은 레이어 · 종류 · 대상은 하나로 센다
    void add(ValidationSeverity s, ValidationCode code, std::string message, LayerId layer, std::optional<TileCoord> at, u32 subject) {
        ++m_total;
        const auto [it, inserted] = m_index.emplace(std::tuple(layer.value, code, subject), m_report.issues.size());
        if (inserted) {
            m_report.issues.push_back({s, code, std::move(message), layer, at, 1});
        } else {
            ++m_report.issues[it->second].count;
        }
    }
    template <class K>
    void emptyChunk(const Layer& l, const K& k) {
        if (k.empty()) {
            add(ValidationSeverity::Info, ValidationCode::EmptyChunk, "chunk has no content", l.id(), k.origin(), 0);
        }
    }
    void terrain(const Layer& l, TerrainId t, TileCoord c) {
        if (m_terrains != nullptr && t.valid() && m_terrains->find(t) == nullptr) {
            add(ValidationSeverity::Error, ValidationCode::UnknownTerrain, "terrain " + std::to_string(t.value) + " is not registered", l.id(), c, t.value);
        }
    }
    void tile(const Layer& l, TileId id, TileCoord c, const std::set<u16>& declared) {
        const u16 set = id.tileset().value;
        m_used.insert(set);
        if (!declared.contains(set)) {
            add(ValidationSeverity::Warning, ValidationCode::UndeclaredTileset, "tileset " + std::to_string(set) + " is not listed in the map", l.id(), c, set);
        }
        if (m_tilesets == nullptr) {
            return;
        }
        const TileDefinition* d = m_tilesets->find(id);
        if (d != nullptr) {
            terrain(l, d->properties.terrain, c);
        } else if (m_tilesets->find(id.tileset()) == nullptr) {
            add(ValidationSeverity::Error, ValidationCode::UnknownTileset, "tileset " + std::to_string(set) + " is not registered", l.id(), c, set);
        } else {
            add(ValidationSeverity::Error, ValidationCode::UnknownTile,
                "tile " + std::to_string(id.local()) + " does not exist in tileset " + std::to_string(set), l.id(), c, id.value);
        }
    }
    void tiles(const Layer& l, const std::set<u16>& declared) {
        const ChunkStorage& s = l.tiles()->storage();
        TileId good{}; // 문제없던 마지막 타일은 다시 보지 않는다
        s.forEachChunk([&](const TileChunk& k) {
            emptyChunk(l, k);
            s.forEachCell(k.region(), [&](TileCoord c, const TileInstance& t) {
                if (t.id == good) {
                    return;
                }
                const u64 before = m_total;
                tile(l, t.id, c, declared);
                if (m_total == before) {
                    good = t.id;
                }
            });
            for (const auto& e : k.overrides()) {
                const TileCoord o = k.origin();
                const TileCoord c{o.x + static_cast<i32>(e.index % k.size()), o.y + static_cast<i32>(e.index / k.size())};
                if (e.value.terrain) {
                    terrain(l, *e.value.terrain, c);
                }
                if (k.cells()[e.index].isEmpty()) {
                    add(ValidationSeverity::Warning, ValidationCode::OverrideOnEmptyCell, "cell properties are set where there is no tile", l.id(), c, 0);
                }
            }
        });
    }
    void objects(const Layer& l) {
        const CoordinateConverter conv = m_map.converter();
        for (const MapObject& o : l.objects()->objects()) {
            const auto at = conv.worldToTile(o.position);
            if (!at || (m_map.bounds().region && !m_map.bounds().region->expanded(1).contains(*at))) {
                add(ValidationSeverity::Warning, ValidationCode::ObjectOutsideMap, "object " + std::to_string(o.id.value) + " is outside the map", l.id(), at, o.id.value);
            }
            if (o.shape == MapObjectShape::Tile && !o.tile.isEmpty()) {
                std::set<u16> all{o.tile.id.tileset().value};
                for (const TilesetReference& r : m_map.tilesets()) {
                    all.insert(r.id.value);
                }
                tile(l, o.tile.id, at.value_or(TileCoord{}), all);
            }
        }
    }

    const Tilemap& m_map;
    const TilesetRegistry* m_tilesets;
    const TerrainRegistry* m_terrains;
    ValidationReport m_report;
    std::map<std::tuple<u32, ValidationCode, u32>, usize> m_index;
    std::set<u16> m_used;
    u64 m_total = 0;
};
} // namespace

Result<ValidationReport> validateMap(const Tilemap& map, const TilesetRegistry* tilesets, const TerrainRegistry* terrains) {
    return detail::guarded([&]() -> Result<ValidationReport> { return Checker(map, tilesets, terrains).run(); });
}

} // namespace tiloryta
