#include <array>
#include <charconv>

#include <axiontela/io/FileIo.hpp>
#include <compressoryta/Compressoryta.hpp>

#include <tiloryta/interop/TiledJson.hpp>

#include "core/Internal.hpp"
#include "io/JsonSupport.hpp"

namespace tiloryta::inline TILORYTA_ABI_NAMESPACE {
namespace {

using detail::Array;
using detail::JsonReader;
using detail::Object;
using detail::Value;
using Keys = std::initializer_list<std::string_view>;

constexpr u32 kFlipX = 0x8000'0000u;
constexpr u32 kFlipY = 0x4000'0000u;
constexpr u32 kDiagonal = 0x2000'0000u;
constexpr u32 kHexRotate = 0x1000'0000u;

std::string at(const std::string& where, usize i) { return where + "[" + std::to_string(i) + "]"; }

// Tiled 는 대각선 → 좌우 → 상하 순서로 뒤집는다. 같은 모습의 TileTransform 을 찾는다
TileTransform transformOf(u32 gid) {
    const auto tiled = [&](Vec2 p) {
        if ((gid & kDiagonal) != 0) {
            std::swap(p.x, p.y);
        }
        return Vec2{(gid & kFlipX) != 0 ? 1.0f - p.x : p.x, (gid & kFlipY) != 0 ? 1.0f - p.y : p.y};
    };
    for (u8 bits = 0; bits < 8; ++bits) {
        const TileTransform t{bits};
        if (t.apply({0, 0}) == tiled({0, 0}) && t.apply({1, 0}) == tiled({1, 0})) {
            return t;
        }
    }
    return {};
}

class Importer {
public:
    JsonReader r;
    ImportReport report;

    // known: 옮기는 필드, silent: 편집기만 쓰는 필드 (버전 등). 나머지는 경고
    void fields(const Object& o, Keys known, Keys silent, const std::string& where) {
        for (const auto& [key, value] : o) {
            const auto in = [&](Keys k) { return std::find(k.begin(), k.end(), key) != k.end(); };
            if (!in(known) && !in(silent)) {
                report.warn("'" + key + "' is not supported and was ignored", where);
            }
        }
    }
    void properties(const Value* v, Properties& out, const std::string& where) {
        for (const Value& e : r.array(v, where, true)) {
            const Object& o = r.anyObject(&e, where);
            const std::string name = r.string(o.find("name"), where + ".name");
            const std::string type = o.find("type") == nullptr ? "string" : r.string(o.find("type"), where + ".type");
            const Value* value = o.find("value");
            PropertyValue pv;
            if (type == "bool") {
                pv = r.boolean(value, false, where + "." + name);
            } else if (type == "int" || type == "object") {
                pv = r.integer<i64>(value, where + "." + name);
            } else if (type == "float") {
                pv = r.number(value, where + "." + name);
            } else if (value != nullptr && value->isString()) {
                pv = r.string(value, where + "." + name);
            } else {
                report.warn("property '" + name + "' of type '" + type + "' is not supported and was ignored", where);
                continue;
            }
            if (auto ok = out.set(name, std::move(pv)); !ok) {
                report.warn("property '" + name + "' was ignored: " + ok.error().message, where);
            }
        }
    }
    // Tiled 의 class 는 "class" 속성으로 남긴다
    void className(const Object& o, Properties& out, const std::string& where) {
        const std::string c = r.stringOr(o.find("class"), where + ".class");
        if (c.empty()) {
            return;
        }
        if (out.find("class") != nullptr) {
            report.warn("class '" + c + "' was ignored because a property has the same name", where);
        } else {
            static_cast<void>(out.set("class", PropertyValue(c)));
        }
    }

    // --- 타일셋 ---
    TileCollision collision(const Object& group, SizeU size, const std::string& where) {
        std::vector<RectF> rects;
        std::vector<std::vector<Vec2>> polygons;
        const f32 w = static_cast<f32>(size.width);
        const f32 h = static_cast<f32>(size.height);
        for (const Value& e : r.array(group.find("objects"), where + ".objects", true)) {
            const Object& o = r.anyObject(&e, where);
            const f32 x = static_cast<f32>(r.numberOr(o.find("x"), 0, where));
            const f32 y = static_cast<f32>(r.numberOr(o.find("y"), 0, where));
            const f32 ow = static_cast<f32>(r.numberOr(o.find("width"), 0, where));
            const f32 oh = static_cast<f32>(r.numberOr(o.find("height"), 0, where));
            if (o.find("properties") != nullptr) {
                report.warn("properties of a collision shape are not supported", where);
            }
            if (r.numberOr(o.find("rotation"), 0, where) != 0) {
                report.warn("a rotated collision shape was ignored", where);
            } else if (const Value* p = o.find("polygon")) {
                std::vector<Vec2> points;
                for (const Value& q : r.array(p, where)) {
                    const Object& qo = r.anyObject(&q, where);
                    points.push_back({(x + static_cast<f32>(r.number(qo.find("x"), where))) / w, (y + static_cast<f32>(r.number(qo.find("y"), where))) / h});
                }
                polygons.push_back(std::move(points));
            } else if (o.find("polyline") != nullptr || r.boolean(o.find("ellipse"), false, where) || r.boolean(o.find("point"), false, where) || ow <= 0 || oh <= 0) {
                report.warn("only rectangle and polygon collision shapes are supported; a shape was ignored", where);
            } else {
                rects.push_back({x / w, y / h, ow / w, oh / h});
            }
        }
        TileCollision c;
        if (rects.empty() && polygons.size() == 1) {
            c = TileCollision::fromPolygon(std::move(polygons[0]));
        } else if (!rects.empty()) {
            const bool full = std::any_of(rects.begin(), rects.end(), [](const RectF& k) { return k.x <= 0 && k.y <= 0 && k.x + k.width >= 1 && k.y + k.height >= 1; });
            c = full ? TileCollision::full() : TileCollision::fromRects(std::move(rects));
            if (!polygons.empty()) {
                report.warn("a tile with both rectangle and polygon collision keeps only the rectangles", where);
            }
        } else if (polygons.size() > 1) {
            report.warn("a tile can have one collision polygon; all of its polygons were ignored", where);
        }
        if (auto ok = c.validate(); !ok) {
            report.warn("collision shape was ignored: " + ok.error().message, where);
            return {};
        }
        return c;
    }

    Result<std::shared_ptr<const Tileset>> tileset(const Object& o, TilesetId id, const std::string& where) {
        TilesetDescriptor d;
        d.id = id;
        d.name = r.string(o.find("name"), where + ".name");
        fields(o, {"name", "image", "imagewidth", "imageheight", "tilewidth", "tileheight", "margin", "spacing", "columns", "tilecount", "tiles", "properties", "class", "firstgid"},
               {"type", "version", "tiledversion", "source", "backgroundcolor", "transformations"}, where);
        d.tileSize = {r.integer<u32>(o.find("tilewidth"), where + ".tilewidth"), r.integer<u32>(o.find("tileheight"), where + ".tileheight")};
        d.margin = r.integerOr<u32>(o.find("margin"), 0, where + ".margin");
        d.spacing = r.integerOr<u32>(o.find("spacing"), 0, where + ".spacing");
        properties(o.find("properties"), d.properties, where + ".properties");
        className(o, d.properties, where);
        const u32 count = r.integer<u32>(o.find("tilecount"), where + ".tilecount");
        const u32 columns = r.integerOr<u32>(o.find("columns"), 0, where + ".columns");
        const Value* image = o.find("image");
        if (r.failed()) {
            return r.failure();
        }
        if (count > TileId::kMaxLocal || d.tileSize.empty()) {
            return makeError(ErrorCode::OutOfRange, "tileset size is not valid", where);
        }
        std::vector<TextureRef> textures;
        std::vector<TileDefinition> tiles;
        bool grid = false;
        if (image != nullptr) {
            const SizeU size{r.integerOr<u32>(o.find("imagewidth"), 0, where + ".imagewidth"), r.integerOr<u32>(o.find("imageheight"), 0, where + ".imageheight")};
            textures.push_back({r.string(image, where + ".image"), size});
            if (r.failed()) {
                return r.failure();
            }
            if (columns == 0) {
                return makeError(ErrorCode::ParseError, "columns must be at least 1", where);
            }
            // 우리 Grid 규칙으로 같은 배열이 나오는가. 아니면 자리를 직접 적는다 (번호가 밀리지 않게)
            TilesetBuilder probe(d);
            const auto n = size.empty() ? Result<u32>(makeError(ErrorCode::InvalidArgument, "")) : probe.setGridTexture(textures[0]);
            grid = n && *n == count && (size.width + d.spacing - 2 * d.margin) / (d.tileSize.width + d.spacing) == columns;
            if (!grid) {
                for (u32 i = 0; i < count; ++i) {
                    const u64 x = d.margin + u64{i % columns} * (d.tileSize.width + d.spacing);
                    const u64 y = d.margin + u64{i / columns} * (d.tileSize.height + d.spacing);
                    if (x > 0xFFFF'0000u || y > 0xFFFF'0000u) {
                        return makeError(ErrorCode::OutOfRange, "tileset size is not valid", where);
                    }
                    TileDefinition t;
                    t.id = TileId{i};
                    t.sprite = {0, {static_cast<u32>(x), static_cast<u32>(y), d.tileSize.width, d.tileSize.height}, 0};
                    t.size = d.tileSize;
                    tiles.push_back(std::move(t));
                }
                d.kind = TilesetKind::Atlas;
                d.margin = d.spacing = 0;
            }
        } else {
            d.kind = TilesetKind::Images;
        }
        TilesetBuilder b(d);
        if (grid) {
            if (auto ok = b.setGridTexture(textures[0]); !ok) {
                return ok.failure();
            }
        }
        for (const Value& e : r.array(o.find("tiles"), where + ".tiles", true)) {
            const Object& t = r.anyObject(&e, where + ".tiles");
            const u32 local = r.integer<u32>(t.find("id"), where + ".tiles.id");
            const std::string w = where + " tile " + std::to_string(local);
            fields(t, {"id", "type", "class", "properties", "animation", "objectgroup", "image", "imagewidth", "imageheight", "x", "y", "width", "height"}, {}, w);
            TileDescriptor info;
            info.metadata.category = t.find("class") != nullptr ? r.string(t.find("class"), w) : r.stringOr(t.find("type"), w);
            properties(t.find("properties"), info.properties.custom, w + ".properties");
            for (const Value& f : r.array(t.find("animation"), w + ".animation", true)) {
                const Object& fo = r.anyObject(&f, w + ".animation");
                info.animation.frames.push_back({r.integer<u32>(fo.find("tileid"), w + ".animation"), r.integer<u32>(fo.find("duration"), w + ".animation")});
            }
            SizeU size = d.tileSize;
            SpriteRef sprite;
            if (d.kind == TilesetKind::Images) {
                const SizeU full{r.integer<u32>(t.find("imagewidth"), w + ".imagewidth"), r.integer<u32>(t.find("imageheight"), w + ".imageheight")};
                sprite.texture = static_cast<u32>(textures.size());
                sprite.rect = {r.integerOr<u32>(t.find("x"), 0, w), r.integerOr<u32>(t.find("y"), 0, w), r.integerOr<u32>(t.find("width"), full.width, w),
                               r.integerOr<u32>(t.find("height"), full.height, w)};
                size = {sprite.rect.width, sprite.rect.height};
                textures.push_back({r.string(t.find("image"), w + ".image"), full});
            }
            if (const Value* g = t.find("objectgroup"); g != nullptr && !size.empty()) {
                info.properties.collision = collision(r.anyObject(g, w), size, w);
            }
            if (r.failed()) {
                return r.failure();
            }
            if (local > TileId::kMaxLocal) {
                return makeError(ErrorCode::OutOfRange, "tile number is too large", w);
            }
            if (grid) {
                if (auto ok = b.describeTile(local, std::move(info)); !ok) {
                    return ok.failure();
                }
                continue;
            }
            if (d.kind == TilesetKind::Images) {
                tiles.push_back({TileId{local}, std::move(info.metadata), sprite, size, std::move(info.properties), std::move(info.animation)});
            } else if (local < tiles.size()) {
                tiles[local].metadata = std::move(info.metadata);
                tiles[local].properties = std::move(info.properties);
                tiles[local].animation = std::move(info.animation);
            } else {
                return makeError(ErrorCode::NotFound, "tile number does not exist: " + std::to_string(local), where);
            }
        }
        if (r.failed()) {
            return r.failure();
        }
        if (!grid) {
            std::sort(tiles.begin(), tiles.end(), [](const TileDefinition& a, const TileDefinition& c) { return a.id < c.id; });
            if (auto ok = b.restore(std::move(textures), std::move(tiles)); !ok) {
                return ok.failure();
            }
        }
        return b.build();
    }

    // --- 맵 ---
    struct SetRange {
        u32 first = 0;
        TilesetId id{};
        std::shared_ptr<const Tileset> tileset;
    };
    std::vector<SetRange> sets;
    GridLayout layout;
    u64 cellsLeft = 0;

    TileInstance fromGid(u32 raw, const std::string& where) {
        TileInstance t;
        u32 gid = raw & ~(kFlipX | kFlipY | kDiagonal | kHexRotate);
        const u32 flags = raw & ~gid;
        if (gid == 0) {
            return t;
        }
        const SetRange* set = nullptr;
        for (const SetRange& s : sets) {
            if (s.first <= gid) {
                set = &s;
            }
        }
        if (set == nullptr || gid - set->first > TileId::kMaxLocal || set->tileset->find(gid - set->first) == nullptr) {
            report.warn("a cell uses a tile that is in no tileset; it was left empty", where);
            return t;
        }
        t.id = TileId::make(set->id, gid - set->first);
        const bool hex = layout.type == GridType::Hexagonal;
        if ((hex && (flags & (kDiagonal | kHexRotate)) != 0) || (flags & kHexRotate) != 0) {
            report.warn("60 and 120 degree tile rotation is not supported and was ignored", where);
            t.transform = transformOf(flags & (kFlipX | kFlipY));
        } else {
            t.transform = transformOf(flags);
        }
        return t;
    }
    Result<std::vector<u8>> decodeData(const std::string& text, const std::string& compression, u64 cells, const std::string& where) {
        std::vector<u8> raw;
        raw.reserve(text.size() / 4 * 3);
        u32 acc = 0;
        int bits = 0;
        for (const char c : text) {
            u32 v = 0;
            if (c >= 'A' && c <= 'Z') {
                v = static_cast<u32>(c - 'A');
            } else if (c >= 'a' && c <= 'z') {
                v = static_cast<u32>(c - 'a') + 26;
            } else if (c >= '0' && c <= '9') {
                v = static_cast<u32>(c - '0') + 52;
            } else if (c == '+') {
                v = 62;
            } else if (c == '/') {
                v = 63;
            } else if (c == '=' || c == '\n' || c == '\r' || c == ' ') {
                continue;
            } else {
                return makeError(ErrorCode::ParseError, "layer data is not valid base64", where);
            }
            acc = (acc << 6) | v;
            bits += 6;
            if (bits >= 8) {
                bits -= 8;
                raw.push_back(static_cast<u8>(acc >> bits));
            }
        }
        if (compression.empty()) {
            return raw;
        }
        compressoryta::DecompressionOptions o;
        if (compression == "gzip") {
            o.format = compressoryta::CompressionFormat::Gzip;
        } else if (compression == "zlib") {
            o.format = compressoryta::CompressionFormat::Zlib;
        } else if (compression == "zstd") {
            o.format = compressoryta::CompressionFormat::Zstd;
        } else {
            return makeError(ErrorCode::Unsupported, "layer compression '" + compression + "' is not supported", where);
        }
        o.expectedSize = cells * 4;
        o.limits.maxOutputSize = cells * 4;
        const auto out = compressoryta::decompress(std::as_bytes(std::span(raw)), o);
        if (!out) {
            return makeError(ErrorCode::ParseError, "layer data cannot be decompressed: " + out.error().message, where);
        }
        const auto* p = reinterpret_cast<const u8*>(out->data());
        return std::vector<u8>(p, p + out->size());
    }
    // data 를 영역에 쓴다
    Result<void> cells(const Value* data, const std::string& encoding, const std::string& compression, const TileRegion& region, Tilemap& map, LayerId id, const std::string& where) {
        const u64 n = region.cellCount();
        if (n > cellsLeft) {
            return makeError(ErrorCode::OutOfRange, "the map has more cells than the limit", where);
        }
        cellsLeft -= n;
        std::vector<TileInstance> tiles;
        if (encoding == "base64") {
            auto bytes = decodeData(r.string(data, where + ".data"), compression, n, where);
            if (!bytes) {
                return bytes.failure();
            }
            if (bytes->size() != n * 4) {
                return makeError(ErrorCode::ParseError, "layer data has the wrong size", where);
            }
            tiles.reserve(static_cast<usize>(n));
            for (usize i = 0; i < bytes->size(); i += 4) {
                const auto b = [&](usize k) { return u32{(*bytes)[i + k]} << (8 * k); };
                tiles.push_back(fromGid(b(0) | b(1) | b(2) | b(3), where));
            }
        } else if (encoding.empty() || encoding == "csv") {
            const Array& a = r.array(data, where + ".data");
            if (!r.failed() && a.size() != n) {
                return makeError(ErrorCode::ParseError, "layer data has the wrong size", where);
            }
            tiles.reserve(a.size());
            for (const Value& v : a) {
                tiles.push_back(fromGid(r.integer<u32>(&v, where + ".data"), where));
            }
        } else {
            return makeError(ErrorCode::Unsupported, "layer encoding '" + encoding + "' is not supported", where);
        }
        if (r.failed()) {
            return r.failure();
        }
        auto ok = map.writeRegion(id, region, tiles);
        return ok ? Result<void>() : ok.failure();
    }

    // Tiled 의 등각 맵은 객체 좌표를 타일 높이 단위의 비스듬한 축으로 적는다 → 월드 좌표로 바꾼다
    WorldCoord toWorld(f64 x, f64 y) const {
        if (layout.type != GridType::Isometric) {
            return {x, y};
        }
        const f64 tx = x / layout.tileHeight;
        const f64 ty = y / layout.tileHeight;
        return {(tx - ty) * layout.tileWidth * 0.5, (tx + ty) * layout.tileHeight * 0.5};
    }
    MapObject object(const Object& o, const std::string& where) {
        fields(o, {"id", "name", "type", "class", "x", "y", "width", "height", "rotation", "visible", "point", "ellipse", "polygon", "polyline", "gid", "properties", "text", "template"}, {},
               where);
        const bool iso = layout.type == GridType::Isometric;
        MapObject m;
        m.id.value = r.integerOr<u32>(o.find("id"), 0, where + ".id");
        m.name = r.stringOr(o.find("name"), where + ".name");
        m.type = o.find("class") != nullptr ? r.string(o.find("class"), where) : r.stringOr(o.find("type"), where);
        const f64 x = r.numberOr(o.find("x"), 0, where + ".x");
        const f64 y = r.numberOr(o.find("y"), 0, where + ".y");
        m.position = toWorld(x, y);
        m.width = r.numberOr(o.find("width"), 0, where + ".width");
        m.height = r.numberOr(o.find("height"), 0, where + ".height");
        m.rotation = r.numberOr(o.find("rotation"), 0, where + ".rotation");
        m.visible = r.boolean(o.find("visible"), true, where + ".visible");
        properties(o.find("properties"), m.properties, where + ".properties");
        if (o.find("template") != nullptr) {
            report.warn("object templates are not supported; only the values stored in the map were read", where);
        }
        if (o.find("text") != nullptr) {
            report.warn("text objects are read as rectangles", where);
        }
        const Value* points = o.find("polygon") != nullptr ? o.find("polygon") : o.find("polyline");
        if (points != nullptr) {
            m.shape = o.find("polygon") != nullptr ? MapObjectShape::Polygon : MapObjectShape::Polyline;
            m.width = m.height = 0;
            for (const Value& p : r.array(points, where)) {
                const Object& po = r.anyObject(&p, where);
                m.points.push_back(toWorld(r.number(po.find("x"), where), r.number(po.find("y"), where)));
            }
        } else if (const Value* gid = o.find("gid")) {
            m.shape = MapObjectShape::Tile;
            m.tile = fromGid(r.integer<u32>(gid, where + ".gid"), where);
            if (m.tile.id.isEmpty()) {
                m.shape = MapObjectShape::Rectangle;
            }
            // Tiled 의 기준점은 왼쪽 아래 (등각은 아래 가운데). 회전도 그 점이 기준이다
            const f64 dx = iso ? -m.width * 0.5 : 0.0;
            const f64 dy = -m.height;
            const f64 a = m.rotation * 3.14159265358979323846 / 180.0;
            const bool turned = m.rotation != 0;
            m.position.x += turned ? dx * std::cos(a) - dy * std::sin(a) : dx;
            m.position.y += turned ? dx * std::sin(a) + dy * std::cos(a) : dy;
        } else if (r.boolean(o.find("point"), false, where)) {
            m.shape = MapObjectShape::Point;
            m.width = m.height = 0;
        } else if (r.boolean(o.find("ellipse"), false, where)) {
            m.shape = MapObjectShape::Ellipse;
            if (iso) {
                report.warn("ellipses on isometric maps keep their size but not their skewed shape", where);
            }
        } else if (m.width == 0 && m.height == 0) {
            m.shape = MapObjectShape::Point;
        } else if (iso) { // 비스듬한 사각형
            m.shape = MapObjectShape::Polygon;
            m.points = {{0, 0}, toWorld(m.width, 0), toWorld(m.width, m.height), toWorld(0, m.height)};
            m.width = m.height = 0;
        } else {
            m.shape = MapObjectShape::Rectangle;
        }
        return m;
    }

    Result<void> layers(const Array& list, LayerId parent, Tilemap& map, const std::string& where, int depth) {
        if (depth > 64) {
            return makeError(ErrorCode::OutOfRange, "layers are nested too deeply", where);
        }
        usize index = 0;
        for (const Value& e : list) {
            const Object& o = r.anyObject(&e, where);
            const std::string name = r.stringOr(o.find("name"), where + ".name");
            const std::string w = at(where, index++) + " '" + name + "'";
            const std::string type = r.string(o.find("type"), w + ".type");
            fields(o, {"name", "type", "visible", "locked", "opacity", "offsetx", "offsety", "parallaxx", "parallaxy", "properties", "class", "data", "chunks", "encoding", "compression", "width",
                       "height", "layers", "objects", "image", "imagewidth", "imageheight", "repeatx", "repeaty", "id"},
                   {"startx", "starty", "x", "y", "draworder"}, w);
            Result<LayerId> id = makeError(ErrorCode::Unsupported, "layer type '" + type + "' is not supported", w);
            if (type == "tilelayer") {
                id = map.addTileLayer(name, parent);
            } else if (type == "objectgroup") {
                id = map.addObjectLayer(name, parent);
            } else if (type == "group") {
                id = map.addGroupLayer(name, parent);
            } else if (type == "imagelayer") {
                ImageLayer image;
                image.source = r.stringOr(o.find("image"), w + ".image");
                image.size = {r.integerOr<u32>(o.find("imagewidth"), 0, w), r.integerOr<u32>(o.find("imageheight"), 0, w)};
                image.repeatX = r.boolean(o.find("repeatx"), false, w);
                image.repeatY = r.boolean(o.find("repeaty"), false, w);
                id = map.addImageLayer(name, std::move(image), parent);
            }
            if (!id) {
                return id.failure();
            }
            if (type == "tilelayer") {
                const std::string encoding = r.stringOr(o.find("encoding"), w + ".encoding");
                const std::string compression = r.stringOr(o.find("compression"), w + ".compression");
                if (const Value* chunks = o.find("chunks")) {
                    for (const Value& c : r.array(chunks, w + ".chunks")) {
                        const Object& co = r.anyObject(&c, w + ".chunks");
                        const TileRegion region{r.integer<i32>(co.find("x"), w), r.integer<i32>(co.find("y"), w), r.integer<u32>(co.find("width"), w), r.integer<u32>(co.find("height"), w)};
                        if (r.failed()) {
                            return r.failure();
                        }
                        if (auto ok = cells(co.find("data"), encoding, compression, region, map, *id, w); !ok) {
                            return ok;
                        }
                    }
                } else {
                    const TileRegion region{0, 0, r.integer<u32>(o.find("width"), w + ".width"), r.integer<u32>(o.find("height"), w + ".height")};
                    if (r.failed()) {
                        return r.failure();
                    }
                    if (auto ok = cells(o.find("data"), encoding, compression, region, map, *id, w); !ok) {
                        return ok;
                    }
                }
            } else if (type == "objectgroup") {
                usize n = 0;
                for (const Value& v : r.array(o.find("objects"), w + ".objects", true)) {
                    MapObject m = object(r.anyObject(&v, w), at(w + ".objects", n++));
                    if (r.failed()) {
                        return r.failure();
                    }
                    if (auto ok = map.addObject(*id, std::move(m)); !ok) {
                        return makeError(ok.error().code, ok.error().message, at(w + ".objects", n - 1));
                    }
                }
            } else if (type == "group") {
                if (auto ok = layers(r.array(o.find("layers"), w + ".layers", true), *id, map, w + ".layers", depth + 1); !ok) {
                    return ok;
                }
            }
            LayerInfo info = map.layer(*id)->info();
            info.visible = r.boolean(o.find("visible"), true, w + ".visible");
            info.locked = r.boolean(o.find("locked"), false, w + ".locked");
            info.opacity = static_cast<f32>(r.numberOr(o.find("opacity"), 1, w + ".opacity"));
            info.offset = {static_cast<f32>(r.numberOr(o.find("offsetx"), 0, w)), static_cast<f32>(r.numberOr(o.find("offsety"), 0, w))};
            info.parallax = {static_cast<f32>(r.numberOr(o.find("parallaxx"), 1, w)), static_cast<f32>(r.numberOr(o.find("parallaxy"), 1, w))};
            properties(o.find("properties"), info.properties, w + ".properties");
            className(o, info.properties, w);
            if (r.failed()) {
                return r.failure();
            }
            if (auto ok = map.updateLayer(std::move(info)); !ok) {
                return ok;
            }
        }
        return r.failed() ? Result<void>(r.failure()) : Result<void>();
    }

    Result<TiledMap> map(const Object& o, const TiledImportOptions& options) {
        fields(o, {"type", "orientation", "width", "height", "tilewidth", "tileheight", "infinite", "layers", "tilesets", "properties", "class", "backgroundcolor", "staggeraxis", "staggerindex",
                   "hexsidelength", "renderorder"},
               {"version", "tiledversion", "nextlayerid", "nextobjectid", "compressionlevel", "editorsettings", "parallaxoriginx", "parallaxoriginy"}, "map");
        cellsLeft = options.maxCells;
        TilemapDescriptor d;
        d.settings.chunkSize = options.chunkSize;
        const std::string orientation = r.string(o.find("orientation"), "orientation");
        layout.tileWidth = r.integer<u32>(o.find("tilewidth"), "tilewidth");
        layout.tileHeight = r.integer<u32>(o.find("tileheight"), "tileheight");
        if (orientation == "isometric") {
            layout.type = GridType::Isometric;
        } else if (orientation == "hexagonal") {
            layout.type = GridType::Hexagonal;
            const bool pointy = r.string(o.find("staggeraxis"), "staggeraxis") == "y";
            layout.hexOrientation = pointy ? HexOrientation::PointyTop : HexOrientation::FlatTop;
            layout.hexOffset = r.string(o.find("staggerindex"), "staggerindex") == "even" ? HexOffset::Even : HexOffset::Odd;
            const f64 side = r.numberOr(o.find("hexsidelength"), 0, "hexsidelength");
            if (side * 2.0 != (pointy ? layout.tileHeight : layout.tileWidth)) {
                report.warn("hexsidelength is not half the tile size; the hexagons are read as regular ones", "map");
            }
        } else if (orientation != "orthogonal" && !r.failed()) {
            return makeError(ErrorCode::Unsupported, "map orientation '" + orientation + "' is not supported");
        }
        if (const std::string order = r.stringOr(o.find("renderorder"), "renderorder"); !order.empty() && order != "right-down") {
            report.warn("render order '" + order + "' is not supported; right-down is used", "map");
        }
        for (const std::string_view key : {"parallaxoriginx", "parallaxoriginy"}) {
            if (r.numberOr(o.find(key), 0, std::string(key)) != 0) {
                report.warn("the parallax origin is not supported and was ignored", "map");
            }
        }
        d.layout = layout;
        if (!r.boolean(o.find("infinite"), false, "infinite")) {
            d.bounds.region = TileRegion{0, 0, r.integer<u32>(o.find("width"), "width"), r.integer<u32>(o.find("height"), "height")};
        }
        if (std::string c = r.stringOr(o.find("backgroundcolor"), "backgroundcolor"); !c.empty()) {
            u32 v = 0;
            const char* end = c.data() + c.size();
            const auto p = std::from_chars(c.data() + 1, end, v, 16);
            if (c[0] != '#' || (c.size() != 7 && c.size() != 9) || p.ec != std::errc{} || p.ptr != end) {
                report.warn("background color is not valid and was ignored", "map");
            } else {
                d.settings.background = Color{static_cast<u8>(v >> 16), static_cast<u8>(v >> 8), static_cast<u8>(v), c.size() == 9 ? static_cast<u8>(v >> 24) : u8{255}};
            }
        }
        properties(o.find("properties"), d.properties, "properties");
        className(o, d.properties, "map");
        if (r.failed()) {
            return r.failure();
        }
        auto map = Tilemap::create(std::move(d));
        if (!map) {
            return map.failure();
        }
        TiledMap out{std::move(*map), {}, {}};
        u32 next = options.firstTilesetId.value;
        usize n = 0;
        for (const Value& v : r.array(o.find("tilesets"), "tilesets", true)) {
            const std::string w = at("tilesets", n++);
            const Object& t = r.anyObject(&v, w);
            const u32 first = r.integer<u32>(t.find("firstgid"), w + ".firstgid");
            if (next > TilesetId::kMax) {
                return makeError(ErrorCode::OutOfRange, "too many tilesets", w);
            }
            const TilesetId id{static_cast<u16>(next++)};
            std::string source;
            Result<std::shared_ptr<const Tileset>> set = makeError(ErrorCode::ParseError, "", w);
            if (t.find("source") != nullptr && t.find("name") == nullptr) {
                source = r.string(t.find("source"), w + ".source");
                if (!options.openTileset) {
                    return makeError(ErrorCode::NotFound, "the map uses an external tileset; set TiledImportOptions::openTileset", source);
                }
                auto text = options.openTileset(source);
                if (!text) {
                    return text.failure();
                }
                if (const usize b = text->find_first_not_of(" \t\r\n\xEF\xBB\xBF"); b != std::string::npos && (*text)[b] == '<') {
                    return makeError(ErrorCode::Unsupported, "TSX tilesets are not supported; export the tileset as JSON", source);
                }
                auto root = detail::parseJson(*text);
                if (!root) {
                    return makeError(root.error().code, root.error().message, source);
                }
                set = tileset(r.anyObject(&*root, w), id, w);
            } else {
                set = tileset(t, id, w);
            }
            if (!set) {
                return set.failure();
            }
            if (!sets.empty() && sets.back().first >= first) {
                return makeError(ErrorCode::ParseError, "tilesets are not in firstgid order", w);
            }
            sets.push_back({first, id, *set});
            out.tilesets.push_back(*set);
            if (auto ok = out.map.addTilesetReference({id, (*set)->name(), source}); !ok) {
                return ok.failure();
            }
        }
        if (auto ok = layers(r.array(o.find("layers"), "layers"), {}, out.map, "layers", 0); !ok) {
            return ok.failure();
        }
        out.map.trimEmptyChunks();
        out.map.clearDirty();
        out.report = std::move(report);
        return out;
    }
};

} // namespace

Result<TiledTileset> importTiledTileset(std::string_view json, TilesetId id) {
    return detail::guarded([&]() -> Result<TiledTileset> {
        auto root = detail::parseJson(json);
        if (!root) {
            return root.failure();
        }
        Importer i;
        auto set = i.tileset(i.r.anyObject(&*root, "document"), id, "tileset");
        if (!set) {
            return set.failure();
        }
        return TiledTileset{std::move(*set), std::move(i.report)};
    });
}
Result<TiledMap> importTiledMap(std::string_view json, const TiledImportOptions& options) {
    return detail::guarded([&]() -> Result<TiledMap> {
        auto root = detail::parseJson(json);
        if (!root) {
            return root.failure();
        }
        Importer i;
        const Object& o = i.r.anyObject(&*root, "document");
        if (i.r.failed()) {
            return i.r.failure();
        }
        return i.map(o, options);
    });
}
Result<TiledMap> importTiledMapFile(const std::filesystem::path& path, TiledImportOptions options, bool allowOutside) {
    return detail::guarded([&]() -> Result<TiledMap> {
        const auto text = axiontela::io::readFile(path);
        if (!text) {
            return fromAxiontela(text.error());
        }
        const std::filesystem::path folder = path.parent_path();
        if (!options.openTileset) {
            options.openTileset = [&](std::string_view source) -> Result<std::string> {
                const std::u8string name(source.begin(), source.end());
                const std::filesystem::path relative = std::filesystem::path(name).lexically_normal();
                if (!allowOutside && (relative.has_root_path() || (!relative.empty() && *relative.begin() == ".."))) {
                    return makeError(ErrorCode::PermissionDenied, "the tileset is outside the folder of the map", std::string(source));
                }
                auto t = axiontela::io::readFile(folder / relative);
                return t ? Result<std::string>(std::move(*t)) : fromAxiontela(t.error());
            };
        }
        return importTiledMap(*text, options);
    });
}

} // namespace tiloryta
