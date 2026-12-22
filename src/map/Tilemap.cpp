#include <algorithm>
#include <cmath>

#include <tiloryta/map/Tilemap.hpp>

#include "core/Internal.hpp"

namespace tiloryta::inline TILORYTA_ABI_NAMESPACE {
namespace {

constexpr u32 kMaxLayers = 4096;

Result<void> checkInfo(const LayerInfo& i) {
    if (i.name.empty()) {
        return makeError(ErrorCode::InvalidArgument, "layer name is empty");
    }
    if (!(i.opacity >= 0.0f && i.opacity <= 1.0f)) {
        return makeError(ErrorCode::InvalidArgument, "layer opacity must be between 0 and 1", i.name);
    }
    if (!std::isfinite(i.offset.x) || !std::isfinite(i.offset.y) || !std::isfinite(i.parallax.x) || !std::isfinite(i.parallax.y)) {
        return makeError(ErrorCode::InvalidArgument, "layer offset and parallax must be finite", i.name);
    }
    return {};
}
bool storable(const TileInstance& t) noexcept { return t.id.isEmpty() || t.id.isValid(); }
TileInstance canonical(const TileInstance& t) noexcept { return t.id.isEmpty() ? TileInstance{} : t; }

// source 의 내용을 offset 만큼 옮겨 target 에 합친다. 부딪힌 셀 수를 센다. Fail 정책은 호출자가 conflicts 로 판단한다
template <class T>
Result<void> mergeStorage(BasicChunkStorage<T>& target, const BasicChunkStorage<T>& source, TileCoord offset, MergePolicy policy,
                          MergeReport& report) {
    std::optional<TileCoord> outside;
    const auto moved = [&](TileCoord c) -> std::optional<TileCoord> {
        const i64 x = i64{c.x} + offset.x;
        const i64 y = i64{c.y} + offset.y;
        if (x < -i64{kMaxTileCoord} || x > kMaxTileCoord || y < -i64{kMaxTileCoord} || y > kMaxTileCoord) {
            outside = c;
            return std::nullopt;
        }
        const TileCoord to{static_cast<i32>(x), static_cast<i32>(y)};
        if (!target.contains(to)) {
            outside = c;
            return std::nullopt;
        }
        return to;
    };
    source.forEachChunk([&](const BasicChunk<T>& k) {
        const TileCoord o = k.origin();
        const u32 size = k.size();
        const auto coordOf = [&](u32 i) { return TileCoord{o.x + static_cast<i32>(i % size), o.y + static_cast<i32>(i / size)}; };
        // 셀과 Override 는 한 묶음이다. 어느 쪽이든 있는 셀을 옮긴다
        const auto overrides = k.overrides();
        usize next = 0;
        for (u32 i = 0; i < k.cells().size(); ++i) {
            const TileOverride* ov = next < overrides.size() && overrides[next].index == i ? &overrides[next++].value : nullptr;
            const T& cell = k.cells()[i];
            if (cell == T{} && ov == nullptr) {
                continue;
            }
            const auto to = moved(coordOf(i));
            if (!to) {
                return;
            }
            const T old = target.get(*to);
            const TileOverride* oldOv = target.findOverride(*to);
            const bool occupied = !(old == T{}) || oldOv != nullptr;
            const bool same = old == cell && ((ov == nullptr && oldOv == nullptr) || (ov != nullptr && oldOv != nullptr && *ov == *oldOv));
            if (same) {
                continue;
            }
            if (occupied) {
                ++report.conflicts;
                if (policy != MergePolicy::Overwrite) {
                    continue;
                }
            }
            target.set(*to, cell);
            target.setOverride(*to, ov != nullptr ? *ov : TileOverride{});
            ++report.cellsWritten;
        }
    });
    if (outside) {
        return makeError(ErrorCode::OutOfRange, "cell does not fit in the target map: " + detail::coordText(outside->x, outside->y));
    }
    return {};
}

void mergeProperties(Properties& target, const Properties& source, MergePolicy policy, MergeReport& report) {
    for (const Properties::Entry& e : source.entries()) {
        const PropertyValue* old = target.find(e.key);
        if (old != nullptr && *old != e.value) {
            ++report.conflicts;
            if (policy != MergePolicy::Overwrite) {
                continue;
            }
        }
        (void)target.set(e.key, e.value); // 이미 확인된 값이라 실패하지 않는다
    }
}

} // namespace

Result<void> TilemapDescriptor::validate() const {
    if (auto r = layout.validate(); !r) {
        return makeError(r.error().code, r.error().message, name);
    }
    if (!isValidChunkSize(settings.chunkSize)) {
        return makeError(ErrorCode::InvalidArgument, "chunk size must be 8, 16, 32, 64 or 128", name);
    }
    if (bounds.region) {
        if (bounds.region->empty()) {
            return makeError(ErrorCode::InvalidArgument, "map size must not be zero", name);
        }
        if (!bounds.region->supported()) {
            return makeError(ErrorCode::OutOfRange, "map bounds are outside the supported coordinates", name);
        }
    }
    return {};
}

Result<Tilemap> Tilemap::create(TilemapDescriptor descriptor) {
    if (auto r = descriptor.validate(); !r) {
        return r.failure();
    }
    Tilemap m;
    m.m_desc = std::move(descriptor);
    return m;
}

Failure Tilemap::outOfRange(TileCoord c) const {
    return makeError(ErrorCode::OutOfRange, "tile is outside the map: " + detail::coordText(c.x, c.y), m_desc.name);
}

// --- 타일셋 참조 ---------------------------------------------------------------------------
Result<void> Tilemap::addTilesetReference(TilesetReference reference) {
    if (!reference.id.valid() || reference.name.empty()) {
        return makeError(ErrorCode::InvalidArgument, "tileset reference needs an id and a name", m_desc.name);
    }
    const auto at = std::lower_bound(m_tilesets.begin(), m_tilesets.end(), reference.id,
                                     [](const TilesetReference& r, TilesetId id) { return r.id < id; });
    if (at != m_tilesets.end() && at->id == reference.id) {
        return at->name == reference.name ? Result<void>()
                                          : makeError(ErrorCode::AlreadyExists, "tileset id " + std::to_string(reference.id.value) +
                                                                                    " is already used by '" + at->name + "'", reference.name);
    }
    m_tilesets.insert(at, std::move(reference));
    return {};
}
bool Tilemap::removeTilesetReference(TilesetId id) {
    return std::erase_if(m_tilesets, [&](const TilesetReference& r) { return r.id == id; }) != 0;
}

// --- 레이어 --------------------------------------------------------------------------------
std::optional<usize> Tilemap::layerIndex(LayerId id) const noexcept {
    for (usize i = 0; i < m_layers.size(); ++i) {
        if (m_layers[i].id() == id) {
            return i;
        }
    }
    return std::nullopt;
}
const Layer* Tilemap::layer(LayerId id) const noexcept {
    const auto i = layerIndex(id);
    return i ? &m_layers[*i] : nullptr;
}
Layer* Tilemap::layer(LayerId id) noexcept { return const_cast<Layer*>(std::as_const(*this).layer(id)); }
const Layer* Tilemap::findLayer(std::string_view name) const noexcept {
    const auto it = std::find_if(m_layers.begin(), m_layers.end(), [&](const Layer& l) { return l.name() == name; });
    return it == m_layers.end() ? nullptr : &*it;
}

Result<LayerId> Tilemap::addLayer(std::string name, LayerId parent, Layer::Data data) {
    return detail::guarded([&]() -> Result<LayerId> {
        LayerInfo info;
        info.name = std::move(name);
        info.parent = parent;
        info.id = {m_nextLayer};
        if (auto r = checkInfo(info); !r) {
            return r.failure();
        }
        if (parent.valid() && (layer(parent) == nullptr || layer(parent)->type() != LayerType::Group)) {
            return makeError(ErrorCode::NotFound, "parent layer is not a group", info.name);
        }
        if (m_layers.size() >= kMaxLayers || m_nextLayer == std::numeric_limits<u32>::max()) {
            return makeError(ErrorCode::OutOfRange, "too many layers", info.name);
        }
        m_layers.emplace_back(std::move(info), std::move(data));
        return LayerId{m_nextLayer++};
    });
}
Result<LayerId> Tilemap::addTileLayer(std::string name, LayerId parent) {
    return addLayer(std::move(name), parent, TileLayer(chunkSize(), m_desc.bounds.region));
}
Result<LayerId> Tilemap::addObjectLayer(std::string name, LayerId parent) { return addLayer(std::move(name), parent, ObjectLayer{}); }
Result<LayerId> Tilemap::addPropertyLayer(std::string name, LayerId parent) {
    return addLayer(std::move(name), parent, PropertyLayer(chunkSize(), m_desc.bounds.region));
}
Result<LayerId> Tilemap::addGroupLayer(std::string name, LayerId parent) { return addLayer(std::move(name), parent, GroupLayer{}); }
Result<LayerId> Tilemap::addImageLayer(std::string name, ImageLayer image, LayerId parent) {
    return addLayer(std::move(name), parent, std::move(image));
}

Result<void> Tilemap::removeLayer(LayerId id) {
    if (layer(id) == nullptr) {
        return makeError(ErrorCode::NotFound, "layer does not exist: " + std::to_string(id.value), m_desc.name);
    }
    if (isLayerLocked(id)) {
        return makeError(ErrorCode::PermissionDenied, "layer is locked", layer(id)->name());
    }
    std::vector<LayerId> doomed{id};
    for (usize i = 0; i < doomed.size(); ++i) { // 자식의 자식까지
        for (const Layer& l : m_layers) {
            if (l.info().parent == doomed[i]) {
                doomed.push_back(l.id());
            }
        }
    }
    std::erase_if(m_layers, [&](const Layer& l) { return std::find(doomed.begin(), doomed.end(), l.id()) != doomed.end(); });
    return {};
}

Result<LayerId> Tilemap::duplicateLayer(LayerId id, std::string name) {
    return detail::guarded([&]() -> Result<LayerId> {
        const auto index = layerIndex(id);
        if (!index) {
            return makeError(ErrorCode::NotFound, "layer does not exist: " + std::to_string(id.value), m_desc.name);
        }
        const Layer& source = m_layers[*index];
        if (source.type() == LayerType::Group) {
            return makeError(ErrorCode::Unsupported, "duplicating a group layer is not supported", source.name());
        }
        Layer copy = source;
        copy.m_info.id = {m_nextLayer};
        copy.m_info.name = std::move(name);
        copy.m_info.locked = false;
        if (auto r = checkInfo(copy.m_info); !r) {
            return r.failure();
        }
        if (m_layers.size() >= kMaxLayers || m_nextLayer == std::numeric_limits<u32>::max()) {
            return makeError(ErrorCode::OutOfRange, "too many layers", copy.name());
        }
        u32 nextObject = m_nextObject;
        if (ObjectLayer* o = copy.objects()) {
            for (MapObject& obj : o->m_objects) { // 객체 id 는 맵에서 하나뿐이다
                obj.id.value = nextObject++;
            }
        }
        m_layers.insert(m_layers.begin() + static_cast<std::ptrdiff_t>(*index + 1), std::move(copy));
        m_nextObject = nextObject;
        return LayerId{m_nextLayer++};
    });
}

Result<void> Tilemap::moveLayer(LayerId id, usize index) {
    const auto from = layerIndex(id);
    if (!from || index >= m_layers.size()) {
        return makeError(from ? ErrorCode::OutOfRange : ErrorCode::NotFound, "cannot move layer " + std::to_string(id.value), m_desc.name);
    }
    const auto b = m_layers.begin();
    const auto f = static_cast<std::ptrdiff_t>(*from);
    const auto t = static_cast<std::ptrdiff_t>(index);
    if (f < t) {
        std::rotate(b + f, b + f + 1, b + t + 1);
    } else {
        std::rotate(b + t, b + f, b + f + 1);
    }
    return {};
}

Result<void> Tilemap::setLayerParent(LayerId id, LayerId parent) {
    const Layer* l = layer(id);
    if (l == nullptr) {
        return makeError(ErrorCode::NotFound, "layer does not exist: " + std::to_string(id.value), m_desc.name);
    }
    LayerInfo info = l->info();
    info.parent = parent;
    return updateLayer(std::move(info));
}

Result<void> Tilemap::updateLayer(LayerInfo info) {
    Layer* l = layer(info.id);
    if (l == nullptr) {
        return makeError(ErrorCode::NotFound, "layer does not exist: " + std::to_string(info.id.value), m_desc.name);
    }
    if (auto r = checkInfo(info); !r) {
        return r;
    }
    for (LayerId p = info.parent; p.valid();) {
        const Layer* g = layer(p);
        if (g == nullptr || g->type() != LayerType::Group) {
            return makeError(ErrorCode::NotFound, "parent layer is not a group", info.name);
        }
        if (p == info.id) {
            return makeError(ErrorCode::InvalidArgument, "a group cannot contain itself", info.name);
        }
        p = g->info().parent;
    }
    l->m_info = std::move(info);
    return {};
}

namespace {
template <class F>
Result<void> editInfo(Tilemap& m, LayerId id, F&& fn) {
    const Layer* l = std::as_const(m).layer(id);
    if (l == nullptr) {
        return makeError(ErrorCode::NotFound, "layer does not exist: " + std::to_string(id.value), m.name());
    }
    LayerInfo info = l->info();
    fn(info);
    return m.updateLayer(std::move(info));
}
} // namespace
Result<void> Tilemap::setLayerVisible(LayerId id, bool v) {
    return editInfo(*this, id, [&](LayerInfo& i) { i.visible = v; });
}
Result<void> Tilemap::setLayerLocked(LayerId id, bool v) {
    return editInfo(*this, id, [&](LayerInfo& i) { i.locked = v; });
}
Result<void> Tilemap::setLayerOpacity(LayerId id, f32 v) {
    return editInfo(*this, id, [&](LayerInfo& i) { i.opacity = v; });
}

template <class F>
void Tilemap::forEachAncestor(LayerId id, F&& fn) const noexcept {
    for (const Layer* l = layer(id); l != nullptr; l = l->info().parent.valid() ? layer(l->info().parent) : nullptr) {
        fn(l->info());
    }
}
bool Tilemap::isLayerVisible(LayerId id) const noexcept {
    bool v = layer(id) != nullptr;
    forEachAncestor(id, [&](const LayerInfo& i) { v = v && i.visible; });
    return v;
}
bool Tilemap::isLayerLocked(LayerId id) const noexcept {
    bool v = false;
    forEachAncestor(id, [&](const LayerInfo& i) { v = v || i.locked; });
    return v;
}
f32 Tilemap::layerOpacity(LayerId id) const noexcept {
    f32 v = 1.0f;
    forEachAncestor(id, [&](const LayerInfo& i) { v *= i.opacity; });
    return v;
}
Vec2 Tilemap::layerOffset(LayerId id) const noexcept {
    Vec2 v{};
    forEachAncestor(id, [&](const LayerInfo& i) { v = v + i.offset; });
    return v;
}
Vec2 Tilemap::layerParallax(LayerId id) const noexcept {
    Vec2 v{1.0f, 1.0f};
    forEachAncestor(id, [&](const LayerInfo& i) { v = {v.x * i.parallax.x, v.y * i.parallax.y}; });
    return v;
}

Result<MergeReport> Tilemap::mergeLayers(LayerId target, LayerId source, MergePolicy policy) {
    return detail::guarded([&]() -> Result<MergeReport> {
        Layer* t = layer(target);
        const Layer* s = layer(source);
        if (t == nullptr || s == nullptr || target == source) {
            return makeError(ErrorCode::NotFound, "merging needs two different layers", m_desc.name);
        }
        if (isLayerLocked(target) || isLayerLocked(source)) {
            return makeError(ErrorCode::PermissionDenied, "layer is locked", isLayerLocked(target) ? t->name() : s->name());
        }
        if (t->type() != s->type() || t->type() == LayerType::Group || t->type() == LayerType::Image) {
            return makeError(ErrorCode::Unsupported,
                             "cannot merge a " + std::string(layerTypeName(s->type())) + " layer into a " +
                                 std::string(layerTypeName(t->type())) + " layer", t->name());
        }
        if (layerOpacity(target) != layerOpacity(source) || layerOffset(target) != layerOffset(source) ||
            layerParallax(target) != layerParallax(source)) {
            return makeError(ErrorCode::ValidationFailed, "layers differ in opacity, offset or parallax", t->name());
        }
        MergeReport report;
        Layer merged = *t; // 실패하면 그대로 버린다
        mergeProperties(merged.m_info.properties, s->info().properties, policy, report);
        if (TileLayer* tiles = merged.tiles()) {
            if (auto r = mergeStorage(tiles->storage(), s->tiles()->storage(), {}, policy, report); !r) {
                return r.failure();
            }
        } else if (PropertyLayer* values = merged.values()) {
            if (auto r = mergeStorage(values->storage(), s->values()->storage(), {}, policy, report); !r) {
                return r.failure();
            }
        } else if (ObjectLayer* objects = merged.objects()) {
            const auto& more = s->objects()->m_objects;
            objects->m_objects.insert(objects->m_objects.end(), more.begin(), more.end());
            report.objectsAdded = more.size();
        }
        if (policy == MergePolicy::Fail && report.conflicts != 0) {
            return makeError(ErrorCode::ValidationFailed, std::to_string(report.conflicts) + " cells or properties conflict", t->name());
        }
        *t = std::move(merged);
        std::erase_if(m_layers, [&](const Layer& l) { return l.id() == source; });
        return report;
    });
}

// --- 타일 ----------------------------------------------------------------------------------
Result<TileLayer*> Tilemap::writableTiles(LayerId id) {
    Layer* l = layer(id);
    TileLayer* t = l == nullptr ? nullptr : l->tiles();
    if (t == nullptr) {
        return makeError(ErrorCode::NotFound, "tile layer does not exist: " + std::to_string(id.value), m_desc.name);
    }
    if (isLayerLocked(id)) {
        return makeError(ErrorCode::PermissionDenied, "layer is locked", l->name());
    }
    return t;
}
Result<PropertyLayer*> Tilemap::writableValues(LayerId id) {
    Layer* l = layer(id);
    PropertyLayer* p = l == nullptr ? nullptr : l->values();
    if (p == nullptr) {
        return makeError(ErrorCode::NotFound, "property layer does not exist: " + std::to_string(id.value), m_desc.name);
    }
    if (isLayerLocked(id)) {
        return makeError(ErrorCode::PermissionDenied, "layer is locked", l->name());
    }
    return p;
}
Result<ObjectLayer*> Tilemap::writableObjects(LayerId id) {
    Layer* l = layer(id);
    ObjectLayer* o = l == nullptr ? nullptr : l->objects();
    if (o == nullptr) {
        return makeError(ErrorCode::NotFound, "object layer does not exist: " + std::to_string(id.value), m_desc.name);
    }
    if (isLayerLocked(id)) {
        return makeError(ErrorCode::PermissionDenied, "layer is locked", l->name());
    }
    return o;
}

TileInstance Tilemap::getTile(LayerId id, TileCoord c) const noexcept {
    const Layer* l = layer(id);
    const TileLayer* t = l == nullptr ? nullptr : l->tiles();
    return t == nullptr ? TileInstance{} : t->get(c);
}
TileLookup Tilemap::lookupTile(LayerId id, TileCoord c) const noexcept {
    const Layer* l = layer(id);
    const TileLayer* t = l == nullptr ? nullptr : l->tiles();
    if (t == nullptr) {
        return {CellStatus::NoLayer, {}};
    }
    if (!m_desc.bounds.contains(c)) {
        return {CellStatus::OutOfBounds, {}};
    }
    const TileChunk* k = t->storage().find(t->storage().chunkOf(c));
    return k == nullptr ? TileLookup{CellStatus::NotCreated, {}} : TileLookup{CellStatus::Present, k->at(t->storage().localOf(c))};
}

Result<void> Tilemap::setTile(LayerId id, TileCoord c, const TileInstance& tile) {
    return detail::guarded([&]() -> Result<void> {
        auto t = writableTiles(id);
        if (!t) {
            return t.failure();
        }
        if (!storable(tile)) {
            return makeError(ErrorCode::InvalidArgument, "tile id is not valid", m_desc.name);
        }
        return (*t)->storage().set(c, canonical(tile)) ? Result<void>() : outOfRange(c);
    });
}
Result<void> Tilemap::setTiles(LayerId id, std::span<const TileWrite> writes) {
    return detail::guarded([&]() -> Result<void> {
        auto t = writableTiles(id);
        if (!t) {
            return t.failure();
        }
        for (const TileWrite& w : writes) {
            if (!storable(w.tile)) {
                return makeError(ErrorCode::InvalidArgument, "tile id is not valid", m_desc.name);
            }
            if (!m_desc.bounds.contains(w.coord)) {
                return outOfRange(w.coord);
            }
        }
        for (const TileWrite& w : writes) {
            (*t)->storage().set(w.coord, canonical(w.tile));
        }
        return {};
    });
}
Result<u64> Tilemap::fillRegion(LayerId id, const TileRegion& region, const TileInstance& tile) {
    return detail::guarded([&]() -> Result<u64> {
        auto t = writableTiles(id);
        if (!t) {
            return t.failure();
        }
        if (!storable(tile)) {
            return makeError(ErrorCode::InvalidArgument, "tile id is not valid", m_desc.name);
        }
        if (!m_desc.bounds.region && !region.empty() && !region.supported()) {
            return outOfRange({region.x, region.y});
        }
        return (*t)->storage().fill(region, canonical(tile));
    });
}
Result<u64> Tilemap::writeRegion(LayerId id, const TileRegion& region, std::span<const TileInstance> tiles) {
    return detail::guarded([&]() -> Result<u64> {
        auto t = writableTiles(id);
        if (!t) {
            return t.failure();
        }
        if (tiles.size() != region.cellCount()) {
            return makeError(ErrorCode::InvalidArgument, "tile count does not match the region", m_desc.name);
        }
        if (region.empty()) {
            return u64{0};
        }
        if (m_desc.bounds.region ? !m_desc.bounds.region->contains(region) : !region.supported()) {
            return outOfRange({region.x, region.y});
        }
        if (!std::all_of(tiles.begin(), tiles.end(), storable)) {
            return makeError(ErrorCode::InvalidArgument, "tile id is not valid", m_desc.name);
        }
        if (std::all_of(tiles.begin(), tiles.end(), [](const TileInstance& i) { return i == canonical(i); })) {
            return (*t)->storage().write(region, tiles);
        }
        std::vector<TileInstance> clean(tiles.size());
        std::transform(tiles.begin(), tiles.end(), clean.begin(), canonical);
        return (*t)->storage().write(region, clean);
    });
}
Result<void> Tilemap::readRegion(LayerId id, const TileRegion& region, std::span<TileInstance> out) const {
    const Layer* l = layer(id);
    const TileLayer* t = l == nullptr ? nullptr : l->tiles();
    if (t == nullptr) {
        return makeError(ErrorCode::NotFound, "tile layer does not exist: " + std::to_string(id.value), m_desc.name);
    }
    return t->storage().read(region, out) ? Result<void>() : makeError(ErrorCode::InvalidArgument, "output buffer is too small", m_desc.name);
}
Result<void> Tilemap::setOverride(LayerId id, TileCoord c, const TileOverride& value) {
    return detail::guarded([&]() -> Result<void> {
        auto t = writableTiles(id);
        if (!t) {
            return t.failure();
        }
        return (*t)->storage().setOverride(c, value) ? Result<void>() : outOfRange(c);
    });
}

i32 Tilemap::getValue(LayerId id, TileCoord c) const noexcept {
    const Layer* l = layer(id);
    const PropertyLayer* p = l == nullptr ? nullptr : l->values();
    return p == nullptr ? 0 : p->get(c);
}
Result<void> Tilemap::setValue(LayerId id, TileCoord c, i32 value) {
    return detail::guarded([&]() -> Result<void> {
        auto p = writableValues(id);
        if (!p) {
            return p.failure();
        }
        return (*p)->storage().set(c, value) ? Result<void>() : outOfRange(c);
    });
}
Result<u64> Tilemap::fillValues(LayerId id, const TileRegion& region, i32 value) {
    return detail::guarded([&]() -> Result<u64> {
        auto p = writableValues(id);
        if (!p) {
            return p.failure();
        }
        if (!m_desc.bounds.region && !region.empty() && !region.supported()) {
            return outOfRange({region.x, region.y});
        }
        return (*p)->storage().fill(region, value);
    });
}

// --- 객체 ----------------------------------------------------------------------------------
Result<MapObjectId> Tilemap::addObject(LayerId id, MapObject object) {
    return detail::guarded([&]() -> Result<MapObjectId> {
        auto o = writableObjects(id);
        if (!o) {
            return o.failure();
        }
        if (auto r = object.validate(); !r) {
            return r.failure();
        }
        if (!object.id.valid()) {
            object.id.value = m_nextObject;
        } else {
            for (const Layer& l : m_layers) {
                if (l.objects() != nullptr && l.objects()->find(object.id) != nullptr) {
                    return makeError(ErrorCode::AlreadyExists, "object id already exists: " + std::to_string(object.id.value), object.name);
                }
            }
        }
        if (object.id.value == std::numeric_limits<u32>::max()) {
            return makeError(ErrorCode::OutOfRange, "object id is too large", object.name);
        }
        const MapObjectId given = object.id;
        (*o)->m_objects.push_back(std::move(object));
        m_nextObject = std::max(m_nextObject, given.value + 1);
        return given;
    });
}
Result<void> Tilemap::updateObject(LayerId id, MapObject object) {
    auto o = writableObjects(id);
    if (!o) {
        return o.failure();
    }
    if (auto r = object.validate(); !r) {
        return r;
    }
    for (MapObject& old : (*o)->m_objects) {
        if (old.id == object.id) {
            old = std::move(object);
            return {};
        }
    }
    return makeError(ErrorCode::NotFound, "object does not exist: " + std::to_string(object.id.value), object.name);
}
Result<void> Tilemap::removeObject(LayerId id, MapObjectId object) {
    auto o = writableObjects(id);
    if (!o) {
        return o.failure();
    }
    return std::erase_if((*o)->m_objects, [&](const MapObject& x) { return x.id == object; }) != 0
               ? Result<void>()
               : makeError(ErrorCode::NotFound, "object does not exist: " + std::to_string(object.value), m_desc.name);
}

// --- 맵 전체 -------------------------------------------------------------------------------
Result<void> Tilemap::resize(const TilemapBounds& bounds) {
    return detail::guarded([&]() -> Result<void> {
        TilemapDescriptor d = m_desc;
        d.bounds = bounds;
        if (auto r = d.validate(); !r) {
            return r;
        }
        for (Layer& l : m_layers) {
            if (TileLayer* t = l.tiles()) {
                t->storage().setBounds(bounds.region);
            } else if (PropertyLayer* p = l.values()) {
                p->storage().setBounds(bounds.region);
            }
        }
        m_desc = std::move(d);
        return {};
    });
}
Result<void> Tilemap::resize(u32 width, u32 height) {
    const TileRegion old = m_desc.bounds.region.value_or(TileRegion{});
    return resize(TilemapBounds::finite({old.x, old.y, width, height}));
}

Result<void> Tilemap::translate(i32 dx, i32 dy) {
    return detail::guarded([&]() -> Result<void> {
        if (m_desc.layout.type == GridType::Hexagonal) {
            const i32 line = m_desc.layout.hexOrientation == HexOrientation::PointyTop ? dy : dx;
            if (line % 2 != 0) {
                return makeError(ErrorCode::Unsupported, "a hexagonal map can only move an even number of staggered rows or columns", m_desc.name);
            }
        }
        TilemapDescriptor d = m_desc;
        if (d.bounds.region) {
            const TileRegion r = *d.bounds.region;
            d.bounds.region = TileRegion::fromBounds(i64{r.x} + dx, i64{r.y} + dy, r.right() + dx, r.bottom() + dy);
        }
        if (auto r = d.validate(); !r) {
            return r;
        }
        const CoordinateConverter conv = converter();
        const WorldCoord shift = conv.tileToWorld({dx, dy}) - conv.tileToWorld({0, 0});
        std::vector<Layer> moved = m_layers;
        for (usize i = 0; i < moved.size(); ++i) {
            MergeReport ignored;
            Result<void> r;
            if (const TileLayer* t = m_layers[i].tiles()) {
                TileLayer next(chunkSize(), d.bounds.region);
                r = mergeStorage(next.storage(), t->storage(), {dx, dy}, MergePolicy::Overwrite, ignored);
                moved[i].m_data = std::move(next);
            } else if (const PropertyLayer* p = m_layers[i].values()) {
                PropertyLayer next(chunkSize(), d.bounds.region);
                r = mergeStorage(next.storage(), p->storage(), {dx, dy}, MergePolicy::Overwrite, ignored);
                moved[i].m_data = std::move(next);
            } else if (ObjectLayer* o = moved[i].objects()) {
                for (MapObject& obj : o->m_objects) {
                    obj.position = obj.position + shift;
                }
            }
            if (!r) {
                return r;
            }
        }
        m_layers = std::move(moved);
        m_desc = std::move(d);
        return {};
    });
}
Result<void> Tilemap::setOrigin(TileCoord origin) {
    if (!m_desc.bounds.region) {
        return makeError(ErrorCode::Unsupported, "an infinite map has no origin to move (use translate)", m_desc.name);
    }
    const i64 dx = i64{origin.x} - m_desc.bounds.region->x;
    const i64 dy = i64{origin.y} - m_desc.bounds.region->y;
    if (!isSupported(origin) || dx < std::numeric_limits<i32>::min() || dx > std::numeric_limits<i32>::max() ||
        dy < std::numeric_limits<i32>::min() || dy > std::numeric_limits<i32>::max()) {
        return outOfRange(origin);
    }
    return translate(static_cast<i32>(dx), static_cast<i32>(dy));
}

void Tilemap::clear() noexcept {
    for (Layer& l : m_layers) {
        if (TileLayer* t = l.tiles()) {
            t->storage().clear();
        } else if (PropertyLayer* p = l.values()) {
            p->storage().clear();
        } else if (ObjectLayer* o = l.objects()) {
            o->m_objects.clear();
        }
    }
}

Result<Tilemap> Tilemap::extract(const TileRegion& region) const {
    return detail::guarded([&]() -> Result<Tilemap> {
        const TileRegion r = m_desc.bounds.region ? region.intersected(*m_desc.bounds.region) : region;
        if (r.empty()) {
            return makeError(ErrorCode::OutOfRange, "the region is outside the map", m_desc.name);
        }
        TilemapDescriptor d = m_desc;
        d.bounds = TilemapBounds::finite(r);
        auto out = create(std::move(d));
        if (!out) {
            return out;
        }
        const auto copyCells = [&](const auto& from, auto& to) {
            from.forEachCell(r, [&](TileCoord c, const auto& v) { to.set(c, v); });
            from.forEachChunkIn(r, [&](const auto& k) {
                for (const auto& e : k.overrides()) {
                    const TileCoord o = k.origin();
                    to.setOverride({o.x + static_cast<i32>(e.index % k.size()), o.y + static_cast<i32>(e.index / k.size())}, e.value);
                }
            });
            to.clearDirty();
        };
        const CoordinateConverter conv = converter();
        for (const Layer& l : m_layers) {
            Layer::Data data = GroupLayer{};
            if (const TileLayer* t = l.tiles()) {
                TileLayer next(chunkSize(), r);
                copyCells(t->storage(), next.storage());
                data = std::move(next);
            } else if (const PropertyLayer* p = l.values()) {
                PropertyLayer next(chunkSize(), r);
                copyCells(p->storage(), next.storage());
                data = std::move(next);
            } else if (const ObjectLayer* o = l.objects()) {
                ObjectLayer next;
                for (const MapObject& obj : o->objects()) {
                    if (const auto c = conv.worldToTile(obj.position); c && r.contains(*c)) {
                        next.m_objects.push_back(obj);
                    }
                }
                data = std::move(next);
            } else if (const ImageLayer* i = l.image()) {
                data = *i;
            }
            out->m_layers.emplace_back(l.info(), std::move(data));
        }
        out->m_tilesets = m_tilesets;
        out->m_nextLayer = m_nextLayer;
        out->m_nextObject = m_nextObject;
        return out;
    });
}

Result<MergeReport> Tilemap::merge(const Tilemap& other, TileCoord offset, MergePolicy policy) {
    return detail::guarded([&]() -> Result<MergeReport> {
        GridLayout a = m_desc.layout;
        GridLayout b = other.m_desc.layout;
        a.origin = b.origin = {};
        if (a != b) {
            return makeError(ErrorCode::Unsupported, "the maps use different grids", other.name());
        }
        if (a.type == GridType::Hexagonal && (a.hexOrientation == HexOrientation::PointyTop ? offset.y : offset.x) % 2 != 0) {
            return makeError(ErrorCode::Unsupported, "a hexagonal map can only move an even number of staggered rows or columns", other.name());
        }
        MergeReport report;
        Tilemap next = *this; // 실패하면 그대로 버린다
        for (const TilesetReference& r : other.m_tilesets) {
            if (auto ok = next.addTilesetReference(r); !ok) {
                return ok.failure();
            }
        }
        const WorldCoord shift = converter().tileToWorld(offset) - other.converter().tileToWorld({0, 0});
        std::vector<std::pair<LayerId, LayerId>> ids; // other 의 id → next 의 id
        for (const Layer& l : other.m_layers) {
            Layer* t = nullptr;
            for (Layer& candidate : next.m_layers) {
                if (candidate.name() == l.name() && candidate.type() == l.type()) {
                    t = &candidate;
                    break;
                }
            }
            if (t == nullptr) {
                Layer::Data data = GroupLayer{};
                if (l.type() == LayerType::Tile) {
                    data = TileLayer(next.chunkSize(), next.m_desc.bounds.region);
                } else if (l.type() == LayerType::Property) {
                    data = PropertyLayer(next.chunkSize(), next.m_desc.bounds.region);
                } else if (l.type() == LayerType::Object) {
                    data = ObjectLayer{};
                } else if (l.image() != nullptr) {
                    data = *l.image();
                }
                auto id = next.addLayer(l.name(), {}, std::move(data));
                if (!id) {
                    return id.failure();
                }
                t = next.layer(*id);
                LayerInfo info = l.info();
                info.id = *id;
                info.locked = false; // 아래에서 내용을 넣고 되돌린다
                t->m_info = std::move(info);
                ++report.layersAdded;
            } else {
                if (next.isLayerLocked(t->id())) {
                    return makeError(ErrorCode::PermissionDenied, "layer is locked", t->name());
                }
                mergeProperties(t->m_info.properties, l.info().properties, policy, report);
                if (const ImageLayer* image = l.image(); image != nullptr && *image != *t->image()) {
                    ++report.conflicts;
                    if (policy == MergePolicy::Overwrite) {
                        *t->image() = *image;
                    }
                }
            }
            ids.emplace_back(l.id(), t->id());
            Result<void> r;
            if (TileLayer* tiles = t->tiles()) {
                r = mergeStorage(tiles->storage(), l.tiles()->storage(), offset, policy, report);
            } else if (PropertyLayer* values = t->values()) {
                r = mergeStorage(values->storage(), l.values()->storage(), offset, policy, report);
            } else if (ObjectLayer* objects = t->objects()) {
                for (MapObject o : l.objects()->objects()) {
                    o.id.value = next.m_nextObject++;
                    o.position = o.position + shift;
                    objects->m_objects.push_back(std::move(o));
                    ++report.objectsAdded;
                }
            }
            if (!r) {
                return r.failure();
            }
        }
        // 새로 더한 레이어의 부모 · 잠금을 옮긴다
        const auto known = m_layers.size();
        for (const auto& [from, to] : ids) {
            Layer* t = next.layer(to);
            if (static_cast<usize>(t - next.m_layers.data()) < known) {
                continue;
            }
            t->m_info.locked = other.layer(from)->info().locked;
            const LayerId parent = other.layer(from)->info().parent;
            const auto it = std::find_if(ids.begin(), ids.end(), [&](const auto& p) { return p.first == parent; });
            t->m_info.parent = parent.valid() && it != ids.end() ? it->second : LayerId{};
        }
        if (policy == MergePolicy::Fail && report.conflicts != 0) {
            return makeError(ErrorCode::ValidationFailed, std::to_string(report.conflicts) + " cells or properties conflict", other.name());
        }
        *this = std::move(next);
        return report;
    });
}

TilemapStatistics Tilemap::statistics() const noexcept {
    TilemapStatistics s;
    s.layerCount = m_layers.size();
    s.memoryBytes = sizeof(*this) + m_layers.capacity() * sizeof(Layer);
    const auto add = [&](const ChunkStatistics& c) {
        s.chunks.chunkCount += c.chunkCount;
        s.chunks.emptyChunkCount += c.emptyChunkCount;
        s.chunks.dirtyChunkCount += c.dirtyChunkCount;
        s.chunks.nonEmptyCells += c.nonEmptyCells;
        s.chunks.overrideCount += c.overrideCount;
        s.chunks.memoryBytes += c.memoryBytes;
        s.memoryBytes += c.memoryBytes;
    };
    for (const Layer& l : m_layers) {
        if (l.tiles() != nullptr) {
            ++s.tileLayerCount;
            add(l.tiles()->storage().statistics());
        } else if (l.values() != nullptr) {
            add(l.values()->storage().statistics());
        } else if (l.objects() != nullptr) {
            s.objectCount += l.objects()->objects().size();
            for (const MapObject& o : l.objects()->objects()) {
                s.memoryBytes += sizeof(MapObject) + o.name.capacity() + o.type.capacity() + o.points.capacity() * sizeof(WorldCoord) +
                                 o.properties.memoryBytes();
            }
        }
    }
    return s;
}

usize Tilemap::trimEmptyChunks() {
    usize n = 0;
    for (Layer& l : m_layers) {
        if (TileLayer* t = l.tiles()) {
            n += t->storage().trimEmpty().size();
        } else if (PropertyLayer* p = l.values()) {
            n += p->storage().trimEmpty().size();
        }
    }
    return n;
}
void Tilemap::clearDirty() noexcept {
    for (Layer& l : m_layers) {
        if (TileLayer* t = l.tiles()) {
            t->storage().clearDirty();
        } else if (PropertyLayer* p = l.values()) {
            p->storage().clearDirty();
        }
    }
}

bool Tilemap::sameContent(const Tilemap& o) const {
    return m_desc == o.m_desc && m_tilesets == o.m_tilesets && m_nextLayer == o.m_nextLayer && m_nextObject == o.m_nextObject &&
           std::equal(m_layers.begin(), m_layers.end(), o.m_layers.begin(), o.m_layers.end(),
                      [](const Layer& a, const Layer& b) { return a.sameContent(b); });
}

Result<void> Tilemap::restoreLayer(Layer l) {
    return detail::guarded([&]() -> Result<void> {
        if (!l.id().valid() || layer(l.id()) != nullptr) {
            return makeError(ErrorCode::ValidationFailed, "layer id is empty or used twice: " + std::to_string(l.id().value), l.name());
        }
        if (auto r = checkInfo(l.info()); !r) {
            return r;
        }
        if (m_layers.size() >= kMaxLayers) {
            return makeError(ErrorCode::OutOfRange, "too many layers", l.name());
        }
        const auto fits = [&](const auto& s) { return s.chunkSize() == chunkSize() && s.bounds() == m_desc.bounds.region; };
        if ((l.tiles() != nullptr && !fits(l.tiles()->storage())) || (l.values() != nullptr && !fits(l.values()->storage()))) {
            return makeError(ErrorCode::ValidationFailed, "layer storage does not match the map", l.name());
        }
        u32 nextObject = m_nextObject;
        if (const ObjectLayer* o = l.objects()) {
            for (const MapObject& obj : o->objects()) {
                nextObject = std::max(nextObject, obj.id.value + 1);
            }
        }
        m_nextLayer = std::max(m_nextLayer, l.id().value + 1);
        m_nextObject = nextObject;
        m_layers.push_back(std::move(l));
        return {};
    });
}
Result<void> Tilemap::finishRestore(u32 nextLayer, u32 nextObject) {
    return detail::guarded([&]() -> Result<void> {
        std::vector<u32> ids;
        for (const Layer& l : m_layers) {
            LayerId p = l.info().parent;
            for (usize depth = 0; p.valid(); ++depth) {
                const Layer* parent = layer(p);
                if (parent == nullptr || parent->type() != LayerType::Group || depth > m_layers.size()) {
                    return makeError(ErrorCode::ValidationFailed, "layer has a parent that is not a group or contains itself", l.name());
                }
                p = parent->info().parent;
            }
            if (const ObjectLayer* o = l.objects()) {
                for (const MapObject& obj : o->objects()) {
                    ids.push_back(obj.id.value);
                }
            }
        }
        std::sort(ids.begin(), ids.end());
        if (const auto same = std::adjacent_find(ids.begin(), ids.end()); same != ids.end()) {
            return makeError(ErrorCode::ValidationFailed, "object id is used twice: " + std::to_string(*same), m_desc.name);
        }
        m_nextLayer = std::max(m_nextLayer, nextLayer);
        m_nextObject = std::max(m_nextObject, nextObject);
        return {};
    });
}

Result<Tilemap> TilemapBuilder::build() const {
    auto m = Tilemap::create(m_desc);
    if (!m) {
        return m;
    }
    for (const TilesetReference& t : m_tilesets) {
        if (auto r = m->addTilesetReference(t); !r) {
            return r.failure();
        }
    }
    for (const auto& [name, type] : m_layers) {
        Result<LayerId> r = makeError(ErrorCode::InvalidArgument, "unknown layer type", name);
        switch (type) {
        case LayerType::Tile: r = m->addTileLayer(name); break;
        case LayerType::Object: r = m->addObjectLayer(name); break;
        case LayerType::Image: r = m->addImageLayer(name, {}); break;
        case LayerType::Group: r = m->addGroupLayer(name); break;
        case LayerType::Property: r = m->addPropertyLayer(name); break;
        }
        if (!r) {
            return r.failure();
        }
    }
    return m;
}

} // namespace tiloryta
