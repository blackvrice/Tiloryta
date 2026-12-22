#include <random>
#include <fstream>

#include <tiloryta/interop/Csv.hpp>
#include <tiloryta/interop/TiledJson.hpp>
#include <tiloryta/io/Files.hpp>

#include "Fixture.hpp"
using namespace testutil;
namespace fs = std::filesystem;

namespace {
struct TempDir {
    fs::path path;
    TempDir() {
        // 여러 구성의 시험을 동시에 돌려도 겹치지 않게 새 폴더를 만든다 (create_directory 는 이미 있으면 거짓)
        std::random_device seed;
        do {
            const std::string name = std::to_string(seed());
            path = fs::temp_directory_path() / (std::u8string(u8"tiloryta-io-한글-") + std::u8string(name.begin(), name.end()));
        } while (!fs::create_directory(path));
    }
    ~TempDir() {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
};
void write(const fs::path& p, std::string_view s) { std::ofstream(p, std::ios::binary).write(s.data(), static_cast<std::streamsize>(s.size())); }
bool warned(const ImportReport& r, std::string_view text) {
    return std::any_of(r.warnings.begin(), r.warnings.end(), [&](const ImportWarning& w) { return w.message.find(text) != std::string::npos; });
}
} // namespace

TEST_CASE("json: 모든 자산의 왕복") {
    for (const bool finite : {false, true}) {
        const Tilemap m = richMap(finite ? 11 : 12, finite);
        const auto text = mapToJson(m);
        REQUIRE(text);
        const auto back = mapFromJson(*text);
        REQUIRE_MESSAGE(back, back.error().message << " / " << back.error().context);
        checkSame(m, *back);
        CHECK(*mapToJson(*back) == *text);
        CHECK(*encodeMap(*back) == *encodeMap(m)); // JSON 을 거쳐도 바이너리가 같다
    }
    World w;
    for (const auto& s : {w.tilesets.get({1}), atlasTileset()}) {
        const auto back = tilesetFromJson(*tilesetToJson(*s));
        REQUIRE_MESSAGE(back, back.error().message << " / " << back.error().context);
        checkSame(*s, **back);
    }
    CHECK(*terrainFromJson(*terrainToJson(w.terrains)) == w.terrains);
    CHECK(*rulesFromJson(*rulesToJson(someRules())) == someRules());
    auto hex = TilemapBuilder("h").size(8, 8).grid(GridType::Hexagonal).build();
    checkSame(*hex, *mapFromJson(*mapToJson(*hex)));
}
TEST_CASE("json: 잘못된 문서") {
    const std::string good = *mapToJson(richMap());
    const auto replaced = [&](std::string_view from, std::string_view to) {
        std::string s = good;
        const usize at = s.find(from);
        REQUIRE(at != std::string::npos);
        return mapFromJson(s.replace(at, from.size(), to));
    };
    CHECK(replaced("\"version\": 1", "\"version\": 9").error().code == ErrorCode::VersionMismatch);
    CHECK(replaced("tiloryta.map", "tiloryta.tileset").error().code == ErrorCode::ValidationFailed);
    CHECK(replaced("\"chunkSize\"", "\"chunksize\"").error().message.find("unknown field") != std::string::npos);
    CHECK_FALSE(replaced("\"chunkSize\": 16", "\"chunkSize\": 17"));
    CHECK_FALSE(replaced("\"tiles\": [", "\"tiles\": [\".*16\","));
    CHECK_FALSE(replaced("\"parent\": 1", "\"parent\": 4")); // 묶음이 아니다
    CHECK_FALSE(replaced("\"id\": 2", "\"id\": 1"));
    CHECK_FALSE(mapFromJson(std::string_view(good).substr(0, good.size() / 2)));
    CHECK_FALSE(mapFromJson("[]"));
    CHECK_FALSE(mapFromJson(""));
    DecodeLimits tight;
    tight.maxCellBytes = 100;
    CHECK(mapFromJson(good, tight).error().code == ErrorCode::OutOfRange);
    Rng rng(4); // 아무 글자나 바꿔도 죽지 않는다
    for (int i = 0; i < 150; ++i) {
        std::string s = good;
        s[static_cast<usize>(rng.range(0, static_cast<i32>(s.size()) - 1))] = static_cast<char>(rng.range(32, 126));
        if (const auto r = mapFromJson(s)) {
            CHECK(encodeMap(*r));
        }
    }
}
TEST_CASE("files: 저장과 불러오기") {
    TempDir d;
    const Tilemap m = richMap();
    const fs::path a = d.path / u8"지도.tlmap";
    REQUIRE(saveMap(a, m));
    checkSame(m, *loadMap(a));
    const fs::path raw = d.path / "raw.tlmap";
    REQUIRE(saveMap(raw, m, {FileEncoding::Binary, CompressionType::None}));
    checkSame(m, *loadMap(raw));
    CHECK(fs::file_size(a) < fs::file_size(raw));
    REQUIRE(saveMap(d.path / "m.json", m, {FileEncoding::Json}));
    checkSame(m, *loadMap(d.path / "m.json"));
    World w;
    REQUIRE(saveTileset(d.path / "t.tlset", *w.tilesets.find(TilesetId{1})));
    checkSame(*w.tilesets.find(TilesetId{1}), **loadTileset(d.path / "t.tlset"));
    REQUIRE(saveTerrain(d.path / "t.tlterrain", w.terrains, FileEncoding::Json));
    CHECK(*loadTerrain(d.path / "t.tlterrain") == w.terrains);
    REQUIRE(saveRules(d.path / "r.tlrules", someRules()));
    CHECK(*loadRules(d.path / "r.tlrules") == someRules());

    CHECK(loadMap(d.path / "none.tlmap").error().code == ErrorCode::NotFound);
    CHECK(loadMap(d.path / "t.tlset").error().code == ErrorCode::ValidationFailed);
    std::string bytes;
    {
        std::ifstream in(a, std::ios::binary);
        bytes.assign(std::istreambuf_iterator<char>(in), {});
    }
    write(d.path / "cut.tlmap", std::string_view(bytes).substr(0, bytes.size() - 5));
    CHECK_FALSE(loadMap(d.path / "cut.tlmap"));
    CHECK_FALSE(MapFile::open(d.path / "cut.tlmap"));
    // 코어만으로 압축된 파일을 열면 무엇이 필요한지 알려 준다
    const auto core = decodeMap({reinterpret_cast<const u8*>(bytes.data()), bytes.size()});
    CHECK(core.error().code == ErrorCode::Unsupported);
    // 저장에 실패해도 있던 파일은 그대로다
    fs::create_directories(d.path / "folder.tlmap" / "x");
    CHECK_FALSE(saveMap(d.path / "folder.tlmap", m));
    CHECK(fs::exists(d.path / "folder.tlmap" / "x"));
    usize files = 0;
    for (const auto& e : fs::directory_iterator(d.path)) {
        files += e.is_regular_file() ? 1u : 0u;
    }
    CHECK(files == 7); // 임시 파일이 남지 않는다
}
TEST_CASE("files: 필요한 청크만 읽기") {
    TempDir d;
    const Tilemap m = richMap();
    REQUIRE(saveMap(d.path / "m.tlmap", m));
    auto f = MapFile::open(d.path / "m.tlmap");
    REQUIRE(f);
    Tilemap part = f->metadata().map;
    const LayerId ground = m.layers()[1].id();
    CHECK(*f->loadChunk(ground, {0, 0}, part));
    CHECK_FALSE(*f->loadChunk(ground, {99, 0}, part));
    CHECK(part.getTile(ground, {3, 3}) == m.getTile(ground, {3, 3}));
    CHECK(part.layer(ground)->tiles()->storage().chunkCount() == 1);
    CHECK(*f->loadRegion({-1, -1, 2, 2}, part) >= 4);
    CHECK(*f->loadRegion({-1000, -1000, 2000, 2000}, part) == f->metadata().chunks.size());
    checkSame(m, part);
}
TEST_CASE("files: 폴더에 청크를 두는 무한 맵") {
    TempDir d;
    DirectoryChunkSource source(d.path / "chunks");
    Rng rng(8);
    std::vector<TileWrite> all;
    {
        ChunkStorage s(16, std::nullopt);
        ChunkManager manager(s, source);
        for (int i = 0; i < 300; ++i) {
            const TileCoord c{rng.range(-100, 100), rng.range(-100, 100)};
            REQUIRE(manager.request(s.chunkOf(c)));
            const TileInstance t{World::id(static_cast<u32>(rng.range(0, 30))), {}, {}, 0};
            s.set(c, t);
            std::erase_if(all, [&](const TileWrite& w) { return w.coord == c; });
            all.push_back({c, t});
            if (i % 40 == 0) {
                REQUIRE(manager.unloadOutside({c.x - 20, c.y - 20, 40, 40}));
            }
        }
        REQUIRE(manager.flush());
    }
    ChunkStorage s(16, std::nullopt);
    ChunkManager manager(s, source);
    REQUIRE(manager.requestRegion({-100, -100, 201, 201}));
    for (const TileWrite& w : all) {
        CHECK(s.get(w.coord) == w.tile);
    }
    fs::copy_file(source.pathOf(s.chunkOf(all[0].coord)), source.pathOf({500, 500}));
    CHECK(source.load({500, 500}, s).error().code == ErrorCode::ValidationFailed);
}
TEST_CASE("csv: 내보내기와 가져오기") {
    Tilemap m = richMap();
    const LayerId decor = m.layers()[2].id();
    auto out = exportLayerCsv(m, decor);
    REQUIRE(out);
    CHECK(out->region == TileRegion{0, 0, 16, 16});
    CHECK(out->report.warnings.empty());
    Tilemap n = makeMap(16, 16);
    const LayerId l = *n.addTileLayer("l");
    REQUIRE(importLayerCsv(out->text, n, l));
    CHECK(n.getTile(l, {15, 15}) == m.getTile(decor, {15, 15}));
    const LayerId ground = m.layers()[1].id();
    out = exportLayerCsv(m, ground);
    CHECK(warned(out->report, "transform"));
    CHECK(warned(out->report, "cell properties"));
    auto grid = parseCsv(out->text);
    REQUIRE(grid);
    bool same = true;
    for (u32 i = 0; i < grid->tiles.size(); ++i) {
        const TileCoord c{out->region.x + static_cast<i32>(i % grid->width), out->region.y + static_cast<i32>(i / grid->width)};
        same = same && grid->tiles[i].id == m.getTile(ground, c).id;
    }
    CHECK(same);
    CHECK(exportLayerCsv(m, ground, {.format = CsvTileFormat::Local}).error().code == ErrorCode::ValidationFailed);

    const CsvImportOptions local{.format = CsvTileFormat::Local, .tileset = {1}, .origin = {1, 1}};
    REQUIRE(importLayerCsv("\xEF\xBB\xBF" "1,-1\r\n3, 4\r\n", n, l, local));
    CHECK(n.getTile(l, {1, 1}).id == World::id(1));
    CHECK(n.getTile(l, {2, 1}).id.isEmpty());
    CHECK(n.getTile(l, {2, 2}).id == World::id(4));
    CHECK(exportLayerCsv(n, l, {.format = CsvTileFormat::Local, .region = TileRegion{1, 1, 2, 2}})->text == "1,-1\n3,4\n");
    CHECK(parseCsv("1,2\n3\n", local).error().context == "line 2");
    CHECK_FALSE(parseCsv("1,x\n", local));
    CHECK_FALSE(parseCsv("1:2,3\n"));
    CHECK_FALSE(parseCsv("99999999999\n", local));
    CHECK(importLayerCsv("1,1\n", n, l, {.format = CsvTileFormat::Local, .tileset = {1}, .origin = {15, 0}}).error().code == ErrorCode::OutOfRange);
}

namespace {
const char* kTiledMap = R"({
 "type":"map","version":"1.10","tiledversion":"1.10.2","orientation":"orthogonal","renderorder":"right-down","width":4,"height":3,
 "tilewidth":32,"tileheight":32,"infinite":false,"nextlayerid":9,"nextobjectid":9,"backgroundcolor":"#80102030","class":"level",
 "properties":[{"name":"speed","type":"float","value":2},{"name":"n","type":"int","value":3},{"name":"nested","type":"class","value":{}}],
 "tilesets":[
  {"firstgid":1,"name":"ground","image":"g.png","imagewidth":128,"imageheight":64,"tilewidth":32,"tileheight":32,"margin":0,"spacing":0,"columns":4,"tilecount":8,
   "wangsets":[],
   "tiles":[{"id":2,"type":"water","animation":[{"tileid":2,"duration":100},{"tileid":3,"duration":200}],
     "properties":[{"name":"deep","type":"bool","value":true}],
     "objectgroup":{"type":"objectgroup","objects":[{"id":1,"x":0,"y":0,"width":32,"height":32}]}},
    {"id":4,"objectgroup":{"objects":[{"id":1,"x":16,"y":0,"width":16,"height":32}]}}]},
  {"firstgid":9,"name":"props","tilewidth":64,"tileheight":64,"margin":0,"spacing":0,"columns":0,"tilecount":2,"grid":{"width":1,"height":1,"orientation":"orthogonal"},
   "tiles":[{"id":0,"image":"tree.png","imagewidth":32,"imageheight":64},{"id":5,"image":"rock.png","imagewidth":64,"imageheight":32}]}],
 "layers":[
  {"id":1,"name":"Ground","type":"tilelayer","visible":true,"opacity":1,"x":0,"y":0,"width":4,"height":3,
   "data":[1,2,3,4, 2147483649,1073741825,536870913,2684354561, 0,9,14,13]},
  {"id":2,"name":"Folder","type":"group","visible":false,"opacity":0.5,"x":0,"y":0,"tintcolor":"#ff0000","layers":[
   {"id":3,"name":"Things","type":"objectgroup","draworder":"topdown","visible":true,"opacity":1,"x":0,"y":0,"offsetx":5,"parallaxx":0.5,"objects":[
     {"id":1,"name":"spawn","type":"start","x":10,"y":20,"width":0,"height":0,"rotation":0,"visible":true,"point":true},
     {"id":2,"name":"zone","type":"","x":0,"y":0,"width":64,"height":32,"rotation":45,"visible":true},
     {"id":3,"name":"tri","type":"","x":5,"y":5,"width":0,"height":0,"rotation":0,"visible":true,"polygon":[{"x":0,"y":0},{"x":10,"y":0},{"x":0,"y":10}]},
     {"id":7,"name":"tree","type":"","x":32,"y":96,"width":32,"height":64,"rotation":0,"visible":true,"gid":9},
     {"id":8,"name":"t","type":"","x":1,"y":1,"width":10,"height":10,"rotation":0,"visible":true,"text":{"text":"hi"}}]}]},
  {"id":4,"name":"Sky","type":"imagelayer","image":"sky.png","visible":true,"opacity":1,"x":0,"y":0,"repeatx":true}]})";
} // namespace

TEST_CASE("tiled: 직교 맵") {
    const auto t = importTiledMap(kTiledMap);
    REQUIRE_MESSAGE(t, t.error().message << " / " << t.error().context);
    const Tilemap& m = t->map;
    CHECK(m.bounds().region == TileRegion{0, 0, 4, 3});
    CHECK(m.descriptor().settings.background == Color{0x10, 0x20, 0x30, 0x80});
    CHECK(*m.descriptor().properties.get<f64>("speed") == 2.0);
    CHECK(*m.descriptor().properties.get<std::string>("class") == "level");
    REQUIRE(m.layers().size() == 4);
    const LayerId g = m.layers()[0].id();
    CHECK(m.getTile(g, {3, 0}).id == TileId::make({1}, 3));
    // 반전: gid 의 맨 위 세 비트. Tiled 의 대각선 → 좌우 → 상하 순서
    CHECK(m.getTile(g, {0, 1}).transform == TileTransform::make(0, true));
    CHECK(m.getTile(g, {1, 1}).transform.apply({0, 0}) == Vec2{0, 1});
    CHECK(m.getTile(g, {2, 1}).transform.apply({1, 0}) == Vec2{0, 1});
    CHECK(m.getTile(g, {3, 1}).transform == TileTransform::make(1)); // D + H = 시계 방향 90도
    CHECK(m.getTile(g, {0, 2}).id.isEmpty());
    CHECK(m.getTile(g, {1, 2}).id == TileId::make({2}, 0));
    CHECK(m.getTile(g, {2, 2}).id == TileId::make({2}, 5));
    CHECK(m.getTile(g, {3, 2}).id.isEmpty()); // 타일셋에 없는 번호
    CHECK(warned(t->report, "in no tileset"));
    CHECK(warned(t->report, "tintcolor"));
    CHECK(warned(t->report, "wangsets"));
    CHECK(warned(t->report, "nested"));
    CHECK(warned(t->report, "text objects"));
    CHECK_FALSE(warned(t->report, "draworder"));
    REQUIRE(t->tilesets.size() == 2);
    const TileDefinition& water = *t->tilesets[0]->find(2u);
    CHECK(water.metadata.category == "water");
    CHECK(water.properties.collision == TileCollision::full());
    CHECK(water.animation.frames.size() == 2);
    CHECK(*water.properties.custom.get<bool>("deep"));
    CHECK(t->tilesets[0]->find(4u)->properties.collision == TileCollision::fromRects({{0.5f, 0, 0.5f, 1}}));
    const LayerId things = m.findLayer("Things")->id();
    CHECK_FALSE(m.isLayerVisible(things));
    CHECK(m.layerOffset(things).x == 5);
    const ObjectLayer& o = *m.layer(things)->objects();
    CHECK(o.objects().size() == 5);
    CHECK(o.find("spawn")->shape == MapObjectShape::Point);
    CHECK(o.find("spawn")->type == "start");
    CHECK(o.find("zone")->rotation == 45);
    CHECK(o.find("tri")->points.size() == 3);
    CHECK(o.find("tree")->position == WorldCoord{32, 32}); // 왼쪽 아래 → 왼쪽 위
    CHECK(m.findLayer("Sky")->image()->repeatX);
    TilesetRegistry reg;
    for (const auto& s : t->tilesets) {
        REQUIRE(reg.add(s));
    }
    CHECK(validateMap(m, &reg)->ok());
    checkSame(m, *decodeMap(*encodeMap(m)));
}
TEST_CASE("tiled: 무한 맵 · base64 · 압축 · 육각 · 등각") {
    const auto doc = [](std::string head, std::string layer) {
        return R"({"type":"map",)" + head + R"(,"tilewidth":32,"tileheight":32,"width":2,"height":2,"tilesets":[{"firstgid":1,"name":"g","image":"g.png","imagewidth":130,"imageheight":66,)"
               R"("tilewidth":32,"tileheight":32,"margin":1,"spacing":0,"columns":4,"tilecount":8}],"layers":[{"id":1,"name":"L","type":"tilelayer",)" + layer + "}]}";
    };
    const std::string ortho = R"("orientation":"orthogonal","infinite":)";
    const auto check = [](const Result<TiledMap>& r, TileCoord at) {
        REQUIRE_MESSAGE(r, r.error().message << " / " << r.error().context);
        const LayerId l = r->map.layers()[0].id();
        for (i32 i = 0; i < 4; ++i) {
            CHECK(r->map.getTile(l, {at.x + i % 2, at.y + i / 2}).id == TileId::make({1}, static_cast<u32>(i)));
        }
    };
    check(importTiledMap(doc(ortho + "true", R"("chunks":[{"x":-16,"y":-2,"width":2,"height":2,"data":[1,2,3,4]}])")), {-16, -2});
    const std::string b64 = R"("width":2,"height":2,"encoding":"base64",)";
    check(importTiledMap(doc(ortho + "false", b64 + R"("data":"AQAAAAIAAAADAAAABAAAAA==")")), {0, 0});
    check(importTiledMap(doc(ortho + "false", b64 + R"("compression":"zlib","data":"eJwFwQEBAAAIAiBM/28OgkMxPABgAAs=")")), {0, 0});
    check(importTiledMap(doc(ortho + "false", b64 + R"("compression":"gzip","data":"H4sIAAAAAAAC/2NkYGBgAmJmIGZhYGAAAO/UBa8QAAAA")")), {0, 0});
    CHECK_FALSE(importTiledMap(doc(ortho + "false", b64 + R"("data":"AQAAAAIAAAA=")")));
    CHECK_FALSE(importTiledMap(doc(ortho + "false", b64 + R"("data":"!!!!")")));
    CHECK_FALSE(importTiledMap(doc(ortho + "false", b64 + R"("compression":"zlib","data":"AQAAAAIAAAADAAAABAAAAA==")")));
    CHECK_FALSE(importTiledMap(doc(ortho + "false", R"("width":2,"height":2,"data":[1,2,3])")));
    CHECK(importTiledMap(doc(R"("orientation":"staggered")", "\"data\":[]")).error().code == ErrorCode::Unsupported);
    const auto hex = importTiledMap(doc(R"("orientation":"hexagonal","staggeraxis":"y","staggerindex":"even","hexsidelength":16)", R"("width":2,"height":2,"data":[1,2,3,4])"));
    check(hex, {0, 0});
    CHECK(hex->map.layout().hexOffset == HexOffset::Even);
    CHECK(hex->map.layout().hexOrientation == HexOrientation::PointyTop);
    CHECK(hex->report.warnings.empty());

    const auto iso = importTiledMap(R"({"orientation":"isometric","tilewidth":64,"tileheight":32,"width":8,"height":8,"layers":[{"name":"o","type":"objectgroup","objects":[
        {"id":1,"name":"p","x":64,"y":32,"point":true},{"id":2,"name":"r","x":32,"y":32,"width":32,"height":32}]}]})");
    REQUIRE(iso);
    const ObjectLayer& o = *iso->map.layers()[0].objects();
    const CoordinateConverter c = iso->map.converter();
    CHECK(*c.worldToTile({o.find("p")->position.x, o.find("p")->position.y + 1}) == TileCoord{2, 1});
    CHECK(o.find("r")->contains(c.tileCenter({1, 1})));
    CHECK_FALSE(o.find("r")->contains(c.tileCenter({2, 1})));
}
TEST_CASE("tiled: 외부 타일셋과 잘못된 문서") {
    TempDir d;
    fs::create_directories(d.path / "maps" / "sets");
    const std::string map = R"({"orientation":"orthogonal","tilewidth":16,"tileheight":16,"width":1,"height":1,"tilesets":[{"firstgid":1,"source":"SRC"}],
        "layers":[{"name":"L","type":"tilelayer","width":1,"height":1,"data":[2]}]})";
    const std::string set = R"({"type":"tileset","name":"ext","image":"e.png","imagewidth":32,"imageheight":16,"tilewidth":16,"tileheight":16,"columns":2,"tilecount":2})";
    const auto with = [&](const std::string& src) { return std::string(map).replace(map.find("SRC"), 3, src); };
    write(d.path / "maps" / "sets" / "e.tsj", set);
    write(d.path / "e.tsj", set);
    write(d.path / "maps" / "sets" / "e.tsx", "<?xml version=\"1.0\"?><tileset/>");
    write(d.path / "maps" / "m.tmj", with("sets/e.tsj"));
    const auto t = importTiledMapFile(d.path / "maps" / "m.tmj");
    REQUIRE_MESSAGE(t, t.error().message);
    CHECK(t->map.tilesets()[0] == TilesetReference{{1}, "ext", "sets/e.tsj"});
    CHECK(t->map.getTile(t->map.layers()[0].id(), {0, 0}).id == TileId::make({1}, 1));
    CHECK(importTiledMap(with("a.tsj")).error().code == ErrorCode::NotFound);
    write(d.path / "maps" / "out.tmj", with("../e.tsj"));
    CHECK(importTiledMapFile(d.path / "maps" / "out.tmj").error().code == ErrorCode::PermissionDenied);
    CHECK(importTiledMapFile(d.path / "maps" / "out.tmj", {}, true));
    write(d.path / "maps" / "x.tmj", with("sets/e.tsx"));
    CHECK(importTiledMapFile(d.path / "maps" / "x.tmj").error().code == ErrorCode::Unsupported);
    CHECK_FALSE(importTiledMap("{}"));
    CHECK_FALSE(importTiledMap("[1]"));
    Rng rng(2);
    const std::string good = kTiledMap;
    for (int i = 0; i < 400; ++i) {
        std::string s = good;
        s[static_cast<usize>(rng.range(0, static_cast<i32>(s.size()) - 1))] = static_cast<char>(rng.range(32, 126));
        if (const auto r = importTiledMap(s)) {
            CHECK(encodeMap(r->map));
        }
    }
    CHECK(importTiledTileset(set, {5}));
}
