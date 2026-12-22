// tiloryta — 맵 만들기 · 조회 · 검사 · 변환 도구.
// 종료 코드: 0 성공 · 1 처리 실패 · 2 사용법 오류 · 3 검증에서 문제 발견
// 결과는 stdout, 오류와 경고는 stderr. --json 이면 stdout 은 JSON 문서 하나뿐이다.

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cstdio>
#include <iostream>
#include <iterator>
#include <map>
#include <set>

#include <serivexa/json/Json.hpp>

#include <tiloryta/Tiloryta.hpp>
#include <tiloryta/interop/Csv.hpp>
#include <tiloryta/interop/TiledJson.hpp>
#include <tiloryta/io/Files.hpp>

#if defined(_WIN32)
extern "C" __declspec(dllimport) int __stdcall SetConsoleOutputCP(unsigned int);
#endif

namespace fs = std::filesystem;
using namespace tiloryta;
using serivexa::Array;
using serivexa::Object;
using JsonValue = serivexa::Value;

namespace {

constexpr int kOk = 0;
constexpr int kFailed = 1;
constexpr int kUsage = 2;
constexpr int kInvalid = 3;

constexpr const char* kHelp = R"(tiloryta - tilemap tool

usage:
  tiloryta create --width <n> --height <n> [options]   make an empty map
  tiloryta inspect <file> [--json]                     show what a file contains
  tiloryta stats <map> [--json]                        chunk and memory statistics
  tiloryta validate <map> [options]                    check a map
  tiloryta convert <input> --output <file> [options]   convert between formats
  tiloryta export <map> --format csv --layer <name>    write one tile layer as CSV
  tiloryta benchmark [--width <n> --height <n>]        measure this computer
  tiloryta version

create options:
  --output <file.tlmap>    default: map.tlmap
  --name <text>            default: the file name
  --infinite               no bounds (instead of --width and --height)
  --grid orthogonal|isometric|hexagonal   default: orthogonal
  --tile-width <n> --tile-height <n>      default: 32
  --chunk-size 8|16|32|64|128             default: 32
  --layer <name>[,<name>...]              tile layers, bottom first (default: Ground)
  --encoding binary|json   --no-compress

validate options:
  --tileset <file>[,<file>...]  also check that every tile exists
  --terrain <file>              also check that every terrain exists
  --strict                      warnings count as problems

convert: the input is a .tlmap, .tlset, .tlterrain, .tlrules (binary or JSON), a Tiled JSON map or tileset, or a .csv layer
  --encoding binary|json   default: json when the output ends with .json, otherwise binary
  --no-compress
  --tilesets <directory>   where tilesets of a Tiled map are written (default: next to the output)
  --tileset-id <n>         id for a Tiled tileset, first id for a Tiled map, tileset of CSV numbers (default: 1)
  --csv-format ref|local   cells are "1:5" or plain numbers with -1 for empty (default: ref)
  --allow-outside          a Tiled map may read tilesets outside its own directory

export options:
  --output <file.csv>      default: standard output
  --csv-format ref|local   default: ref

common:
  --json                   print the result as JSON
  --quiet                  do not print warnings

exit codes: 0 success, 1 processing failed, 2 bad usage, 3 validation found problems
)";

struct UsageError {
    std::string message;
};

fs::path toPath(const std::string& utf8) { return fs::path(std::u8string(utf8.begin(), utf8.end())); }
std::string toUtf8(const fs::path& p) {
    const std::u8string s = p.generic_u8string();
    return {s.begin(), s.end()};
}
int report(const Error& e) {
    std::cerr << "tiloryta: error: " << e.describe() << '\n';
    return kFailed;
}

// 이름이 틀린 옵션은 조용히 넘기지 않고 사용법 오류로 끝낸다
class Options {
public:
    Options(std::set<std::string> values, std::set<std::string> flags) : m_values(std::move(values)), m_flags(std::move(flags)) {
        m_flags.insert("json");
        m_flags.insert("quiet");
    }
    void parse(const std::vector<std::string>& args) {
        for (usize i = 0; i < args.size(); ++i) {
            const std::string& a = args[i];
            if (!a.starts_with("--")) {
                positional.push_back(a);
                continue;
            }
            std::string key = a.substr(2);
            std::optional<std::string> inlineValue;
            if (const auto eq = key.find('='); eq != std::string::npos) {
                inlineValue = key.substr(eq + 1);
                key.resize(eq);
            }
            if (m_values.contains(key)) {
                if (!inlineValue && i + 1 >= args.size()) {
                    throw UsageError{"--" + key + " needs a value"};
                }
                m_set[key] = inlineValue ? *inlineValue : args[++i];
            } else if (m_flags.contains(key) && !inlineValue) {
                m_set[key] = "true";
            } else {
                throw UsageError{"unknown option " + a};
            }
        }
    }
    [[nodiscard]] bool flag(const std::string& key) const { return m_set.contains(key); }
    [[nodiscard]] std::optional<std::string> text(const std::string& key) const {
        const auto it = m_set.find(key);
        return it == m_set.end() ? std::nullopt : std::optional(it->second);
    }
    [[nodiscard]] std::vector<std::string> list(const std::string& key) const {
        std::vector<std::string> out;
        std::string rest = text(key).value_or("");
        while (!rest.empty()) {
            const usize comma = rest.find(',');
            out.push_back(rest.substr(0, comma));
            rest = comma == std::string::npos ? "" : rest.substr(comma + 1);
        }
        return out;
    }
    [[nodiscard]] u32 number(const std::string& key, std::optional<u32> fallback, u32 min, u32 max) const {
        const auto t = text(key);
        if (!t) {
            if (!fallback) {
                throw UsageError{"--" + key + " is required"};
            }
            return *fallback;
        }
        u32 v = 0;
        const auto r = std::from_chars(t->data(), t->data() + t->size(), v);
        if (r.ec != std::errc{} || r.ptr != t->data() + t->size() || v < min || v > max) {
            throw UsageError{"--" + key + " needs an integer from " + std::to_string(min) + " to " + std::to_string(max) + ", got '" + *t + "'"};
        }
        return v;
    }
    template <class T>
    [[nodiscard]] T choice(const std::string& key, T fallback, std::initializer_list<std::pair<const char*, T>> choices) const {
        const auto t = text(key);
        if (!t) {
            return fallback;
        }
        std::string names;
        for (const auto& [name, value] : choices) {
            if (*t == name) {
                return value;
            }
            names += (names.empty() ? "" : ", ") + std::string(name);
        }
        throw UsageError{"--" + key + " must be one of: " + names};
    }
    [[nodiscard]] fs::path single(const char* what) const {
        if (positional.size() != 1) {
            throw UsageError{std::string("expected one ") + what};
        }
        return toPath(positional[0]);
    }
    std::vector<std::string> positional;

private:
    std::set<std::string> m_values;
    std::set<std::string> m_flags;
    std::map<std::string, std::string> m_set;
};

int printJson(Object o, int code = kOk) {
    serivexa::json::WriteOptions w;
    w.indent = 2;
    if (auto t = serivexa::json::write(JsonValue(std::move(o)), w)) {
        std::cout << *t << '\n';
        return code;
    }
    return kFailed;
}
void printWarnings(const ImportReport& r, const Options& o) {
    if (o.flag("quiet") || o.flag("json")) {
        return;
    }
    for (const ImportWarning& w : r.warnings) {
        std::cerr << "tiloryta: warning: " << w.where << ": " << w.message << (w.count > 1 ? " (" + std::to_string(w.count) + " times)" : "") << '\n';
    }
}
Array warningsJson(const ImportReport& r) {
    Array out;
    for (const ImportWarning& w : r.warnings) {
        Object o;
        o.set("where", w.where);
        o.set("message", w.message);
        o.set("count", w.count);
        out.push_back(std::move(o));
    }
    return out;
}

SaveOptions saveOptions(const Options& o, const fs::path& output) {
    SaveOptions s;
    s.encoding = o.choice("encoding", output.extension() == ".json" ? FileEncoding::Json : FileEncoding::Binary, {{"binary", FileEncoding::Binary}, {"json", FileEncoding::Json}});
    s.compression = o.flag("no-compress") ? CompressionType::None : CompressionType::Zstd;
    return s;
}

// --- 입력 파일의 종류 ---
enum class Input { Map, Tileset, Terrain, Rules, Chunk, TiledMap, TiledTileset, Csv };
Result<std::string> readFile(const fs::path& path, usize limit = usize{1} << 30) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return makeError(ErrorCode::NotFound, "file cannot be opened", toUtf8(path));
    }
    std::error_code ec;
    const auto size = fs::file_size(path, ec);
    if (ec) {
        return makeError(ErrorCode::IoError, ec.message(), toUtf8(path));
    }
    std::string s(static_cast<usize>(std::min<u64>(size, limit)), '\0');
    in.read(s.data(), static_cast<std::streamsize>(s.size()));
    return s;
}
Result<Input> detect(const fs::path& path) {
    auto head = readFile(path, 64);
    if (!head) {
        return head.failure();
    }
    if (head->starts_with("TLRY")) {
        const auto k = peekFileKind({reinterpret_cast<const u8*>(head->data()), head->size()});
        return k ? Result<Input>(static_cast<Input>(static_cast<int>(*k) - 1)) : k.failure();
    }
    if (path.extension() == ".csv") {
        return Input::Csv;
    }
    const auto text = readFile(path);
    if (!text) {
        return text.failure();
    }
    serivexa::json::ParseOptions po;
    po.allowByteOrderMark = true;
    po.serialization.limits.maxInputBytes = usize{1} << 30;
    po.serialization.limits.maxTotalAllocation = usize{8} << 30;
    po.serialization.limits.maxArrayElements = usize{1} << 28;
    const auto doc = serivexa::json::parse(*text, po);
    if (!doc) {
        return makeError(ErrorCode::ParseError, "not a Tiloryta file and not JSON: " + doc.error().describe(), toUtf8(path));
    }
    const Object* o = doc->getObject();
    const auto string = [&](const char* key) {
        const JsonValue* v = o == nullptr ? nullptr : o->find(key);
        const std::string* s = v == nullptr ? nullptr : v->getString();
        return s == nullptr ? std::string() : *s;
    };
    const std::string format = string("format");
    for (const auto& [name, kind] : {std::pair{"tiloryta.map", Input::Map}, {"tiloryta.tileset", Input::Tileset}, {"tiloryta.terrain", Input::Terrain}, {"tiloryta.rules", Input::Rules}}) {
        if (format == name) {
            return kind;
        }
    }
    if (!string("orientation").empty()) {
        return Input::TiledMap;
    }
    if (string("type") == "tileset") {
        return Input::TiledTileset;
    }
    return makeError(ErrorCode::ParseError, "the JSON is neither a Tiloryta document nor a Tiled map or tileset", toUtf8(path));
}

std::string regionText(const std::optional<TileRegion>& r) {
    return r ? std::to_string(r->width) + " x " + std::to_string(r->height) + " at (" + std::to_string(r->x) + ", " + std::to_string(r->y) + ")" : "infinite";
}
JsonValue regionJson(const std::optional<TileRegion>& r) {
    if (!r) {
        return JsonValue();
    }
    Object o;
    o.set("x", r->x);
    o.set("y", r->y);
    o.set("width", r->width);
    o.set("height", r->height);
    return o;
}
constexpr const char* kGridNames[] = {"orthogonal", "isometric", "hexagonal"};

// --- 명령 ---
int create(const Options& o) {
    if (!o.positional.empty()) {
        throw UsageError{"unexpected argument " + o.positional[0]};
    }
    const fs::path output = toPath(o.text("output").value_or("map.tlmap"));
    TilemapBuilder b(o.text("name").value_or(toUtf8(output.stem())));
    if (o.flag("infinite")) {
        if (o.text("width") || o.text("height")) {
            throw UsageError{"use either --infinite or --width and --height"};
        }
        b.infinite();
    } else {
        const u32 w = o.number("width", std::nullopt, 1, 1u << 20);
        b.size(w, o.number("height", std::nullopt, 1, 1u << 20));
    }
    b.grid(o.choice("grid", GridType::Orthogonal, {{"orthogonal", GridType::Orthogonal}, {"isometric", GridType::Isometric}, {"hexagonal", GridType::Hexagonal}}));
    b.tileSize(o.number("tile-width", 32, 1, 1u << 16), o.number("tile-height", 32, 1, 1u << 16));
    b.chunkSize(o.choice("chunk-size", 32u, {{"8", 8u}, {"16", 16u}, {"32", 32u}, {"64", 64u}, {"128", 128u}}));
    for (const std::string& name : o.text("layer") ? o.list("layer") : std::vector<std::string>{"Ground"}) {
        b.layer(name);
    }
    auto map = b.build();
    if (!map) {
        return report(map.error());
    }
    if (auto r = saveMap(output, *map, saveOptions(o, output)); !r) {
        return report(r.error());
    }
    if (o.flag("json")) {
        Object out;
        out.set("output", toUtf8(output));
        out.set("bounds", regionJson(map->bounds().region));
        return printJson(std::move(out));
    }
    std::cout << "created " << toUtf8(output) << " (" << regionText(map->bounds().region) << ")\n";
    return kOk;
}

Object layerJson(const Tilemap& m, const Layer& l) {
    Object o;
    o.set("id", l.id().value);
    o.set("name", l.name());
    o.set("type", std::string(layerTypeName(l.type())));
    o.set("parent", l.info().parent.value);
    o.set("visible", m.isLayerVisible(l.id()));
    o.set("locked", m.isLayerLocked(l.id()));
    o.set("opacity", m.layerOpacity(l.id()));
    if (l.objects() != nullptr) {
        o.set("objects", static_cast<u64>(l.objects()->objects().size()));
    }
    return o;
}
int inspectMap(const Tilemap& m, const std::vector<ChunkRecord>* chunks, u64 fileSize, const Options& o) {
    const auto chunkCount = [&](LayerId id) { return static_cast<u64>(std::count_if(chunks->begin(), chunks->end(), [&](const ChunkRecord& k) { return k.layer == id; })); };
    if (o.flag("json")) {
        Object out;
        out.set("kind", "map");
        out.set("name", m.name());
        out.set("grid", kGridNames[static_cast<usize>(m.layout().type)]);
        out.set("tileWidth", m.layout().tileWidth);
        out.set("tileHeight", m.layout().tileHeight);
        out.set("bounds", regionJson(m.bounds().region));
        out.set("chunkSize", m.chunkSize());
        out.set("fileSize", fileSize);
        Array tilesets;
        for (const TilesetReference& t : m.tilesets()) {
            Object to;
            to.set("id", t.id.value);
            to.set("name", t.name);
            to.set("source", t.source);
            tilesets.push_back(std::move(to));
        }
        out.set("tilesets", std::move(tilesets));
        Array layers;
        for (const Layer& l : m.layers()) {
            Object lo = layerJson(m, l);
            if (chunks != nullptr && (l.tiles() != nullptr || l.values() != nullptr)) {
                lo.set("chunks", chunkCount(l.id()));
            }
            layers.push_back(std::move(lo));
        }
        out.set("layers", std::move(layers));
        return printJson(std::move(out));
    }
    std::cout << "map        " << m.name() << "\ngrid       " << kGridNames[static_cast<usize>(m.layout().type)] << ", tiles " << m.layout().tileWidth << " x " << m.layout().tileHeight
              << "\nbounds     " << regionText(m.bounds().region) << "\nchunk size " << m.chunkSize() << "\nfile size  " << fileSize << " bytes\ntilesets   " << m.tilesets().size() << '\n';
    for (const TilesetReference& t : m.tilesets()) {
        std::cout << "  " << t.id.value << "  " << t.name << (t.source.empty() ? "" : "  (" + t.source + ")") << '\n';
    }
    std::cout << "layers     " << m.layers().size() << " (bottom first)\n";
    for (const Layer& l : m.layers()) {
        std::cout << "  " << l.id().value << "  " << l.name() << "  [" << layerTypeName(l.type()) << (l.info().visible ? "" : ", hidden") << (l.info().locked ? ", locked" : "") << "]";
        if (l.objects() != nullptr) {
            std::cout << "  " << l.objects()->objects().size() << " objects";
        } else if (chunks != nullptr && (l.tiles() != nullptr || l.values() != nullptr)) {
            std::cout << "  " << chunkCount(l.id()) << " chunks";
        }
        std::cout << '\n';
    }
    return kOk;
}
int inspect(const Options& o) {
    const fs::path path = o.single("file");
    const auto kind = detect(path);
    if (!kind) {
        return report(kind.error());
    }
    std::error_code ec;
    const u64 size = fs::file_size(path, ec);
    const auto simple = [&](Object out, const std::string& text) {
        if (o.flag("json")) {
            out.set("fileSize", size);
            return printJson(std::move(out));
        }
        std::cout << text << '\n';
        return kOk;
    };
    switch (*kind) {
    case Input::Map: {
        const auto head = readFile(path, 4);
        if (head && *head == "TLRY") { // 메타데이터만 읽는다
            const auto f = MapFile::open(path);
            return f ? inspectMap(f->metadata().map, &f->metadata().chunks, size, o) : report(f.error());
        }
        const auto m = loadMap(path);
        return m ? inspectMap(*m, nullptr, size, o) : report(m.error());
    }
    case Input::Tileset: {
        const auto t = loadTileset(path);
        if (!t) {
            return report(t.error());
        }
        Object out;
        out.set("kind", "tileset");
        out.set("id", (*t)->id().value);
        out.set("name", (*t)->name());
        out.set("tiles", static_cast<u64>((*t)->tiles().size()));
        out.set("textures", static_cast<u64>((*t)->textures().size()));
        return simple(std::move(out), "tileset " + std::to_string((*t)->id().value) + "  " + (*t)->name() + "  " + std::to_string((*t)->tiles().size()) + " tiles, " +
                                          std::to_string((*t)->textures().size()) + " textures");
    }
    case Input::Terrain: {
        const auto t = loadTerrain(path);
        if (!t) {
            return report(t.error());
        }
        Object out;
        out.set("kind", "terrain");
        out.set("terrains", static_cast<u64>(t->definitions().size()));
        out.set("movementTypes", static_cast<u64>(t->movementTypes().size()));
        return simple(std::move(out), "terrain  " + std::to_string(t->definitions().size()) + " terrains, " + std::to_string(t->movementTypes().size()) + " movement types");
    }
    case Input::Rules: {
        const auto r = loadRules(path);
        if (!r) {
            return report(r.error());
        }
        Object out;
        out.set("kind", "rules");
        out.set("ruleSets", static_cast<u64>(r->size()));
        return simple(std::move(out), "rules  " + std::to_string(r->size()) + " rule sets");
    }
    default: return report(Error{ErrorCode::Unsupported, "inspect reads .tlmap, .tlset, .tlterrain and .tlrules; convert this file first", toUtf8(path)});
    }
}

int stats(const Options& o) {
    const fs::path path = o.single("map");
    const auto m = loadMap(path);
    if (!m) {
        return report(m.error());
    }
    const TilemapStatistics s = m->statistics();
    std::error_code ec;
    const u64 size = fs::file_size(path, ec);
    if (o.flag("json")) {
        Object out;
        out.set("layers", static_cast<u64>(s.layerCount));
        out.set("tileLayers", static_cast<u64>(s.tileLayerCount));
        out.set("objects", static_cast<u64>(s.objectCount));
        out.set("chunks", static_cast<u64>(s.chunks.chunkCount));
        out.set("nonEmptyCells", s.chunks.nonEmptyCells);
        out.set("overrides", s.chunks.overrideCount);
        out.set("chunkMemoryBytes", static_cast<u64>(s.chunks.memoryBytes));
        out.set("memoryBytes", static_cast<u64>(s.memoryBytes));
        out.set("fileSize", size);
        return printJson(std::move(out));
    }
    std::cout << "layers           " << s.layerCount << " (" << s.tileLayerCount << " tile layers)\nobjects          " << s.objectCount << "\nchunks           " << s.chunks.chunkCount
              << "\nnon-empty cells  " << s.chunks.nonEmptyCells << "\ncell overrides   " << s.chunks.overrideCount << "\nmemory           " << s.memoryBytes << " bytes\nfile             " << size
              << " bytes\n";
    return kOk;
}

int validate(const Options& o) {
    const fs::path path = o.single("map");
    const auto m = loadMap(path);
    if (!m) {
        return report(m.error());
    }
    TilesetRegistry tilesets;
    TerrainRegistry terrains;
    for (const std::string& f : o.list("tileset")) {
        auto t = loadTileset(toPath(f));
        if (!t) {
            return report(t.error());
        }
        if (auto r = tilesets.add(*t); !r) {
            return report(r.error());
        }
    }
    if (const auto f = o.text("terrain")) {
        auto t = loadTerrain(toPath(*f));
        if (!t) {
            return report(t.error());
        }
        terrains = std::move(*t);
    }
    const auto r = validateMap(*m, o.text("tileset") ? &tilesets : nullptr, o.text("terrain") ? &terrains : nullptr);
    if (!r) {
        return report(r.error());
    }
    const bool ok = r->ok() && (!o.flag("strict") || r->issues.empty());
    if (o.flag("json")) {
        Object out;
        out.set("valid", ok);
        Array issues;
        for (const ValidationIssue& i : r->issues) {
            Object io;
            io.set("severity", std::string(validationSeverityName(i.severity)));
            io.set("code", std::string(validationCodeName(i.code)));
            io.set("message", i.message);
            io.set("layer", i.layer.value);
            io.set("count", i.count);
            if (i.coord) {
                io.set("x", i.coord->x);
                io.set("y", i.coord->y);
            }
            issues.push_back(std::move(io));
        }
        out.set("issues", std::move(issues));
        return printJson(std::move(out), ok ? kOk : kInvalid);
    }
    for (const ValidationIssue& i : r->issues) {
        const Layer* l = m->layer(i.layer);
        std::cout << validationSeverityName(i.severity) << ": " << i.message << (l == nullptr ? "" : " (layer '" + l->name() + "')");
        if (i.coord) {
            std::cout << " at (" << i.coord->x << ", " << i.coord->y << ")";
        }
        std::cout << (i.count > 1 ? ", " + std::to_string(i.count) + " times" : "") << '\n';
    }
    std::cout << (ok ? "valid\n" : "problems found\n");
    return ok ? kOk : kInvalid;
}

CsvTileFormat csvFormat(const Options& o) { return o.choice("csv-format", CsvTileFormat::TileRef, {{"ref", CsvTileFormat::TileRef}, {"local", CsvTileFormat::Local}}); }

int convert(const Options& o) {
    const fs::path input = o.single("input file");
    if (!o.text("output")) {
        throw UsageError{"--output is required"};
    }
    const fs::path output = toPath(*o.text("output"));
    const SaveOptions save = saveOptions(o, output);
    const TilesetId id{static_cast<u16>(o.number("tileset-id", 1, 1, TilesetId::kMax))};
    const auto kind = detect(input);
    if (!kind) {
        return report(kind.error());
    }
    ImportReport warnings;
    std::vector<std::string> written;
    const auto finish = [&](const Result<void>& r) {
        if (!r) {
            return report(r.error());
        }
        written.push_back(toUtf8(output));
        printWarnings(warnings, o);
        if (o.flag("json")) {
            Object out;
            Array files;
            for (const std::string& f : written) {
                files.push_back(f);
            }
            out.set("files", std::move(files));
            out.set("warnings", warningsJson(warnings));
            return printJson(std::move(out));
        }
        for (const std::string& f : written) {
            std::cout << "wrote " << f << '\n';
        }
        return kOk;
    };
    switch (*kind) {
    case Input::Map: {
        const auto m = loadMap(input);
        return m ? finish(saveMap(output, *m, save)) : report(m.error());
    }
    case Input::Tileset: {
        const auto t = loadTileset(input);
        return t ? finish(saveTileset(output, **t, save.encoding)) : report(t.error());
    }
    case Input::Terrain: {
        const auto t = loadTerrain(input);
        return t ? finish(saveTerrain(output, *t, save.encoding)) : report(t.error());
    }
    case Input::Rules: {
        const auto r = loadRules(input);
        return r ? finish(saveRules(output, *r, save.encoding)) : report(r.error());
    }
    case Input::TiledTileset: {
        const auto text = readFile(input);
        auto t = text ? importTiledTileset(*text, id) : Result<TiledTileset>(text.failure());
        if (!t) {
            return report(t.error());
        }
        warnings = std::move(t->report);
        return finish(saveTileset(output, *t->tileset, save.encoding));
    }
    case Input::TiledMap: {
        TiledImportOptions io;
        io.firstTilesetId = id;
        auto t = importTiledMapFile(input, io, o.flag("allow-outside"));
        if (!t) {
            return report(t.error());
        }
        warnings = std::move(t->report);
        const fs::path folder = o.text("tilesets") ? toPath(*o.text("tilesets")) : output.parent_path();
        std::error_code ec;
        if (!folder.empty()) {
            fs::create_directories(folder, ec);
        }
        for (const auto& s : t->tilesets) {
            // 타일셋 이름은 파일에서 온 글자다. 폴더를 벗어나지 못하게 번호로 이름 짓는다
            const fs::path file = folder / (toUtf8(output.stem()) + "." + std::to_string(s->id().value) + ".tlset");
            if (auto r = saveTileset(file, *s, FileEncoding::Binary); !r) {
                return report(r.error());
            }
            written.push_back(toUtf8(file));
            const fs::path relative = fs::proximate(file, output.parent_path().empty() ? fs::path(".") : output.parent_path(), ec);
            const TilesetReference ref{s->id(), s->name(), toUtf8(ec ? file : relative)};
            t->map.removeTilesetReference(s->id());
            if (auto r = t->map.addTilesetReference(ref); !r) {
                return report(r.error());
            }
        }
        t->map.setName(toUtf8(input.stem()));
        return finish(saveMap(output, t->map, save));
    }
    case Input::Csv: {
        const auto text = readFile(input);
        if (!text) {
            return report(text.error());
        }
        const auto grid = parseCsv(*text, {.format = csvFormat(o), .tileset = id});
        if (!grid) {
            return report(grid.error());
        }
        auto m = TilemapBuilder(toUtf8(input.stem())).size(std::max(1u, grid->width), std::max(1u, grid->height)).layer("Ground").build();
        if (!m) {
            return report(m.error());
        }
        if (auto r = m->writeRegion(m->layers()[0].id(), {0, 0, grid->width, grid->height}, grid->tiles); !r) {
            return report(r.error());
        }
        return finish(saveMap(output, *m, save));
    }
    case Input::Chunk: break;
    }
    return report(Error{ErrorCode::Unsupported, "chunk files cannot be converted on their own", toUtf8(input)});
}

int exportLayer(const Options& o) {
    const fs::path input = o.single("map");
    (void)o.choice("format", 0, {{"csv", 0}});
    const auto m = loadMap(input);
    if (!m) {
        return report(m.error());
    }
    const Layer* layer = nullptr;
    if (const auto name = o.text("layer")) {
        layer = m->findLayer(*name);
        if (layer == nullptr) {
            return report(Error{ErrorCode::NotFound, "the map has no layer named '" + *name + "'", toUtf8(input)});
        }
    } else {
        const auto tiles = m->filterLayers([](const Layer& l) { return l.type() == LayerType::Tile; });
        if (tiles.size() != 1) {
            throw UsageError{"--layer is required because the map has " + std::to_string(tiles.size()) + " tile layers"};
        }
        layer = m->layer(tiles[0]);
    }
    const auto csv = exportLayerCsv(*m, layer->id(), {.format = csvFormat(o), .region = {}});
    if (!csv) {
        return report(csv.error());
    }
    printWarnings(csv->report, o);
    if (!o.text("output")) {
        if (o.flag("json")) {
            throw UsageError{"--json needs --output"};
        }
        std::cout << csv->text;
        return kOk;
    }
    const fs::path output = toPath(*o.text("output"));
    std::ofstream out(output, std::ios::binary | std::ios::trunc);
    out.write(csv->text.data(), static_cast<std::streamsize>(csv->text.size()));
    out.close();
    if (!out) {
        return report(Error{ErrorCode::IoError, "file cannot be written", toUtf8(output)});
    }
    if (o.flag("json")) {
        Object j;
        j.set("output", toUtf8(output));
        j.set("region", regionJson(csv->region));
        j.set("warnings", warningsJson(csv->report));
        return printJson(std::move(j));
    }
    std::cout << "wrote " << toUtf8(output) << '\n';
    return kOk;
}

int benchmark(const Options& o) {
    if (!o.positional.empty()) {
        throw UsageError{"unexpected argument " + o.positional[0]};
    }
    const u32 w = o.number("width", 1024, 8, 8192);
    const u32 h = o.number("height", 1024, 8, 8192);
    std::vector<std::pair<std::string, f64>> rows;
    const auto time = [&](const char* name, auto&& fn) {
        f64 best = 1e300;
        for (int i = 0; i < 3; ++i) {
            const auto t0 = std::chrono::steady_clock::now();
            fn();
            best = std::min(best, std::chrono::duration<f64, std::milli>(std::chrono::steady_clock::now() - t0).count());
        }
        rows.emplace_back(name, best);
    };
    const TileInstance tile{TileId::make({1}, 1), {}, {}, 0};
    std::optional<Tilemap> map;
    LayerId layer{};
    time("create and fill", [&] {
        map = *TilemapBuilder("bench").size(w, h).layer("a").build();
        layer = map->layers()[0].id();
        (void)map->fillRegion(layer, {0, 0, w, h}, tile);
    });
    volatile u64 sink = 0;
    time("read every tile", [&] {
        u64 sum = 0;
        for (u32 y = 0; y < h; ++y) {
            for (u32 x = 0; x < w; ++x) {
                sum += map->getTile(layer, {static_cast<i32>(x), static_cast<i32>(y)}).id.value;
            }
        }
        sink = sum;
    });
    u64 seed = 1;
    time("write 100000 random tiles", [&] {
        for (int i = 0; i < 100'000; ++i) {
            seed = seed * 6364136223846793005ull + 1442695040888963407ull;
            (void)map->setTile(layer, {static_cast<i32>((seed >> 33) % w), static_cast<i32>((seed >> 12) % h)}, TileId::make({1}, static_cast<u32>(seed >> 60)));
        }
    });
    std::vector<u8> bytes;
    time("save (zstd, memory)", [&] { bytes = *encodeMap(*map, {&zstdCodec()}); });
    time("load (zstd, memory)", [&] { sink = decodeMap(bytes, {&zstdCodec(), {}})->layers().size(); });
    const u64 memory = map->statistics().memoryBytes;
#if defined(NDEBUG)
    const char* config = "Release";
#else
    const char* config = "Debug";
#endif
    if (o.flag("json")) {
        Object out;
        out.set("width", w);
        out.set("height", h);
        out.set("configuration", config);
        out.set("memoryBytes", memory);
        out.set("fileBytes", static_cast<u64>(bytes.size()));
        Object times;
        for (const auto& [name, ms] : rows) {
            times.set(name, ms);
        }
        out.set("milliseconds", std::move(times));
        return printJson(std::move(out));
    }
    std::printf("%u x %u, %s, best of 3\n", w, h, config);
    for (const auto& [name, ms] : rows) {
        std::printf("  %-28s %10.3f ms\n", name.c_str(), ms);
    }
    std::printf("  %-28s %10llu bytes\n  %-28s %10llu bytes\n", "map memory", static_cast<unsigned long long>(memory), "file size", static_cast<unsigned long long>(bytes.size()));
    return kOk;
}

struct Command {
    const char* name;
    int (*run)(const Options&);
    std::set<std::string> values;
    std::set<std::string> flags;
};
int run(const std::vector<std::string>& args) {
    if (args.empty()) {
        std::cerr << kHelp;
        return kUsage;
    }
    if (args[0] == "help" || args[0] == "--help" || args[0] == "-h") {
        std::cout << kHelp;
        return kOk;
    }
    if (args[0] == "version" || args[0] == "--version") {
        std::cout << "tiloryta " << libraryVersionString() << '\n';
        return kOk;
    }
    const std::vector<Command> commands{
        {"create", create, {"width", "height", "output", "name", "grid", "tile-width", "tile-height", "chunk-size", "layer", "encoding"}, {"infinite", "no-compress"}},
        {"inspect", inspect, {}, {}},
        {"stats", stats, {}, {}},
        {"validate", validate, {"tileset", "terrain"}, {"strict"}},
        {"convert", convert, {"output", "encoding", "tilesets", "tileset-id", "csv-format"}, {"no-compress", "allow-outside"}},
        {"export", exportLayer, {"format", "layer", "output", "csv-format"}, {}},
        {"benchmark", benchmark, {"width", "height"}, {}},
    };
    for (const Command& c : commands) {
        if (args[0] == c.name) {
            Options o(c.values, c.flags);
            o.parse({args.begin() + 1, args.end()});
            return c.run(o);
        }
    }
    throw UsageError{"unknown command '" + args[0] + "'"};
}
int guardedRun(const std::vector<std::string>& args) {
    try {
        return run(args);
    } catch (const UsageError& e) {
        std::cerr << "tiloryta: " << e.message << "\nrun 'tiloryta help' for usage\n";
        return kUsage;
    } catch (const std::exception& e) {
        std::cerr << "tiloryta: error: " << e.what() << '\n';
        return kFailed;
    }
}

} // namespace

#if defined(_WIN32)
int wmain(int argc, wchar_t** argv) {
    SetConsoleOutputCP(65001);
    std::vector<std::string> args;
    for (int i = 1; i < argc; ++i) {
        const std::u8string s = fs::path(argv[i]).u8string();
        args.emplace_back(s.begin(), s.end());
    }
    return guardedRun(args);
}
#else
int main(int argc, char** argv) { return guardedRun({argv + 1, argv + argc}); }
#endif
