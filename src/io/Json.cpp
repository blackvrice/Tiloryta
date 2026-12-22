#include <array>
#include <charconv>

#include <tiloryta/io/Json.hpp>

#include "core/Internal.hpp"
#include "io/JsonSupport.hpp"

namespace tiloryta::inline TILORYTA_ABI_NAMESPACE {
namespace {

using detail::Array;
using detail::JsonReader;
using detail::Object;
using detail::Value;

constexpr u32 kJsonVersion = 1;
constexpr std::array<std::string_view, 3> kGrids{"orthogonal", "isometric", "hexagonal"};
constexpr std::array<std::string_view, 2> kHexOrientations{"pointy", "flat"};
constexpr std::array<std::string_view, 2> kHexOffsets{"odd", "even"};
constexpr std::array<std::string_view, 5> kLayers{"tile", "object", "image", "group", "property"};
constexpr std::array<std::string_view, 6> kShapes{"point", "rectangle", "ellipse", "polygon", "polyline", "tile"};
constexpr std::array<std::string_view, 3> kTilesets{"grid", "images", "atlas"};
constexpr std::array<std::string_view, 4> kCollisions{"none", "full", "rects", "polygon"};
constexpr std::array<std::string_view, 2> kModes{"edges", "edgesAndCorners"};

template <class E, usize N>
std::string nameOf(const std::array<std::string_view, N>& names, E e) {
    return std::string(names[static_cast<usize>(e)]);
}

// --- 쓰기 -------------------------------------------------------------------------------
Object document(FileKind kind) {
    Object o;
    o.set("format", "tiloryta." + std::string(fileKindName(kind)));
    o.set("version", kJsonVersion);
    return o;
}
Result<std::string> render(Object o) {
    serivexa::json::WriteOptions w;
    w.indent = 2;
    w.serialization.limits.maxOutputBytes = usize{1} << 30;
    auto text = serivexa::json::write(Value(std::move(o)), w);
    if (!text) {
        return fromAxiontela(text.error().toAxiontelaError());
    }
    text->push_back('\n');
    return std::move(*text);
}
// 64비트 값은 JSON 숫자로 쓰면 많은 도구에서 정밀도를 잃으므로 16진 문자열로 쓴다
std::string hex(u64 v) {
    std::array<char, 16> buf{};
    const auto end = std::to_chars(buf.data(), buf.data() + buf.size(), v, 16).ptr;
    return "0x" + std::string(buf.data(), end);
}
std::string tileText(TileId id) { return id.isEmpty() ? "." : std::to_string(id.tileset().value) + ":" + std::to_string(id.local()); }

// 실수는 {"float": n} 으로 감싼다 — 3.0 이 정수 3 으로 읽혀 자료형이 바뀌지 않게
void setProperties(Object& o, const Properties& p) {
    if (p.empty()) {
        return;
    }
    Object out;
    for (const Properties::Entry& e : p.entries()) {
        if (const f64* d = std::get_if<f64>(&e.value)) {
            Object f;
            f.set("float", *d);
            out.set(e.key, std::move(f));
        } else if (const bool* b = std::get_if<bool>(&e.value)) {
            out.set(e.key, *b);
        } else if (const i64* i = std::get_if<i64>(&e.value)) {
            out.set(e.key, *i);
        } else {
            out.set(e.key, std::get<std::string>(e.value));
        }
    }
    o.set("properties", std::move(out));
}
void setInstance(Object& o, const TileInstance& t) {
    o.set("tile", tileText(t.id));
    if (t.transform.bits != 0) {
        o.set("transform", t.transform.bits);
    }
    if (t.flags != TileFlags::None) {
        o.set("flags", static_cast<u32>(t.flags));
    }
    if (t.height != 0) {
        o.set("height", t.height);
    }
}
// 줄마다 문자열 하나. 같은 값이 이어지면 "값*개수"
template <class Text>
Value rows(u32 size, Text&& text) {
    Array out;
    for (u32 y = 0; y < size; ++y) {
        std::string line;
        for (u32 x = 0; x < size;) {
            const std::string v = text(y * size + x);
            u32 n = 1;
            while (x + n < size && text(y * size + x + n) == v) {
                ++n;
            }
            line += (line.empty() ? "" : " ") + v + (n > 1 ? "*" + std::to_string(n) : "");
            x += n;
        }
        out.push_back(std::move(line));
    }
    return out;
}
template <class Get>
void setPlane(Object& o, const char* key, const TileChunk& k, Get&& get) {
    const auto c = k.cells();
    if (std::any_of(c.begin(), c.end(), [&](const TileInstance& t) { return get(t) != 0; })) {
        o.set(key, rows(k.size(), [&](usize i) { return std::to_string(get(c[i])); }));
    }
}
Value tileChunk(const TileChunk& k) {
    Object o;
    o.set("x", k.coord().x);
    o.set("y", k.coord().y);
    o.set("tiles", rows(k.size(), [&](usize i) { return tileText(k.cells()[i].id); }));
    setPlane(o, "transforms", k, [](const TileInstance& t) { return i32{t.transform.bits}; });
    setPlane(o, "flags", k, [](const TileInstance& t) { return static_cast<i32>(t.flags); });
    setPlane(o, "heights", k, [](const TileInstance& t) { return i32{t.height}; });
    if (!k.overrides().empty()) {
        Array list;
        for (const auto& e : k.overrides()) {
            Object v;
            v.set("cell", e.index);
            if (e.value.terrain) {
                v.set("terrain", e.value.terrain->value);
            }
            if (e.value.movementCost) {
                v.set("movementCost", *e.value.movementCost);
            }
            if (e.value.buildable) {
                v.set("buildable", *e.value.buildable);
            }
            if (e.value.solid) {
                v.set("solid", *e.value.solid);
            }
            setProperties(v, e.value.properties);
            list.push_back(std::move(v));
        }
        o.set("overrides", std::move(list));
    }
    return o;
}
Value objectValue(const MapObject& m) {
    Object o;
    o.set("id", m.id.value);
    if (!m.name.empty()) {
        o.set("name", m.name);
    }
    if (!m.type.empty()) {
        o.set("type", m.type);
    }
    o.set("shape", nameOf(kShapes, m.shape));
    o.set("x", m.position.x);
    o.set("y", m.position.y);
    for (const auto& [key, v] : {std::pair{"width", m.width}, {"height", m.height}, {"rotation", m.rotation}}) {
        if (v != 0.0) {
            o.set(key, v);
        }
    }
    if (!m.points.empty()) {
        Array points;
        for (const WorldCoord p : m.points) {
            points.push_back(Array{p.x, p.y});
        }
        o.set("points", std::move(points));
    }
    if (m.tile != TileInstance{}) {
        Object t;
        setInstance(t, m.tile);
        o.set("instance", std::move(t));
    }
    if (!m.visible) {
        o.set("visible", false);
    }
    setProperties(o, m.properties);
    return o;
}
Value rulesValue(const std::vector<AutoTileRule>& rules) {
    Array out;
    for (const AutoTileRule& r : rules) {
        Object o;
        o.set("required", r.required);
        o.set("forbidden", r.forbidden);
        if (r.priority != 0) {
            o.set("priority", r.priority);
        }
        Array variants;
        for (const AutoTileVariant& v : r.variants) {
            Object vo;
            setInstance(vo, v.tile);
            vo.set("weight", v.weight);
            variants.push_back(std::move(vo));
        }
        o.set("variants", std::move(variants));
        out.push_back(std::move(o));
    }
    return out;
}

// --- 읽기 -------------------------------------------------------------------------------
std::string at(const std::string& where, usize i) { return where + "[" + std::to_string(i) + "]"; }

const Object& openDocument(JsonReader& r, const Value& root, FileKind kind, std::initializer_list<std::string_view> keys) {
    const Object& any = r.anyObject(&root, "document");
    const std::string want = "tiloryta." + std::string(fileKindName(kind));
    if (const std::string f = r.string(any.find("format"), "format"); !r.failed() && f != want) {
        r.fail("document format is '" + f + "', expected '" + want + "'", "format", ErrorCode::ValidationFailed);
    }
    if (const u32 v = r.integer<u32>(any.find("version"), "version"); !r.failed() && v != kJsonVersion) {
        r.fail("document version " + std::to_string(v) + " is not supported", "version", ErrorCode::VersionMismatch);
    }
    return r.failed() ? any : r.object(&root, keys, "document");
}
Properties readProperties(JsonReader& r, const Value* v, const std::string& where) {
    Properties p;
    if (v == nullptr) {
        return p;
    }
    for (const auto& [key, value] : r.anyObject(v, where)) {
        const std::string w = where + "." + key;
        PropertyValue pv;
        if (value.isBool()) {
            pv = r.boolean(&value, false, w);
        } else if (value.isInteger()) {
            pv = r.integer<i64>(&value, w);
        } else if (value.isFloat()) {
            pv = r.number(&value, w);
        } else if (value.isString()) {
            pv = r.string(&value, w);
        } else {
            pv = r.number(r.object(&value, {"float"}, w).find("float"), w);
        }
        if (auto ok = p.set(key, std::move(pv)); !ok) {
            r.fail(ok.error(), w);
        }
    }
    return p;
}
template <class T>
bool parseNumber(std::string_view s, T& out) {
    const auto r = std::from_chars(s.data(), s.data() + s.size(), out);
    return r.ec == std::errc{} && r.ptr == s.data() + s.size();
}
bool parseTile(std::string_view s, TileId& out) {
    if (s == ".") {
        out = {};
        return true;
    }
    const usize colon = s.find(':');
    u16 set = 0;
    u32 local = 0;
    if (colon == std::string_view::npos || !parseNumber(s.substr(0, colon), set) || !parseNumber(s.substr(colon + 1), local)) {
        return false;
    }
    out = TileId::make({set}, local);
    return out.isValid();
}
u64 readHex(JsonReader& r, const Value* v, const std::string& where) {
    const std::string s = r.string(v, where);
    u64 out = 0;
    const auto e = s.size() > 2 && s.starts_with("0x") ? std::from_chars(s.data() + 2, s.data() + s.size(), out, 16) : std::from_chars_result{s.data(), std::errc::invalid_argument};
    if (e.ec != std::errc{} || e.ptr != s.data() + s.size()) {
        r.fail("expected a number such as \"0x1f\"", where);
    }
    return out;
}
TileInstance readInstance(JsonReader& r, const Object& o, const std::string& where) {
    TileInstance t;
    if (!parseTile(r.string(o.find("tile"), where), t.id)) {
        r.fail("expected a tile such as \"1:5\"", where);
    }
    t.transform.bits = r.integerOr<u8>(o.find("transform"), 0, where + ".transform");
    if (t.transform.bits > 15) {
        r.fail("tile transform must be between 0 and 15", where);
    }
    t.flags = static_cast<TileFlags>(r.integerOr<u8>(o.find("flags"), 0, where + ".flags"));
    t.height = r.integerOr<i16>(o.find("height"), 0, where + ".height");
    return t;
}
// set(i, 글자) 가 false 면 오류
template <class Set>
void readRows(JsonReader& r, const Value* v, u32 size, const std::string& where, Set&& set) {
    const Array& a = r.array(v, where);
    if (a.size() != size) {
        r.fail("expected " + std::to_string(size) + " rows", where);
        return;
    }
    for (u32 y = 0; y < size && !r.failed(); ++y) {
        const std::string text = r.string(&a[y], at(where, y));
        std::string_view s = text;
        u32 x = 0;
        while (!s.empty()) {
            const usize end = std::min(s.find(' '), s.size());
            std::string_view word = s.substr(0, end);
            s.remove_prefix(std::min(end + 1, s.size()));
            if (word.empty()) {
                continue;
            }
            u32 n = 1;
            if (const usize star = word.find('*'); star != std::string_view::npos) {
                if (!parseNumber(word.substr(star + 1), n) || n == 0) {
                    r.fail("repeat count is not valid", at(where, y));
                    return;
                }
                word = word.substr(0, star);
            }
            if (n > size - x) {
                r.fail("row is too long", at(where, y));
                return;
            }
            for (u32 k = 0; k < n; ++k) {
                if (!set(usize{y} * size + x + k, word)) {
                    r.fail("cell value is not valid: '" + std::string(word) + "'", at(where, y));
                    return;
                }
            }
            x += n;
        }
        if (x != size) {
            r.fail("row is too short", at(where, y));
        }
    }
}
void readTileChunk(JsonReader& r, const Value& v, ChunkStorage& into, const std::string& where) {
    const Object& o = r.object(&v, {"x", "y", "tiles", "transforms", "flags", "heights", "overrides"}, where);
    const ChunkCoord c{r.integer<i32>(o.find("x"), where + ".x"), r.integer<i32>(o.find("y"), where + ".y")};
    const u32 size = into.chunkSize();
    std::vector<TileInstance> cells(usize{size} * size);
    readRows(r, o.find("tiles"), size, where + ".tiles", [&](usize i, std::string_view s) { return parseTile(s, cells[i].id); });
    if (const Value* p = o.find("transforms")) {
        readRows(r, p, size, where + ".transforms", [&](usize i, std::string_view s) { return parseNumber(s, cells[i].transform.bits) && cells[i].transform.bits < 16; });
    }
    if (const Value* p = o.find("flags")) {
        readRows(r, p, size, where + ".flags", [&](usize i, std::string_view s) {
            u8 f = 0;
            const bool ok = parseNumber(s, f);
            cells[i].flags = static_cast<TileFlags>(f);
            return ok;
        });
    }
    if (const Value* p = o.find("heights")) {
        readRows(r, p, size, where + ".heights", [&](usize i, std::string_view s) { return parseNumber(s, cells[i].height); });
    }
    for (const TileInstance& t : cells) {
        if (t.id.isEmpty() && t != TileInstance{}) {
            r.fail("an empty cell cannot have a transform, flags or height", where);
            break;
        }
    }
    std::vector<TileChunk::OverrideEntry> overrides;
    for (const Value& e : r.array(o.find("overrides"), where + ".overrides", true)) {
        const std::string w = at(where + ".overrides", overrides.size());
        const Object& eo = r.object(&e, {"cell", "terrain", "movementCost", "buildable", "solid", "properties"}, w);
        TileChunk::OverrideEntry x;
        x.index = r.integer<u16>(eo.find("cell"), w + ".cell");
        if (const Value* p = eo.find("terrain")) {
            x.value.terrain = TerrainId{r.integer<u16>(p, w + ".terrain")};
        }
        if (const Value* p = eo.find("movementCost")) {
            x.value.movementCost = r.integer<u16>(p, w + ".movementCost");
        }
        if (const Value* p = eo.find("buildable")) {
            x.value.buildable = r.boolean(p, false, w + ".buildable");
        }
        if (const Value* p = eo.find("solid")) {
            x.value.solid = r.boolean(p, false, w + ".solid");
        }
        x.value.properties = readProperties(r, eo.find("properties"), w + ".properties");
        overrides.push_back(std::move(x));
    }
    if (!r.failed() && (into.find(c) != nullptr || !into.insertChunk(c, std::move(cells), std::move(overrides)))) {
        r.fail("chunk is repeated, outside the map, or has invalid cells", where, ErrorCode::ValidationFailed);
    }
}
void readValueChunk(JsonReader& r, const Value& v, PropertyChunkStorage& into, const std::string& where) {
    const Object& o = r.object(&v, {"x", "y", "values"}, where);
    const ChunkCoord c{r.integer<i32>(o.find("x"), where + ".x"), r.integer<i32>(o.find("y"), where + ".y")};
    std::vector<i32> cells(usize{into.chunkSize()} * into.chunkSize());
    readRows(r, o.find("values"), into.chunkSize(), where + ".values", [&](usize i, std::string_view s) { return parseNumber(s, cells[i]); });
    if (!r.failed() && (into.find(c) != nullptr || !into.insertChunk(c, std::move(cells), {}))) {
        r.fail("chunk is repeated, outside the map, or has invalid cells", where, ErrorCode::ValidationFailed);
    }
}
MapObject readObject(JsonReader& r, const Value& v, const std::string& where) {
    const Object& o = r.object(&v, {"id", "name", "type", "shape", "x", "y", "width", "height", "rotation", "points", "instance", "visible", "properties"}, where);
    MapObject m;
    m.id.value = r.integer<u32>(o.find("id"), where + ".id");
    m.name = r.stringOr(o.find("name"), where + ".name");
    m.type = r.stringOr(o.find("type"), where + ".type");
    m.shape = r.enumeration<MapObjectShape>(o.find("shape"), kShapes, where + ".shape");
    m.position = {r.number(o.find("x"), where + ".x"), r.number(o.find("y"), where + ".y")};
    m.width = r.numberOr(o.find("width"), 0, where + ".width");
    m.height = r.numberOr(o.find("height"), 0, where + ".height");
    m.rotation = r.numberOr(o.find("rotation"), 0, where + ".rotation");
    for (const Value& p : r.array(o.find("points"), where + ".points", true)) {
        const Array& xy = r.array(&p, where + ".points");
        if (xy.size() != 2) {
            r.fail("a point has two numbers", where + ".points");
            break;
        }
        m.points.push_back({r.number(&xy[0], where + ".points"), r.number(&xy[1], where + ".points")});
    }
    if (const Value* t = o.find("instance")) {
        m.tile = readInstance(r, r.object(t, {"tile", "transform", "flags", "height"}, where + ".instance"), where + ".instance");
    }
    m.visible = r.boolean(o.find("visible"), true, where + ".visible");
    m.properties = readProperties(r, o.find("properties"), where + ".properties");
    return m;
}
std::vector<AutoTileRule> readRules(JsonReader& r, const Value* v, const std::string& where) {
    std::vector<AutoTileRule> out;
    for (const Value& e : r.array(v, where)) {
        const std::string w = at(where, out.size());
        const Object& o = r.object(&e, {"required", "forbidden", "priority", "variants"}, w);
        AutoTileRule k;
        k.required = r.integer<u8>(o.find("required"), w + ".required");
        k.forbidden = r.integer<u8>(o.find("forbidden"), w + ".forbidden");
        k.priority = r.integerOr<i32>(o.find("priority"), 0, w + ".priority");
        for (const Value& x : r.array(o.find("variants"), w + ".variants")) {
            const std::string vw = at(w + ".variants", k.variants.size());
            const Object& vo = r.object(&x, {"tile", "transform", "flags", "height", "weight"}, vw);
            const TileInstance t = readInstance(r, vo, vw);
            k.variants.push_back({t, r.integer<u32>(vo.find("weight"), vw + ".weight")});
        }
        out.push_back(std::move(k));
    }
    return out;
}

// 문서를 읽고 body(JsonReader&, const Object&) → Result<T>
template <class T, class Body>
Result<T> load(std::string_view text, FileKind kind, std::initializer_list<std::string_view> keys, Body&& body) {
    return detail::guarded([&]() -> Result<T> {
        auto root = detail::parseJson(text);
        if (!root) {
            return root.failure();
        }
        JsonReader r;
        const Object& o = openDocument(r, *root, kind, keys);
        if (r.failed()) {
            return r.failure();
        }
        return body(r, o);
    });
}

Result<Tilemap> readMap(JsonReader& r, const Object& o, const DecodeLimits& limits) {
    TilemapDescriptor d;
    d.name = r.stringOr(o.find("name"), "name");
    if (const Value* v = o.find("id")) {
        d.id.value = readHex(r, v, "id");
    }
    const Object& g = r.object(o.find("grid"), {"type", "tileWidth", "tileHeight", "originX", "originY", "hexOrientation", "hexOffset"}, "grid");
    d.layout.type = r.enumeration<GridType>(g.find("type"), kGrids, "grid.type");
    d.layout.tileWidth = r.number(g.find("tileWidth"), "grid.tileWidth");
    d.layout.tileHeight = r.number(g.find("tileHeight"), "grid.tileHeight");
    d.layout.origin = {r.numberOr(g.find("originX"), 0, "grid.originX"), r.numberOr(g.find("originY"), 0, "grid.originY")};
    if (const Value* v = g.find("hexOrientation")) {
        d.layout.hexOrientation = r.enumeration<HexOrientation>(v, kHexOrientations, "grid.hexOrientation");
    }
    if (const Value* v = g.find("hexOffset")) {
        d.layout.hexOffset = r.enumeration<HexOffset>(v, kHexOffsets, "grid.hexOffset");
    }
    if (const Value* v = o.find("bounds")) {
        const Object& b = r.object(v, {"x", "y", "width", "height"}, "bounds");
        d.bounds.region = TileRegion{r.integer<i32>(b.find("x"), "bounds.x"), r.integer<i32>(b.find("y"), "bounds.y"),
                                     r.integer<u32>(b.find("width"), "bounds.width"), r.integer<u32>(b.find("height"), "bounds.height")};
    }
    d.settings.chunkSize = r.integer<u32>(o.find("chunkSize"), "chunkSize");
    if (const Value* v = o.find("background")) {
        const Array& a = r.array(v, "background");
        if (a.size() != 4) {
            r.fail("a color has four numbers", "background");
        } else {
            d.settings.background = Color{r.integer<u8>(&a[0], "background"), r.integer<u8>(&a[1], "background"), r.integer<u8>(&a[2], "background"),
                                          r.integer<u8>(&a[3], "background")};
        }
    }
    d.properties = readProperties(r, o.find("properties"), "properties");
    const u32 nextLayer = r.integerOr<u32>(o.find("nextLayerId"), 1, "nextLayerId");
    const u32 nextObject = r.integerOr<u32>(o.find("nextObjectId"), 1, "nextObjectId");
    if (r.failed()) {
        return r.failure();
    }
    auto map = Tilemap::create(std::move(d));
    if (!map) {
        return map;
    }
    usize n = 0;
    for (const Value& v : r.array(o.find("tilesets"), "tilesets", true)) {
        const std::string w = at("tilesets", n++);
        const Object& t = r.object(&v, {"id", "name", "source"}, w);
        TilesetReference ref{{r.integer<u16>(t.find("id"), w + ".id")}, r.stringOr(t.find("name"), w + ".name"), r.stringOr(t.find("source"), w + ".source")};
        if (r.failed()) {
            return r.failure();
        }
        if (auto ok = map->addTilesetReference(std::move(ref)); !ok) {
            return ok.failure();
        }
    }
    const Array& layers = r.array(o.find("layers"), "layers");
    if (layers.size() > limits.maxLayers) {
        return makeError(ErrorCode::OutOfRange, "the map has more layers than the limit");
    }
    u64 objects = 0;
    u64 bytes = 0;
    n = 0;
    for (const Value& v : layers) {
        const std::string w = at("layers", n++);
        const Object& l = r.object(&v, {"id", "name", "type", "parent", "visible", "locked", "opacity", "offset", "parallax", "properties", "chunks", "objects", "source",
                                        "size", "repeatX", "repeatY"}, w);
        LayerInfo i;
        i.id.value = r.integer<u32>(l.find("id"), w + ".id");
        i.name = r.string(l.find("name"), w + ".name");
        const LayerType type = r.enumeration<LayerType>(l.find("type"), kLayers, w + ".type");
        i.parent.value = r.integerOr<u32>(l.find("parent"), 0, w + ".parent");
        i.visible = r.boolean(l.find("visible"), true, w + ".visible");
        i.locked = r.boolean(l.find("locked"), false, w + ".locked");
        i.opacity = l.find("opacity") == nullptr ? 1.0f : r.real(l.find("opacity"), w + ".opacity");
        const auto pair = [&](const char* key, Vec2 fallback) {
            const Value* p = l.find(key);
            const Array& a = r.array(p, w + "." + key, true);
            if (p == nullptr) {
                return fallback;
            }
            if (a.size() != 2) {
                r.fail("expected two numbers", w + "." + key);
                return fallback;
            }
            return Vec2{r.real(&a[0], w + "." + key), r.real(&a[1], w + "." + key)};
        };
        i.offset = pair("offset", {0, 0});
        i.parallax = pair("parallax", {1, 1});
        i.properties = readProperties(r, l.find("properties"), w + ".properties");
        const bool chunked = type == LayerType::Tile || type == LayerType::Property;
        for (const auto& [key, ok] : {std::pair{"chunks", chunked}, {"objects", type == LayerType::Object}, {"source", type == LayerType::Image},
                                      {"size", type == LayerType::Image}, {"repeatX", type == LayerType::Image}, {"repeatY", type == LayerType::Image}}) {
            if (!ok && l.find(key) != nullptr) {
                r.fail(std::string("this layer type cannot have '") + key + "'", w);
            }
        }
        Layer::Data data = GroupLayer{};
        if (chunked) {
            const Array& chunks = r.array(l.find("chunks"), w + ".chunks");
            const u64 cells = u64{map->chunkSize()} * map->chunkSize();
            bytes += chunks.size() * cells * (type == LayerType::Tile ? sizeof(TileInstance) : sizeof(i32));
            if (bytes > limits.maxCellBytes || chunks.size() > limits.maxChunks) {
                return makeError(ErrorCode::OutOfRange, "the map needs more memory than the limit", w);
            }
            usize k = 0;
            if (type == LayerType::Tile) {
                TileLayer t(map->chunkSize(), map->bounds().region);
                for (const Value& c : chunks) {
                    readTileChunk(r, c, t.storage(), at(w + ".chunks", k++));
                    if (r.failed()) {
                        return r.failure();
                    }
                }
                data = std::move(t);
            } else {
                PropertyLayer t(map->chunkSize(), map->bounds().region);
                for (const Value& c : chunks) {
                    readValueChunk(r, c, t.storage(), at(w + ".chunks", k++));
                    if (r.failed()) {
                        return r.failure();
                    }
                }
                data = std::move(t);
            }
        } else if (type == LayerType::Object) {
            const Array& list = r.array(l.find("objects"), w + ".objects");
            objects += list.size();
            if (objects > limits.maxObjects) {
                return makeError(ErrorCode::OutOfRange, "the map has more objects than the limit", w);
            }
            std::vector<MapObject> all;
            all.reserve(list.size());
            for (const Value& e : list) {
                all.push_back(readObject(r, e, at(w + ".objects", all.size())));
            }
            if (r.failed()) {
                return r.failure();
            }
            auto restored = ObjectLayer::restore(std::move(all));
            if (!restored) {
                return restored.failure();
            }
            data = std::move(*restored);
        } else if (type == LayerType::Image) {
            ImageLayer image;
            image.source = r.string(l.find("source"), w + ".source");
            const Array& s = r.array(l.find("size"), w + ".size");
            if (s.size() != 2) {
                r.fail("expected two numbers", w + ".size");
            } else {
                image.size = {r.integer<u32>(&s[0], w + ".size"), r.integer<u32>(&s[1], w + ".size")};
            }
            image.repeatX = r.boolean(l.find("repeatX"), false, w + ".repeatX");
            image.repeatY = r.boolean(l.find("repeatY"), false, w + ".repeatY");
            data = std::move(image);
        }
        if (r.failed()) {
            return r.failure();
        }
        if (auto ok = map->restoreLayer(Layer(std::move(i), std::move(data))); !ok) {
            return ok.failure();
        }
    }
    if (r.failed()) {
        return r.failure();
    }
    if (auto ok = map->finishRestore(nextLayer, nextObject); !ok) {
        return ok.failure();
    }
    return map;
}

} // namespace

Result<std::string> mapToJson(const Tilemap& map) {
    return detail::guarded([&]() -> Result<std::string> {
        const TilemapDescriptor& d = map.descriptor();
        Object o = document(FileKind::Map);
        o.set("name", d.name);
        if (d.id.value != 0) {
            o.set("id", hex(d.id.value));
        }
        Object g;
        g.set("type", nameOf(kGrids, d.layout.type));
        g.set("tileWidth", d.layout.tileWidth);
        g.set("tileHeight", d.layout.tileHeight);
        g.set("originX", d.layout.origin.x);
        g.set("originY", d.layout.origin.y);
        g.set("hexOrientation", nameOf(kHexOrientations, d.layout.hexOrientation));
        g.set("hexOffset", nameOf(kHexOffsets, d.layout.hexOffset));
        o.set("grid", std::move(g));
        if (const auto& b = d.bounds.region) {
            Object bo;
            bo.set("x", b->x);
            bo.set("y", b->y);
            bo.set("width", b->width);
            bo.set("height", b->height);
            o.set("bounds", std::move(bo));
        }
        o.set("chunkSize", d.settings.chunkSize);
        if (const auto& c = d.settings.background) {
            o.set("background", Array{c->r, c->g, c->b, c->a});
        }
        setProperties(o, d.properties);
        o.set("nextLayerId", map.nextLayerId());
        o.set("nextObjectId", map.nextObjectId());
        Array tilesets;
        for (const TilesetReference& t : map.tilesets()) {
            Object to;
            to.set("id", t.id.value);
            to.set("name", t.name);
            to.set("source", t.source);
            tilesets.push_back(std::move(to));
        }
        o.set("tilesets", std::move(tilesets));
        Array layers;
        for (const Layer& l : map.layers()) {
            const LayerInfo& i = l.info();
            Object lo;
            lo.set("id", i.id.value);
            lo.set("name", i.name);
            lo.set("type", nameOf(kLayers, l.type()));
            if (i.parent.valid()) {
                lo.set("parent", i.parent.value);
            }
            lo.set("visible", i.visible);
            if (i.locked) {
                lo.set("locked", true);
            }
            lo.set("opacity", i.opacity);
            if (i.offset != Vec2{}) {
                lo.set("offset", Array{i.offset.x, i.offset.y});
            }
            if (i.parallax != Vec2{1, 1}) {
                lo.set("parallax", Array{i.parallax.x, i.parallax.y});
            }
            setProperties(lo, i.properties);
            if (const TileLayer* t = l.tiles()) {
                Array chunks;
                t->storage().forEachChunk([&](const TileChunk& k) {
                    if (!k.empty()) {
                        chunks.push_back(tileChunk(k));
                    }
                });
                lo.set("chunks", std::move(chunks));
            } else if (const PropertyLayer* p = l.values()) {
                Array chunks;
                p->storage().forEachChunk([&](const PropertyChunk& k) {
                    if (!k.empty()) {
                        Object ko;
                        ko.set("x", k.coord().x);
                        ko.set("y", k.coord().y);
                        ko.set("values", rows(k.size(), [&](usize c) { return std::to_string(k.cells()[c]); }));
                        chunks.push_back(std::move(ko));
                    }
                });
                lo.set("chunks", std::move(chunks));
            } else if (const ObjectLayer* objects = l.objects()) {
                Array list;
                for (const MapObject& m : objects->objects()) {
                    list.push_back(objectValue(m));
                }
                lo.set("objects", std::move(list));
            } else if (const ImageLayer* image = l.image()) {
                lo.set("source", image->source);
                lo.set("size", Array{image->size.width, image->size.height});
                lo.set("repeatX", image->repeatX);
                lo.set("repeatY", image->repeatY);
            }
            layers.push_back(std::move(lo));
        }
        o.set("layers", std::move(layers));
        return render(std::move(o));
    });
}
Result<Tilemap> mapFromJson(std::string_view text, const DecodeLimits& limits) {
    return load<Tilemap>(text, FileKind::Map,
                         {"format", "version", "name", "id", "grid", "bounds", "chunkSize", "background", "properties", "nextLayerId", "nextObjectId", "tilesets", "layers"},
                         [&](JsonReader& r, const Object& o) { return readMap(r, o, limits); });
}

Result<std::string> tilesetToJson(const Tileset& s) {
    return detail::guarded([&]() -> Result<std::string> {
        const TilesetDescriptor& d = s.descriptor();
        const bool grid = d.kind == TilesetKind::Grid;
        Object o = document(FileKind::Tileset);
        o.set("id", d.id.value);
        o.set("name", d.name);
        o.set("kind", nameOf(kTilesets, d.kind));
        o.set("tileSize", Array{d.tileSize.width, d.tileSize.height});
        if (grid) {
            o.set("margin", d.margin);
            o.set("spacing", d.spacing);
        }
        setProperties(o, d.properties);
        Array textures;
        for (const TextureRef& t : s.textures()) {
            Object to;
            to.set("source", t.source);
            to.set("size", Array{t.size.width, t.size.height});
            textures.push_back(std::move(to));
        }
        o.set("textures", std::move(textures));
        Array tiles;
        for (const TileDefinition& t : s.tiles()) {
            if (grid && t.metadata == TileMetadata{} && t.properties == TileProperties{} && t.animation.empty()) {
                continue; // 그림의 자리만 있는 타일은 다시 계산할 수 있다
            }
            Object to;
            to.set("id", t.id.local());
            if (!grid) {
                to.set("texture", t.sprite.texture);
                to.set("rect", Array{t.sprite.rect.x, t.sprite.rect.y, t.sprite.rect.width, t.sprite.rect.height});
                if (t.sprite.spriteId != 0) {
                    to.set("spriteId", hex(t.sprite.spriteId));
                }
            }
            if (!t.metadata.name.empty()) {
                to.set("name", t.metadata.name);
            }
            if (!t.metadata.category.empty()) {
                to.set("category", t.metadata.category);
            }
            if (t.properties.terrain.valid()) {
                to.set("terrain", t.properties.terrain.value);
            }
            if (t.properties.movementCost != 0) {
                to.set("movementCost", t.properties.movementCost);
            }
            if (!t.properties.buildable) {
                to.set("buildable", false);
            }
            if (const TileCollision& c = t.properties.collision; c.kind != TileCollision::Kind::None) {
                Object co;
                co.set("kind", nameOf(kCollisions, c.kind));
                Array shapes;
                for (const RectF& k : c.rects) {
                    shapes.push_back(Array{k.x, k.y, k.width, k.height});
                }
                for (const Vec2 p : c.polygon) {
                    shapes.push_back(Array{p.x, p.y});
                }
                if (!shapes.empty()) {
                    co.set("shape", std::move(shapes));
                }
                to.set("collision", std::move(co));
            }
            if (!t.animation.empty()) {
                Array frames;
                for (const TileAnimation::Frame& f : t.animation.frames) {
                    frames.push_back(Array{f.local, f.durationMs});
                }
                to.set("animation", std::move(frames));
            }
            setProperties(to, t.properties.custom);
            tiles.push_back(std::move(to));
        }
        o.set("tiles", std::move(tiles));
        return render(std::move(o));
    });
}
Result<std::shared_ptr<const Tileset>> tilesetFromJson(std::string_view text, const DecodeLimits& limits) {
    using Out = std::shared_ptr<const Tileset>;
    return load<Out>(text, FileKind::Tileset, {"format", "version", "id", "name", "kind", "tileSize", "margin", "spacing", "properties", "textures", "tiles"},
                     [&](JsonReader& r, const Object& o) -> Result<Out> {
        const auto numbers = [&]<usize N>(const Value* v, const std::string& w, std::array<u32, N> out) {
            const Array& a = r.array(v, w);
            if (a.size() != N) {
                r.fail("expected " + std::to_string(N) + " integers", w);
                return out;
            }
            for (usize i = 0; i < N; ++i) {
                out[i] = r.integer<u32>(&a[i], w);
            }
            return out;
        };
        TilesetDescriptor d;
        d.id.value = r.integer<u16>(o.find("id"), "id");
        d.name = r.string(o.find("name"), "name");
        d.kind = r.enumeration<TilesetKind>(o.find("kind"), kTilesets, "kind");
        const auto size = numbers(o.find("tileSize"), "tileSize", std::array<u32, 2>{});
        d.tileSize = {size[0], size[1]};
        d.margin = r.integerOr<u32>(o.find("margin"), 0, "margin");
        d.spacing = r.integerOr<u32>(o.find("spacing"), 0, "spacing");
        d.properties = readProperties(r, o.find("properties"), "properties");
        std::vector<TextureRef> textures;
        for (const Value& v : r.array(o.find("textures"), "textures")) {
            const std::string w = at("textures", textures.size());
            const Object& t = r.object(&v, {"source", "size"}, w);
            const auto s = numbers(t.find("size"), w + ".size", std::array<u32, 2>{});
            textures.push_back({r.string(t.find("source"), w + ".source"), {s[0], s[1]}});
        }
        if (r.failed()) {
            return r.failure();
        }
        const bool grid = d.kind == TilesetKind::Grid;
        const Array& list = r.array(o.find("tiles"), "tiles");
        const u64 gridTiles = grid && !textures.empty() ? u64{textures[0].size.width / std::max(1u, size[0])} * (textures[0].size.height / std::max(1u, size[1])) : 0;
        if (list.size() > limits.maxTiles || gridTiles > limits.maxTiles) {
            return makeError(ErrorCode::OutOfRange, "the tileset has more tiles than the limit", d.name);
        }
        TilesetBuilder b(d);
        if (grid && !textures.empty()) {
            if (textures.size() != 1) {
                return makeError(ErrorCode::ParseError, "a grid tileset takes exactly one texture", d.name);
            }
            if (auto ok = b.setGridTexture(std::move(textures[0])); !ok) {
                return ok.failure();
            }
        }
        std::vector<TileDefinition> tiles;
        usize n = 0;
        for (const Value& v : list) {
            const std::string w = at("tiles", n++);
            const Object& t = r.object(&v, {"id", "texture", "rect", "spriteId", "name", "category", "terrain", "movementCost", "buildable", "collision", "animation", "properties"}, w);
            const u32 local = r.integer<u32>(t.find("id"), w + ".id");
            if (local > TileId::kMaxLocal) {
                r.fail("tile number is too large", w);
            }
            TileDescriptor info;
            info.metadata.name = r.stringOr(t.find("name"), w + ".name");
            info.metadata.category = r.stringOr(t.find("category"), w + ".category");
            info.properties.terrain.value = r.integerOr<u16>(t.find("terrain"), 0, w + ".terrain");
            info.properties.movementCost = r.integerOr<u16>(t.find("movementCost"), 0, w + ".movementCost");
            info.properties.buildable = r.boolean(t.find("buildable"), true, w + ".buildable");
            if (const Value* c = t.find("collision")) {
                const Object& co = r.object(c, {"kind", "shape"}, w + ".collision");
                TileCollision& k = info.properties.collision;
                k.kind = r.enumeration<TileCollision::Kind>(co.find("kind"), kCollisions, w + ".collision.kind");
                const bool rects = k.kind == TileCollision::Kind::Rects;
                for (const Value& s : r.array(co.find("shape"), w + ".collision.shape", true)) {
                    const Array& a = r.array(&s, w + ".collision.shape");
                    if (a.size() != (rects ? 4u : 2u)) {
                        r.fail("collision shape has the wrong number of values", w);
                        break;
                    }
                    const auto f = [&](usize i) { return r.real(&a[i], w + ".collision.shape"); };
                    if (rects) {
                        k.rects.push_back({f(0), f(1), f(2), f(3)});
                    } else {
                        k.polygon.push_back({f(0), f(1)});
                    }
                }
            }
            for (const Value& f : r.array(t.find("animation"), w + ".animation", true)) {
                const auto a = numbers(&f, w + ".animation", std::array<u32, 2>{});
                info.animation.frames.push_back({a[0], a[1]});
            }
            info.properties.custom = readProperties(r, t.find("properties"), w + ".properties");
            if (grid) {
                if (t.find("texture") != nullptr || t.find("rect") != nullptr || t.find("spriteId") != nullptr) {
                    r.fail("a grid tile cannot have its own image", w);
                }
            } else {
                SpriteRef s;
                s.texture = r.integer<u32>(t.find("texture"), w + ".texture");
                const auto k = numbers(t.find("rect"), w + ".rect", std::array<u32, 4>{});
                s.rect = {k[0], k[1], k[2], k[3]};
                if (const Value* id = t.find("spriteId")) {
                    s.spriteId = readHex(r, id, w + ".spriteId");
                }
                tiles.push_back({TileId{local}, info.metadata, s, {k[2], k[3]}, info.properties, info.animation});
            }
            if (r.failed()) {
                return r.failure();
            }
            if (grid) {
                if (auto ok = b.describeTile(local, std::move(info)); !ok) {
                    return ok.failure();
                }
            }
        }
        if (r.failed()) {
            return r.failure();
        }
        if (!grid) {
            if (auto ok = b.restore(std::move(textures), std::move(tiles)); !ok) {
                return ok.failure();
            }
        }
        return b.build();
    });
}

Result<std::string> terrainToJson(const TerrainRegistry& terrains) {
    return detail::guarded([&]() -> Result<std::string> {
        Object o = document(FileKind::Terrain);
        Array types;
        for (const std::string& s : terrains.movementTypes()) {
            types.push_back(s);
        }
        o.set("movementTypes", std::move(types));
        Array list;
        for (const TerrainDefinition& d : terrains.definitions()) {
            const TerrainProperties& p = d.properties;
            Object t;
            t.set("id", d.id.value);
            t.set("name", d.name);
            t.set("passable", p.passable.bits); // 비트 n = 이동 유형 n
            t.set("cost", p.cost.base);
            Array costs;
            for (usize i = 0; i < p.cost.overrides.size(); ++i) {
                if (p.cost.overrides[i] != 0) {
                    costs.push_back(Array{static_cast<u32>(i), p.cost.overrides[i]});
                }
            }
            if (!costs.empty()) {
                t.set("costByType", std::move(costs));
            }
            t.set("buildable", p.buildable);
            t.set("blocksVision", p.blocksVision);
            t.set("blocksProjectiles", p.blocksProjectiles);
            t.set("height", p.height);
            setProperties(t, p.custom);
            list.push_back(std::move(t));
        }
        o.set("terrains", std::move(list));
        return render(std::move(o));
    });
}
Result<TerrainRegistry> terrainFromJson(std::string_view text, const DecodeLimits&) {
    return load<TerrainRegistry>(text, FileKind::Terrain, {"format", "version", "movementTypes", "terrains"}, [&](JsonReader& r, const Object& o) -> Result<TerrainRegistry> {
        TerrainRegistry out;
        for (const Value& v : r.array(o.find("movementTypes"), "movementTypes")) {
            if (auto ok = out.addMovementType(r.string(&v, "movementTypes")); !ok) {
                r.fail(ok.error(), "movementTypes");
            }
        }
        usize n = 0;
        for (const Value& v : r.array(o.find("terrains"), "terrains")) {
            const std::string w = at("terrains", n++);
            const Object& t = r.object(&v, {"id", "name", "passable", "cost", "costByType", "buildable", "blocksVision", "blocksProjectiles", "height", "properties"}, w);
            TerrainDefinition d;
            TerrainProperties& p = d.properties;
            d.id.value = r.integer<u16>(t.find("id"), w + ".id");
            d.name = r.string(t.find("name"), w + ".name");
            p.passable.bits = r.integer<u32>(t.find("passable"), w + ".passable");
            p.cost.base = r.integer<u16>(t.find("cost"), w + ".cost");
            for (const Value& c : r.array(t.find("costByType"), w + ".costByType", true)) {
                const Array& a = r.array(&c, w + ".costByType");
                const u32 type = a.size() == 2 ? r.integer<u32>(&a[0], w + ".costByType") : 999u;
                if (type >= p.cost.overrides.size()) {
                    r.fail("expected [movement type, cost]", w + ".costByType");
                    break;
                }
                p.cost.overrides[type] = r.integer<u16>(&a[1], w + ".costByType");
            }
            p.buildable = r.boolean(t.find("buildable"), p.buildable, w + ".buildable");
            p.blocksVision = r.boolean(t.find("blocksVision"), p.blocksVision, w + ".blocksVision");
            p.blocksProjectiles = r.boolean(t.find("blocksProjectiles"), p.blocksProjectiles, w + ".blocksProjectiles");
            p.height = r.integerOr<i16>(t.find("height"), 0, w + ".height");
            p.custom = readProperties(r, t.find("properties"), w + ".properties");
            if (!d.id.valid()) {
                r.fail("terrain id must be at least 1", w);
            }
            if (r.failed()) {
                return r.failure();
            }
            if (auto ok = out.add(std::move(d)); !ok) {
                return ok.failure();
            }
        }
        return r.failed() ? Result<TerrainRegistry>(r.failure()) : Result<TerrainRegistry>(std::move(out));
    });
}

Result<std::string> rulesToJson(std::span<const AutoTileRuleSet> rules) {
    return detail::guarded([&]() -> Result<std::string> {
        Object o = document(FileKind::Rules);
        Array sets;
        for (const AutoTileRuleSet& s : rules) {
            Object so;
            so.set("name", s.name);
            so.set("terrain", s.terrain.value);
            Array connects;
            for (const TerrainId t : s.connects) {
                connects.push_back(t.value);
            }
            so.set("connects", std::move(connects));
            so.set("mode", nameOf(kModes, s.mode));
            so.set("connectsOutside", s.connectsOutside);
            so.set("rules", rulesValue(s.rules));
            Array transitions;
            for (const TerrainTransition& t : s.transitions) {
                Object to;
                to.set("to", t.to.value);
                to.set("priority", t.priority);
                to.set("rules", rulesValue(t.rules));
                transitions.push_back(std::move(to));
            }
            so.set("transitions", std::move(transitions));
            sets.push_back(std::move(so));
        }
        o.set("ruleSets", std::move(sets));
        return render(std::move(o));
    });
}
Result<std::vector<AutoTileRuleSet>> rulesFromJson(std::string_view text, const DecodeLimits&) {
    using Out = std::vector<AutoTileRuleSet>;
    return load<Out>(text, FileKind::Rules, {"format", "version", "ruleSets"}, [&](JsonReader& r, const Object& o) -> Result<Out> {
        Out out;
        for (const Value& v : r.array(o.find("ruleSets"), "ruleSets")) {
            const std::string w = at("ruleSets", out.size());
            const Object& so = r.object(&v, {"name", "terrain", "connects", "mode", "connectsOutside", "rules", "transitions"}, w);
            AutoTileRuleSet s;
            s.name = r.string(so.find("name"), w + ".name");
            s.terrain.value = r.integer<u16>(so.find("terrain"), w + ".terrain");
            for (const Value& c : r.array(so.find("connects"), w + ".connects", true)) {
                s.connects.push_back({r.integer<u16>(&c, w + ".connects")});
            }
            s.mode = r.enumeration<NeighborMode>(so.find("mode"), kModes, w + ".mode");
            s.connectsOutside = r.boolean(so.find("connectsOutside"), s.connectsOutside, w + ".connectsOutside");
            s.rules = readRules(r, so.find("rules"), w + ".rules");
            for (const Value& t : r.array(so.find("transitions"), w + ".transitions", true)) {
                const std::string tw = at(w + ".transitions", s.transitions.size());
                const Object& to = r.object(&t, {"to", "priority", "rules"}, tw);
                TerrainTransition x;
                x.to.value = r.integer<u16>(to.find("to"), tw + ".to");
                x.priority = r.integerOr<i32>(to.find("priority"), 0, tw + ".priority");
                x.rules = readRules(r, to.find("rules"), tw + ".rules");
                s.transitions.push_back(std::move(x));
            }
            out.push_back(std::move(s));
        }
        return r.failed() ? Result<Out>(r.failure()) : Result<Out>(std::move(out));
    });
}

} // namespace tiloryta
