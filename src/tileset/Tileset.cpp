#include <algorithm>
#include <map>

#include <tiloryta/tileset/Tileset.hpp>

#include "core/Internal.hpp"

namespace tiloryta::inline TILORYTA_ABI_NAMESPACE {
namespace {
auto tileAt(auto& tiles, u32 local) {
    return std::lower_bound(tiles.begin(), tiles.end(), local, [](const TileDefinition& t, u32 l) { return t.id.local() < l; });
}
} // namespace

const TileDefinition* Tileset::find(u32 local) const noexcept {
    if (!m_dense.empty()) {
        const u32 slot = local < m_dense.size() ? m_dense[local] : 0;
        return slot == 0 ? nullptr : &m_tiles[slot - 1];
    }
    const auto it = tileAt(m_tiles, local);
    return it != m_tiles.end() && it->id.local() == local ? &*it : nullptr;
}

const TileDefinition* Tileset::find(std::string_view name) const noexcept {
    if (name.empty()) {
        return nullptr;
    }
    const auto it = std::find_if(m_tiles.begin(), m_tiles.end(), [&](const TileDefinition& t) { return t.metadata.name == name; });
    return it == m_tiles.end() ? nullptr : &*it;
}

UvRect Tileset::uv(const SpriteRef& s) const noexcept {
    if (s.texture >= m_textures.size() || m_textures[s.texture].size.empty()) {
        return {};
    }
    const f32 w = static_cast<f32>(m_textures[s.texture].size.width);
    const f32 h = static_cast<f32>(m_textures[s.texture].size.height);
    return {static_cast<f32>(s.rect.x) / w, static_cast<f32>(s.rect.y) / h, static_cast<f32>(s.rect.x + s.rect.width) / w,
            static_cast<f32>(s.rect.y + s.rect.height) / h};
}

std::vector<std::string> Tileset::categories() const {
    std::vector<std::string> out;
    for (const TileDefinition& t : m_tiles) {
        if (!t.metadata.category.empty() && std::find(out.begin(), out.end(), t.metadata.category) == out.end()) {
            out.push_back(t.metadata.category);
        }
    }
    return out;
}

Result<u32> TilesetBuilder::add(const SpriteRef& sprite, TileDescriptor tile, std::optional<u32> local) {
    const u32 id = local.value_or(m_tiles.empty() ? 0u : m_tiles.back().id.local() + 1);
    if (id > TileId::kMaxLocal) {
        return makeError(ErrorCode::OutOfRange, "tile number is too large: " + std::to_string(id), m_desc.name);
    }
    const auto at = tileAt(m_tiles, id);
    if (at != m_tiles.end() && at->id.local() == id) {
        return makeError(ErrorCode::AlreadyExists, "tile number already exists: " + std::to_string(id), m_desc.name);
    }
    TileDefinition d;
    d.id = TileId{id}; // build() 가 타일셋 번호를 붙인다
    d.metadata = std::move(tile.metadata);
    d.sprite = sprite;
    d.size = {sprite.rect.width, sprite.rect.height};
    d.properties = std::move(tile.properties);
    d.animation = std::move(tile.animation);
    m_tiles.insert(at, std::move(d));
    return id;
}

Result<u32> TilesetBuilder::setGridTexture(TextureRef texture) {
    return detail::guarded([&]() -> Result<u32> {
        if (m_desc.kind != TilesetKind::Grid || !m_textures.empty()) {
            return makeError(ErrorCode::InvalidArgument, "a grid tileset takes exactly one texture", m_desc.name);
        }
        const SizeU t = m_desc.tileSize;
        if (t.empty()) {
            return makeError(ErrorCode::InvalidArgument, "tile size must not be zero", m_desc.name);
        }
        const auto count = [&](u32 image, u32 tile) -> u64 { // margin + n·tile + (n-1)·spacing + margin ≤ image
            const u64 usable = u64{image} + m_desc.spacing;
            const u64 used = u64{m_desc.margin} * 2;
            return usable < used ? 0 : (usable - used) / (u64{tile} + m_desc.spacing);
        };
        const u64 columns = count(texture.size.width, t.width);
        const u64 rows = count(texture.size.height, t.height);
        if (columns == 0 || rows == 0) {
            return makeError(ErrorCode::InvalidArgument, "the image is smaller than one tile", m_desc.name);
        }
        if (columns > TileId::kMaxLocal || rows > TileId::kMaxLocal || columns * rows > u64{TileId::kMaxLocal} + 1) {
            return makeError(ErrorCode::OutOfRange, "the image has too many tiles", m_desc.name);
        }
        m_textures.push_back(std::move(texture));
        m_tiles.reserve(columns * rows);
        for (u32 i = 0; i < columns * rows; ++i) {
            const u32 x = m_desc.margin + (i % static_cast<u32>(columns)) * (t.width + m_desc.spacing);
            const u32 y = m_desc.margin + (i / static_cast<u32>(columns)) * (t.height + m_desc.spacing);
            if (auto r = add({0, {x, y, t.width, t.height}, 0}, {}, i); !r) {
                return r;
            }
        }
        return static_cast<u32>(columns * rows);
    });
}

Result<u32> TilesetBuilder::addTexture(TextureRef texture) {
    if (m_desc.kind == TilesetKind::Grid) {
        return makeError(ErrorCode::InvalidArgument, "use setGridTexture for a grid tileset", m_desc.name);
    }
    m_textures.push_back(std::move(texture));
    return static_cast<u32>(m_textures.size() - 1);
}

Result<u32> TilesetBuilder::addImageTile(TextureRef texture, TileDescriptor tile, std::optional<u32> local) {
    if (m_desc.kind != TilesetKind::Images) {
        return makeError(ErrorCode::InvalidArgument, "the tileset is not an image collection", m_desc.name);
    }
    const SizeU size = texture.size;
    auto r = add({static_cast<u32>(m_textures.size()), {0, 0, size.width, size.height}, 0}, std::move(tile), local);
    if (r) {
        m_textures.push_back(std::move(texture));
    }
    return r;
}

Result<u32> TilesetBuilder::addAtlasTile(const SpriteRef& sprite, TileDescriptor tile, std::optional<u32> local) {
    if (m_desc.kind != TilesetKind::Atlas) {
        return makeError(ErrorCode::InvalidArgument, "the tileset is not an atlas", m_desc.name);
    }
    return add(sprite, std::move(tile), local);
}

Result<void> TilesetBuilder::describeTile(u32 local, TileDescriptor tile) {
    const auto it = tileAt(m_tiles, local);
    if (it == m_tiles.end() || it->id.local() != local) {
        return makeError(ErrorCode::NotFound, "tile number does not exist: " + std::to_string(local), m_desc.name);
    }
    it->metadata = std::move(tile.metadata);
    it->properties = std::move(tile.properties);
    it->animation = std::move(tile.animation);
    return {};
}

Result<void> TilesetBuilder::restore(std::vector<TextureRef> textures, std::vector<TileDefinition> tiles) {
    if (m_desc.kind == TilesetKind::Grid) {
        return makeError(ErrorCode::InvalidArgument, "use setGridTexture for a grid tileset", m_desc.name);
    }
    for (usize i = 0; i < tiles.size(); ++i) {
        const u32 local = tiles[i].id.local();
        if (i > 0 && tiles[i - 1].id.local() >= local) {
            return makeError(ErrorCode::ValidationFailed, "tile numbers must increase: " + std::to_string(local), m_desc.name);
        }
        tiles[i].id = TileId{local};
        if (tiles[i].sprite.rect.empty()) {
            return makeError(ErrorCode::ValidationFailed, "tile image is empty: " + std::to_string(local), m_desc.name);
        }
    }
    m_textures = std::move(textures);
    m_tiles = std::move(tiles);
    return {};
}

Result<std::shared_ptr<const Tileset>> TilesetBuilder::build() const {
    return detail::guarded([&]() -> Result<std::shared_ptr<const Tileset>> {
        if (!m_desc.id.valid()) {
            return makeError(ErrorCode::InvalidArgument, "tileset id must be between 1 and 4094", m_desc.name);
        }
        if (m_desc.name.empty()) {
            return makeError(ErrorCode::InvalidArgument, "tileset name is empty");
        }
        if (m_desc.kind > TilesetKind::Atlas) {
            return makeError(ErrorCode::InvalidArgument, "unknown tileset kind", m_desc.name);
        }
        auto out = std::make_shared<Tileset>();
        out->m_desc = m_desc;
        out->m_textures = m_textures;
        out->m_tiles = m_tiles;
        std::map<std::string_view, u32> names;
        for (TileDefinition& t : out->m_tiles) {
            const u32 local = t.id.local();
            const std::string where = m_desc.name + " tile " + std::to_string(local);
            t.id = TileId::make(m_desc.id, local);
            if (t.sprite.texture >= m_textures.size()) {
                return makeError(ErrorCode::ValidationFailed, "tile uses a texture that does not exist", where);
            }
            if (const SizeU ts = m_textures[t.sprite.texture].size; !ts.empty() && !t.sprite.rect.fitsIn(ts)) {
                return makeError(ErrorCode::ValidationFailed, "tile is outside its texture", where);
            }
            if (!t.metadata.name.empty() && !names.emplace(t.metadata.name, local).second) {
                return makeError(ErrorCode::AlreadyExists, "tile name already exists: " + t.metadata.name, where);
            }
            if (auto r = t.properties.collision.validate(); !r) {
                return makeError(r.error().code, r.error().message, where);
            }
            for (const TileAnimation::Frame& f : t.animation.frames) {
                const auto it = tileAt(m_tiles, f.local);
                if (it == m_tiles.end() || it->id.local() != f.local) {
                    return makeError(ErrorCode::ValidationFailed, "animation frame uses a tile that does not exist: " + std::to_string(f.local), where);
                }
                if (f.durationMs == 0) {
                    return makeError(ErrorCode::ValidationFailed, "animation frame duration must not be zero", where);
                }
            }
            out->m_maxSize.width = std::max(out->m_maxSize.width, t.size.width);
            out->m_maxSize.height = std::max(out->m_maxSize.height, t.size.height);
        }
        if (!m_tiles.empty()) {
            const usize range = usize{m_tiles.back().id.local()} + 1;
            if (range <= m_tiles.size() * 4 + 1024) {
                out->m_dense.assign(range, 0u);
                for (usize i = 0; i < m_tiles.size(); ++i) {
                    out->m_dense[m_tiles[i].id.local()] = static_cast<u32>(i + 1);
                }
            }
        }
        return std::shared_ptr<const Tileset>(std::move(out));
    });
}

Result<TilesetId> TilesetRegistry::add(std::shared_ptr<const Tileset> tileset) {
    return detail::guarded([&]() -> Result<TilesetId> {
        if (tileset == nullptr || !tileset->id().valid()) {
            return makeError(ErrorCode::InvalidArgument, "tileset is empty");
        }
        const TilesetId id = tileset->id();
        if (find(id) != nullptr) {
            return makeError(ErrorCode::AlreadyExists, "tileset id already exists: " + std::to_string(id.value), tileset->name());
        }
        if (find(tileset->name()) != nullptr) {
            return makeError(ErrorCode::AlreadyExists, "tileset name already exists", tileset->name());
        }
        if (m_slots.size() <= id.value) {
            m_slots.resize(usize{id.value} + 1);
        }
        m_slots[id.value].tileset = std::move(tileset);
        ++m_slots[id.value].generation;
        ++m_revision;
        return id;
    });
}

Result<void> TilesetRegistry::replace(std::shared_ptr<const Tileset> tileset, const ReplaceTilesetOptions& options) {
    if (tileset == nullptr) {
        return makeError(ErrorCode::InvalidArgument, "tileset is empty");
    }
    const Tileset* old = find(tileset->id());
    if (old == nullptr) {
        return makeError(ErrorCode::NotFound, "tileset is not registered", tileset->name());
    }
    if (const Tileset* named = find(tileset->name()); named != nullptr && named != old) {
        return makeError(ErrorCode::AlreadyExists, "tileset name already exists", tileset->name());
    }
    if (!options.allowRemovedTiles) {
        for (const TileDefinition& t : old->tiles()) {
            if (tileset->find(t.id.local()) == nullptr) {
                return makeError(ErrorCode::ValidationFailed,
                                 "the new tileset removes tile " + std::to_string(t.id.local()) + ", which maps may still use", tileset->name());
            }
        }
    }
    Slot& s = m_slots[tileset->id().value];
    s.tileset = std::move(tileset);
    ++s.generation;
    ++m_revision;
    return {};
}

Result<void> TilesetRegistry::remove(TilesetId id) {
    if (find(id) == nullptr) {
        return makeError(ErrorCode::NotFound, "tileset is not registered: " + std::to_string(id.value));
    }
    m_slots[id.value].tileset.reset();
    ++m_slots[id.value].generation;
    ++m_revision;
    return {};
}

const Tileset* TilesetRegistry::find(std::string_view name) const noexcept {
    for (const Slot& s : m_slots) {
        if (s.tileset != nullptr && s.tileset->name() == name) {
            return s.tileset.get();
        }
    }
    return nullptr;
}

std::optional<TileHandle> TilesetRegistry::handle(TileId id) const noexcept {
    return find(id) == nullptr ? std::nullopt : std::optional<TileHandle>({id, m_slots[id.tileset().value].generation});
}
const TileDefinition* TilesetRegistry::resolve(TileHandle h) const noexcept {
    const u16 slot = h.id.tileset().value;
    return slot < m_slots.size() && m_slots[slot].generation == h.generation ? find(h.id) : nullptr;
}

std::vector<TilesetId> TilesetRegistry::ids() const {
    std::vector<TilesetId> out;
    for (const Slot& s : m_slots) {
        if (s.tileset != nullptr) {
            out.push_back(s.tileset->id());
        }
    }
    return out;
}
usize TilesetRegistry::size() const noexcept {
    return static_cast<usize>(std::count_if(m_slots.begin(), m_slots.end(), [](const Slot& s) { return s.tileset != nullptr; }));
}

TilePalette TilePalette::fromTileset(const Tileset& tileset, std::string_view category) {
    TilePalette p(tileset.name());
    for (const TileDefinition& t : tileset.tiles()) {
        if (category.empty() || t.metadata.category == category) {
            TileInstance i;
            i.id = t.id;
            p.add({i, 1, t.metadata.name});
        }
    }
    return p;
}
bool TilePalette::remove(usize index) {
    if (index >= m_entries.size()) {
        return false;
    }
    m_entries.erase(m_entries.begin() + static_cast<std::ptrdiff_t>(index));
    return true;
}
TileInstance TilePalette::pick(TileCoord at, u64 seed) const noexcept {
    u64 total = 0;
    for (const Entry& e : m_entries) {
        total += e.weight;
    }
    if (total == 0) {
        return {};
    }
    u64 r = detail::mix64(detail::mix64(seed ^ static_cast<u32>(at.x)) ^ static_cast<u32>(at.y)) % total;
    for (const Entry& e : m_entries) {
        if (r < e.weight) {
            return e.tile;
        }
        r -= e.weight;
    }
    return {};
}

} // namespace tiloryta
