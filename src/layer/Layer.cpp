#include <algorithm>
#include <cmath>
#include <numbers>

#include <tiloryta/layer/Layer.hpp>

namespace tiloryta::inline TILORYTA_ABI_NAMESPACE {

std::string_view layerTypeName(LayerType type) noexcept {
    switch (type) {
    case LayerType::Tile: return "tile";
    case LayerType::Object: return "object";
    case LayerType::Image: return "image";
    case LayerType::Group: return "group";
    case LayerType::Property: return "property";
    }
    return "unknown";
}

bool Layer::sameContent(const Layer& o) const {
    if (m_info != o.m_info || m_data.index() != o.m_data.index()) {
        return false;
    }
    switch (type()) {
    case LayerType::Tile: return tiles()->storage().sameContent(o.tiles()->storage());
    case LayerType::Object: return *objects() == *o.objects();
    case LayerType::Image: return *image() == *o.image();
    case LayerType::Group: return true;
    case LayerType::Property: return values()->storage().sameContent(o.values()->storage());
    }
    return false;
}

// --- MapObject ------------------------------------------------------------------------------
namespace {
struct Rotation {
    f64 c = 1.0;
    f64 s = 0.0;
    explicit Rotation(f64 degrees) {
        // 90도의 배수는 정확한 값으로
        const f64 turns = degrees / 90.0;
        if (turns == std::floor(turns)) {
            const int q = static_cast<int>(std::fmod(std::fmod(turns, 4.0) + 4.0, 4.0));
            c = q == 0 ? 1.0 : q == 2 ? -1.0 : 0.0;
            s = q == 1 ? 1.0 : q == 3 ? -1.0 : 0.0;
        } else {
            c = std::cos(degrees * std::numbers::pi / 180.0);
            s = std::sin(degrees * std::numbers::pi / 180.0);
        }
    }
    [[nodiscard]] WorldCoord operator()(WorldCoord p) const { return {p.x * c - p.y * s, p.x * s + p.y * c}; }
    [[nodiscard]] WorldCoord inverse(WorldCoord p) const { return {p.x * c + p.y * s, p.y * c - p.x * s}; }
};
} // namespace

Result<void> MapObject::validate() const {
    const auto finite = [](f64 v) { return std::isfinite(v); };
    if (shape > MapObjectShape::Tile) {
        return makeError(ErrorCode::InvalidArgument, "unknown object shape", name);
    }
    if (!finite(position.x) || !finite(position.y) || !finite(width) || !finite(height) || !finite(rotation) || width < 0.0 || height < 0.0) {
        return makeError(ErrorCode::InvalidArgument, "object geometry must be finite and not negative", name);
    }
    if (!std::all_of(points.begin(), points.end(), [&](WorldCoord p) { return finite(p.x) && finite(p.y); })) {
        return makeError(ErrorCode::InvalidArgument, "object points must be finite", name);
    }
    if ((shape == MapObjectShape::Polygon && points.size() < 3) || (shape == MapObjectShape::Polyline && points.size() < 2)) {
        return makeError(ErrorCode::InvalidArgument, "object has too few points", name);
    }
    if (shape == MapObjectShape::Tile && !tile.id.isValid()) {
        return makeError(ErrorCode::InvalidArgument, "tile object has no tile", name);
    }
    return {};
}

WorldRect MapObject::bounds() const noexcept {
    const Rotation rot(rotation);
    f64 x0 = std::numeric_limits<f64>::max();
    f64 y0 = x0;
    f64 x1 = -x0;
    f64 y1 = -x0;
    const auto add = [&](WorldCoord p) {
        x0 = std::min(x0, p.x);
        y0 = std::min(y0, p.y);
        x1 = std::max(x1, p.x);
        y1 = std::max(y1, p.y);
    };
    switch (shape) {
    case MapObjectShape::Point: add({0, 0}); break;
    case MapObjectShape::Rectangle:
    case MapObjectShape::Tile:
        add(rot({0, 0}));
        add(rot({width, 0}));
        add(rot({0, height}));
        add(rot({width, height}));
        break;
    case MapObjectShape::Ellipse: {
        const WorldCoord m = rot({width * 0.5, height * 0.5});
        const f64 ex = std::hypot(width * 0.5 * rot.c, height * 0.5 * rot.s);
        const f64 ey = std::hypot(width * 0.5 * rot.s, height * 0.5 * rot.c);
        add({m.x - ex, m.y - ey});
        add({m.x + ex, m.y + ey});
        break;
    }
    case MapObjectShape::Polygon:
    case MapObjectShape::Polyline:
        for (const WorldCoord p : points) {
            add(rot(p));
        }
        break;
    }
    return x0 > x1 ? WorldRect{position.x, position.y, 0, 0} : WorldRect{position.x + x0, position.y + y0, x1 - x0, y1 - y0};
}

bool MapObject::contains(WorldCoord p) const noexcept {
    const WorldCoord q = Rotation(rotation).inverse(p - position);
    switch (shape) {
    case MapObjectShape::Rectangle:
    case MapObjectShape::Tile: return q.x >= 0 && q.y >= 0 && q.x < width && q.y < height;
    case MapObjectShape::Ellipse: {
        if (width <= 0.0 || height <= 0.0) {
            return false;
        }
        const f64 dx = q.x / width * 2.0 - 1.0;
        const f64 dy = q.y / height * 2.0 - 1.0;
        return dx * dx + dy * dy < 1.0;
    }
    case MapObjectShape::Polygon: {
        bool inside = false;
        for (usize i = 0, j = points.size() - 1; i < points.size(); j = i++) {
            const WorldCoord a = points[i];
            const WorldCoord b = points[j];
            if ((a.y > q.y) != (b.y > q.y) && q.x < (b.x - a.x) * (q.y - a.y) / (b.y - a.y) + a.x) {
                inside = !inside;
            }
        }
        return inside;
    }
    case MapObjectShape::Point:
    case MapObjectShape::Polyline: break;
    }
    return false;
}

Result<ObjectLayer> ObjectLayer::restore(std::vector<MapObject> objects) {
    for (const MapObject& o : objects) {
        if (!o.id.valid() || o.id.value == std::numeric_limits<u32>::max()) {
            return makeError(ErrorCode::ValidationFailed, "object id is not valid", o.name);
        }
        if (auto r = o.validate(); !r) {
            return r.failure();
        }
    }
    ObjectLayer l;
    l.m_objects = std::move(objects);
    return l;
}
const MapObject* ObjectLayer::find(MapObjectId id) const noexcept {
    const auto it = std::find_if(m_objects.begin(), m_objects.end(), [&](const MapObject& o) { return o.id == id; });
    return it == m_objects.end() ? nullptr : &*it;
}
const MapObject* ObjectLayer::find(std::string_view name) const noexcept {
    const auto it = std::find_if(m_objects.begin(), m_objects.end(), [&](const MapObject& o) { return o.name == name; });
    return it == m_objects.end() ? nullptr : &*it;
}

// --- ChunkManager ---------------------------------------------------------------------------
Result<const TileChunk*> ChunkManager::request(ChunkCoord c) {
    if (const TileChunk* k = m_storage.find(c)) {
        return k;
    }
    const auto loaded = m_source.load(c, m_storage);
    if (!loaded) {
        return loaded.failure();
    }
    return *loaded ? m_storage.find(c) : nullptr;
}

Result<usize> ChunkManager::requestRegion(const TileRegion& region) {
    if (region.empty()) {
        return usize{0};
    }
    if (!region.supported()) {
        return makeError(ErrorCode::OutOfRange, "region is outside the supported coordinates");
    }
    const ChunkCoord lo = m_storage.chunkOf({region.x, region.y});
    const ChunkCoord hi = m_storage.chunkOf({static_cast<i32>(region.right() - 1), static_cast<i32>(region.bottom() - 1)});
    usize loaded = 0;
    for (i32 y = lo.y; y <= hi.y; ++y) {
        for (i32 x = lo.x; x <= hi.x; ++x) {
            if (m_storage.find({x, y}) != nullptr) {
                continue;
            }
            const auto r = request({x, y});
            if (!r) {
                return r.failure();
            }
            loaded += *r != nullptr ? 1u : 0u;
        }
    }
    return loaded;
}

Result<usize> ChunkManager::flush() {
    std::vector<ChunkCoord> dirty;
    m_storage.forEachChunk([&](const TileChunk& k) {
        if (k.state() == ChunkState::Dirty || k.empty()) {
            dirty.push_back(k.coord());
        }
    });
    for (const ChunkCoord c : dirty) {
        const TileChunk& k = *m_storage.find(c);
        if (auto r = k.empty() ? m_source.remove(c) : m_source.save(k); !r) {
            return r.failure();
        }
        if (k.empty()) {
            m_storage.eraseChunk(c);
        } else {
            m_storage.clearDirty(c);
        }
    }
    return dirty.size();
}

Result<void> ChunkManager::unload(ChunkCoord c) {
    const TileChunk* k = m_storage.find(c);
    if (k == nullptr) {
        return {};
    }
    if (k->state() == ChunkState::Dirty) {
        if (auto r = k->empty() ? m_source.remove(c) : m_source.save(*k); !r) {
            return r;
        }
    }
    m_storage.eraseChunk(c);
    return {};
}

Result<usize> ChunkManager::unloadOutside(const TileRegion& region) {
    std::vector<ChunkCoord> outside;
    m_storage.forEachChunk([&](const TileChunk& k) {
        if (k.region().intersected(region).empty()) {
            outside.push_back(k.coord());
        }
    });
    for (const ChunkCoord c : outside) {
        if (auto r = unload(c); !r) {
            return r.failure();
        }
    }
    return outside.size();
}

} // namespace tiloryta
