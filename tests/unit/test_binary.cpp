#include <bit>

#include "Fixture.hpp"
using namespace testutil;

namespace {
// 문서에 적은 체크섬을 따로 구현한다. 체크섬까지 고친 조작 파일을 만들 때 쓴다
u64 sum(std::span<const u8> b, u64 h = 0x5449'4C4F'5259'5441ull) {
    h ^= b.size() * 0x9E37'79B9'7F4A'7C15ull;
    const auto word = [&](usize i, usize n) {
        u64 w = 0;
        for (usize k = 0; k < n; ++k) {
            w |= u64{b[i + k]} << (8 * k);
        }
        return w;
    };
    usize i = 0;
    for (; i + 8 <= b.size(); i += 8) {
        h = std::rotl((h ^ word(i, 8)) * 0xBF58'476D'1CE4'E5B9ull, 29);
    }
    h ^= word(i, b.size() - i);
    h += 0x9E37'79B9'7F4A'7C15ull;
    h = (h ^ (h >> 30)) * 0xBF58'476D'1CE4'E5B9ull;
    h = (h ^ (h >> 27)) * 0x94D0'49BB'1331'11EBull;
    return h ^ (h >> 31);
}
u64 get(const std::vector<u8>& b, usize at, usize n) {
    u64 v = 0;
    for (usize k = 0; k < n; ++k) {
        v |= u64{b[at + k]} << (8 * k);
    }
    return v;
}
void put(std::vector<u8>& b, usize at, u64 v, usize n) {
    for (usize k = 0; k < n; ++k) {
        b[at + k] = static_cast<u8>(v >> (8 * k));
    }
}
// 모든 체크섬을 내용에 맞게 다시 쓴다
void reseal(std::vector<u8>& b) {
    const usize n = static_cast<usize>(get(b, 12, 4));
    if (n > 16 || 64 + n * 32 > b.size()) {
        return;
    }
    const auto entry = [&](usize i, usize field) { return static_cast<usize>(get(b, 64 + i * 32 + field, 8)); };
    const auto ok = [&](usize i) { return entry(i, 8) <= b.size() && entry(i, 16) <= b.size() - entry(i, 8); };
    for (usize i = 0; i < n; ++i) {
        if (get(b, 64 + i * 32, 4) == 6 && ok(i)) { // 청크 색인
            for (usize d = 0; d < n; ++d) {
                if (get(b, 64 + d * 32, 4) != 7 || !ok(d)) {
                    continue;
                }
                for (usize at = entry(i, 8) + 8; at + 40 <= entry(i, 8) + entry(i, 16); at += 40) {
                    const u64 off = get(b, at + 16, 8);
                    const u64 size = get(b, at + 24, 4);
                    if (off <= entry(d, 16) && size <= entry(d, 16) - off) {
                        put(b, at + 32, sum(std::span(b).subspan(entry(d, 8) + static_cast<usize>(off), static_cast<usize>(size))), 8);
                    }
                }
            }
        }
    }
    for (usize i = 0; i < n; ++i) {
        if (get(b, 64 + i * 32, 4) != 7 && ok(i)) {
            put(b, 64 + i * 32 + 24, sum(std::span(b).subspan(entry(i, 8), entry(i, 16))), 8);
        }
    }
    put(b, 32, sum(std::span(b).subspan(64, n * 32), sum(std::span(b).first(32))), 8);
}
} // namespace

TEST_CASE("binary: 맵 왕복") {
    for (const bool finite : {false, true}) {
        const Tilemap m = richMap(finite ? 5 : 6, finite);
        const auto bytes = encodeMap(m);
        REQUIRE(bytes);
        const auto back = decodeMap(*bytes);
        REQUIRE_MESSAGE(back, back.error().message);
        checkSame(m, *back);
        CHECK(*encodeMap(*back) == *bytes); // 같은 내용은 같은 바이트
        back->layers()[1].tiles()->storage().forEachChunk([](const TileChunk& k) { CHECK(k.state() == ChunkState::Clean); });
    }
    const Tilemap empty = makeMap(8, 8);
    checkSame(empty, *decodeMap(*encodeMap(empty)));
}
TEST_CASE("binary: 타일셋 · 지형 · 규칙 왕복") {
    World w;
    const auto check = [](const Tileset& s) {
        const auto back = decodeTileset(*encodeTileset(s));
        REQUIRE_MESSAGE(back, back.error().message);
        checkSame(s, **back);
    };
    check(*w.tilesets.find(TilesetId{1}));
    check(*atlasTileset());
    TerrainDefinition d = *w.terrains.find(w.forest);
    d.properties.cost.overrides[w.air.value] = 3;
    REQUIRE(d.properties.custom.set("cover", 0.5));
    REQUIRE(w.terrains.replace(d));
    CHECK(*decodeTerrain(*encodeTerrain(w.terrains)) == w.terrains);
    CHECK(*decodeRules(*encodeRules(someRules())) == someRules());
}
TEST_CASE("binary: 청크 왕복과 부분 읽기") {
    const Tilemap m = richMap();
    const ChunkStorage& s = m.layers()[1].tiles()->storage();
    ChunkStorage into(16, std::nullopt);
    s.forEachChunk([&](const TileChunk& k) {
        const auto c = decodeChunk(*encodeChunk(k), into);
        REQUIRE(c);
        CHECK(*c == k.coord());
    });
    CHECK(into.sameContent(s));
    ChunkStorage other(32, std::nullopt);
    CHECK(decodeChunk(*encodeChunk(*s.find(ChunkCoord{0, 0})), other).error().code == ErrorCode::ValidationFailed);

    const auto bytes = *encodeMap(m);
    const auto need = mapMetadataSize(std::span(bytes).first(kBinaryHeaderSize));
    REQUIRE(need);
    CHECK(*need < bytes.size());
    auto meta = decodeMapMetadata(std::span(bytes).first(static_cast<usize>(*need)));
    REQUIRE(meta);
    CHECK(meta->fileSize == bytes.size());
    CHECK(meta->map.layers().size() == m.layers().size());
    CHECK(meta->map.statistics().chunks.chunkCount == 0);
    for (const ChunkRecord& k : meta->chunks) {
        REQUIRE(decodeMapChunk(k, std::span(bytes).subspan(static_cast<usize>(k.offset), k.storedSize), meta->map));
    }
    checkSame(m, meta->map);
}
TEST_CASE("binary: 종류 · 버전 · 엔디언") {
    const auto bytes = *encodeMap(makeMap(8, 8));
    CHECK(*peekFileKind(bytes) == FileKind::Map);
    CHECK(decodeTileset(bytes).error().code == ErrorCode::ValidationFailed);
    auto b = bytes;
    put(b, 4, 2, 2);
    CHECK(decodeMap(b).error().code == ErrorCode::VersionMismatch);
    b = bytes;
    b[7] = 2;
    CHECK(decodeMap(b).error().code == ErrorCode::Unsupported);
    CHECK(decodeMap(std::vector<u8>{'P', 'N', 'G', 0}).error().code == ErrorCode::ParseError);
    CHECK_FALSE(decodeMap({}));
}
TEST_CASE("binary: 잘린 파일과 한 바이트가 바뀐 파일") {
    TilemapBuilder tb("small");
    auto m = tb.size(20, 20).chunkSize(8).layer("a").build();
    REQUIRE(m->fillRegion(m->layers()[0].id(), {3, 3, 6, 6}, {World::id(3), {2}, {}, 1}));
    REQUIRE(m->properties().set("k", "v"));
    const auto bytes = *encodeMap(*m);
    for (usize n = 0; n < bytes.size(); ++n) {
        CHECK_FALSE(decodeMap(std::span(bytes).first(n)));
    }
    auto longer = bytes;
    longer.push_back(0);
    CHECK_FALSE(decodeMap(longer));
    usize accepted = 0;
    for (usize i = 0; i < bytes.size(); ++i) {
        auto b = bytes;
        b[i] ^= 0x41;
        if (const auto r = decodeMap(b)) {
            ++accepted; // 구역 사이를 채운 0 만 확인하지 않는다
            CHECK(r->sameContent(*m));
            CHECK(bytes[i] == 0);
        }
    }
    CHECK(accepted < 8 * 7);
}
TEST_CASE("binary: 체크섬까지 맞춘 조작 파일도 안전하다") {
    const auto map = *encodeMap(richMap(3, true));
    const auto set = *encodeTileset(*atlasTileset());
    const auto rules = *encodeRules(someRules());
    World w;
    const auto terrain = *encodeTerrain(w.terrains);
    REQUIRE([&] { auto b = map; reseal(b); return b; }() == map); // 시험의 체크섬이 구현과 같다
    Rng rng(77);
    usize loaded = 0;
    const auto run = [&](const std::vector<u8>& good, int count, auto&& decode) {
        for (int i = 0; i < count; ++i) {
            auto b = good;
            for (int k = rng.range(1, 3); k > 0; --k) {
                const usize at = static_cast<usize>(rng.range(8, static_cast<i32>(std::min<usize>(b.size(), 6000)) - 1));
                b[at] = rng.chance(50) ? static_cast<u8>(rng.range(0, 255)) : (rng.chance(50) ? u8{0xFF} : u8{0});
            }
            reseal(b);
            loaded += decode(b) ? 1u : 0u;
        }
    };
    DecodeOptions o;
    o.limits.maxCellBytes = 64u << 20;
    run(map, 3000, [&](const auto& b) {
        const auto r = decodeMap(b, o);
        return r && encodeMap(*r); // 받아들인 맵은 다시 쓸 수 있다
    });
    run(set, 2000, [&](const auto& b) { const auto r = decodeTileset(b, o); return r && encodeTileset(**r); });
    run(rules, 2000, [&](const auto& b) { return static_cast<bool>(decodeRules(b, o)); });
    run(terrain, 2000, [&](const auto& b) { return static_cast<bool>(decodeTerrain(b, o)); });
    CHECK(loaded > 0);
    CHECK(loaded < 9000);
}
TEST_CASE("binary: 잘못된 Offset 과 과도한 크기") {
    const Tilemap m = richMap();
    const auto good = *encodeMap(m);
    usize index = 0;
    for (usize i = 0; i < 7; ++i) {
        if (get(good, 64 + i * 32, 4) == 6) {
            index = static_cast<usize>(get(good, 64 + i * 32 + 8, 8)) + 8;
        }
    }
    REQUIRE(index != 0);
    const auto tamper = [&](usize at, u64 v, usize n) {
        auto b = good;
        put(b, at, v, n);
        reseal(b);
        return decodeMap(b);
    };
    CHECK_FALSE(tamper(index + 16, 1u << 30, 8));       // 파일 밖
    CHECK_FALSE(tamper(index + 40 + 16, 0, 8));         // 첫 청크와 겹친다
    CHECK_FALSE(tamper(index + 24, 0xFFFF'FFFF, 4));    // 저장된 크기
    CHECK_FALSE(tamper(index + 28, 0xFFFF'FFFF, 4));    // 원본 크기
    CHECK_FALSE(tamper(index - 4, 0xFFFF'FFFF, 4));     // 청크 수
    CHECK_FALSE(tamper(index + 4, 0x7FFF'FFFF, 4));     // 청크 좌표
    CHECK_FALSE(tamper(64 + 8, u64{1} << 60, 8));       // 구역 위치
    DecodeOptions o;
    o.limits.maxCellBytes = 1000;
    CHECK(decodeMap(good, o).error().code == ErrorCode::OutOfRange);
    o = {};
    o.limits.maxLayers = 2;
    CHECK_FALSE(decodeMap(good, o));
    o = {};
    o.limits.maxChunks = 1;
    CHECK_FALSE(decodeMap(good, o));
    // 실패한 청크 읽기는 저장소를 바꾸지 않는다
    const TileChunk& k = *m.layers()[1].tiles()->storage().find(ChunkCoord{0, 0});
    auto chunk = *encodeChunk(k);
    chunk[chunk.size() - 1] ^= 1;
    ChunkStorage into(16, std::nullopt);
    into.set({1, 1}, {World::id(1), {}, {}, 0});
    const ChunkStorage before = into;
    CHECK_FALSE(decodeChunk(chunk, into));
    CHECK(into.sameContent(before));
}
