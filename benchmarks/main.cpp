// 성능 측정. Release 로 빌드해 돌린다. 결과는 Markdown 표로 나온다 (docs/PERFORMANCE.md).
//   tiloryta_bench [--max-size 1024] [--suite map|subgrid|all] [--dir <임시 폴더>]
// --max-size 4096 은 큰 맵까지 잰다. 필요한 메모리가 남은 메모리의 절반을 넘으면 건너뛴다.
// 값은 되풀이한 것 가운데 가장 빠른 것 (다른 프로그램의 방해를 줄인다).

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <numeric>
#include <string>
#include <thread>

#include <tiloryta/Tiloryta.hpp>
#if defined(BENCH_HAS_IO)
#include <tiloryta/io/Files.hpp>
#endif
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#elif defined(__APPLE__)
#include <sys/sysctl.h>
#else
#include <unistd.h>
#endif

using namespace tiloryta;

namespace {

u64 availableMemory() {
#if defined(_WIN32)
    MEMORYSTATUSEX s{};
    s.dwLength = sizeof(s);
    return GlobalMemoryStatusEx(&s) != 0 ? s.ullAvailPhys : 0;
#elif defined(__APPLE__)
    u64 total = 0;
    size_t n = sizeof(total);
    return sysctlbyname("hw.memsize", &total, &n, nullptr, 0) == 0 ? total / 2 : 0;
#else
    return static_cast<u64>(sysconf(_SC_AVPHYS_PAGES)) * static_cast<u64>(sysconf(_SC_PAGESIZE));
#endif
}
volatile u64 g_sink = 0;
[[noreturn]] void fail(const char* what) {
    std::fprintf(stderr, "benchmark failed: %s\n", what);
    std::exit(1);
}
#define MUST(expr) ((expr) ? static_cast<void>(0) : fail(#expr))

// 한 번의 시간 (ms). 적어도 3번, 모두 합쳐 80 ms 쯤 될 때까지 (최대 200번)
template <class F>
f64 best(F&& fn) {
    f64 b = 1e300;
    f64 total = 0;
    for (int i = 0; i < 200 && (i < 3 || total < 80); ++i) {
        const auto t0 = std::chrono::steady_clock::now();
        fn();
        const f64 ms = std::chrono::duration<f64, std::milli>(std::chrono::steady_clock::now() - t0).count();
        b = std::min(b, ms);
        total += ms;
    }
    return b;
}
class Rng {
public:
    u32 below(u32 n) {
        m_s ^= m_s << 13;
        m_s ^= m_s >> 7;
        m_s ^= m_s << 17;
        return static_cast<u32>((m_s >> 32) % n);
    }

private:
    u64 m_s = 88172645463325252ull;
};

struct World {
    TerrainRegistry terrains;
    TilesetRegistry tilesets;
    MovementTypeId ground{};
    TerrainId land{}, sea{};
    std::vector<TileInstance> lands;
    World() {
        ground = *terrains.addMovementType("Ground");
        land = *terrains.add({.name = "Land"});
        sea = *terrains.add({.name = "Sea", .properties = {.passable = TerrainMask::none(), .buildable = false}});
        TilesetBuilder b({.id = {1}, .name = "bench", .tileSize = {32, 32}});
        MUST(b.setGridTexture({"bench.png", {512, 512}}));
        for (u32 i = 0; i < 47; ++i) {
            MUST(b.describeTile(i, {.properties = {.terrain = land}}));
            lands.push_back({TileId::make({1}, i), {}, {}, 0});
        }
        MUST(b.describeTile(50, {.properties = {.terrain = sea, .collision = TileCollision::full()}}));
        MUST(tilesets.add(*b.build()));
    }
};

struct Row {
    std::string name;
    std::vector<std::string> cells;
};
std::string format(const char* f, f64 v) {
    char s[64];
    std::snprintf(s, sizeof(s), f, v);
    return s;
}
std::string time(f64 ms) { return ms >= 1 ? format("%.2f ms", ms) : format("%.2f us", ms * 1000); }
std::string megabytes(f64 bytes) { return format("%.2f MB", bytes / 1048576.0); }

class Table {
public:
    void add(const std::string& name, usize column, std::string value) {
        auto it = std::find_if(m_rows.begin(), m_rows.end(), [&](const Row& r) { return r.name == name; });
        if (it == m_rows.end()) {
            m_rows.push_back({name, {}});
            it = m_rows.end() - 1;
        }
        it->cells.resize(column + 1, "-");
        it->cells[column] = std::move(value);
    }
    void print(const std::vector<std::string>& columns) const {
        std::printf("\n| |");
        for (const std::string& c : columns) {
            std::printf(" %s |", c.c_str());
        }
        std::printf("\n|---|");
        for (usize i = 0; i < columns.size(); ++i) {
            std::printf("--:|");
        }
        std::printf("\n");
        for (const Row& r : m_rows) {
            std::printf("| %s |", r.name.c_str());
            for (usize i = 0; i < columns.size(); ++i) {
                std::printf(" %s |", i < r.cells.size() ? r.cells[i].c_str() : "-");
            }
            std::printf("\n");
        }
    }

private:
    std::vector<Row> m_rows;
};

void benchMap(const World& w, u32 size, usize col, Table& t, const std::filesystem::path& dir) {
    const f64 cells = static_cast<f64>(size) * size;
    const auto perTile = [&](f64 ms, f64 n) { return format("%.2f ns", ms * 1e6 / n); };
    const TileRegion all{0, 0, size, size};
    std::optional<Tilemap> made;
    t.add("create and fill one layer", col, time(best([&] {
              made = *TilemapBuilder("bench").size(size, size).tileset(*w.tilesets.find(TilesetId{1})).layer("a").build();
              MUST(made->fillRegion(made->layers()[0].id(), all, w.lands[46]));
          })));
    Tilemap& m = *made;
    const LayerId l = m.layers()[0].id();
    Rng rng;
    // 호수: 원 모양의 물. 지형다운 무늬라야 자동 타일과 압축의 값이 뜻이 있다
    {
        MapEditTransaction e(m);
        for (u32 i = 0; i < size * size / 4096; ++i) {
            MUST(e.fillCircle(l, {static_cast<i32>(rng.below(size)), static_cast<i32>(rng.below(size))}, 3.0 + rng.below(14), {TileId::make({1}, 50), {}, {}, 0}));
        }
        MUST(e.commit());
    }
    const auto resolver = AutoTileResolver::create({*AutoTileRuleSet::blob47("land", w.land, w.lands)}, w.tilesets);
    MUST(resolver);
    const Tilemap raw = m;
    t.add("auto-tile the whole map", col, time(best([&] {
              m = raw;
              MUST(resolver->apply(m, l, all));
          })));
    t.add("map memory", col, megabytes(static_cast<f64>(m.statistics().memoryBytes)));

    constexpr u32 kN = 100'000;
    std::vector<TileCoord> at(kN);
    for (TileCoord& c : at) {
        c = {static_cast<i32>(rng.below(size)), static_cast<i32>(rng.below(size))};
    }
    t.add("read the same tile (per tile)", col, perTile(best([&] {
                                                          u64 s = 0;
                                                          for (u32 i = 0; i < kN; ++i) {
                                                              s += m.getTile(l, at[i & 1]).id.value;
                                                          }
                                                          g_sink = s;
                                                      }), kN));
    t.add("read random tiles (per tile)", col, perTile(best([&] {
                                                         u64 s = 0;
                                                         for (const TileCoord c : at) {
                                                             s += m.getTile(l, c).id.value;
                                                         }
                                                         g_sink = s;
                                                     }), kN));
    t.add("read every tile with getTile (per tile)", col, perTile(best([&] {
                                                                    u64 s = 0;
                                                                    for (i32 y = 0; y < static_cast<i32>(size); ++y) {
                                                                        for (i32 x = 0; x < static_cast<i32>(size); ++x) {
                                                                            s += m.getTile(l, {x, y}).id.value;
                                                                        }
                                                                    }
                                                                    g_sink = s;
                                                                }), cells));
    const MapQuery q(m, w.tilesets, w.terrains);
    t.add("visit every tile with forEachTileInRect (per tile)", col, perTile(best([&] {
                                                                               u64 s = 0;
                                                                               q.forEachTileInRect(l, all, [&](TileCoord, const TileInstance& i) { s += i.id.value; });
                                                                               g_sink = s;
                                                                           }), cells));
    std::vector<TileHit> hits(64 * 64);
    t.add("query a 64 x 64 region into a buffer", col, time(best([&] { g_sink = q.getTilesInRect(l, {static_cast<i32>(size / 2) - 32, 10, 64, 64}, hits).written; })));

    Tilemap edit = m;
    u32 value = 0;
    t.add("change 100,000 random tiles", col, time(best([&] {
              ++value;
              for (const TileCoord c : at) {
                  MUST(edit.setTile(l, c, w.lands[value % 40]));
              }
          })));
    t.add("the same with undo recorded", col, time(best([&] {
              ++value;
              MapEditTransaction e(edit);
              for (const TileCoord c : at) {
                  MUST(e.setTile(l, c, w.lands[value % 40]));
              }
              MUST(e.commit());
          })));
    edit = raw;
    t.add("auto-tile after one change", col, time(best([&] { MUST(resolver->apply(edit, l, AutoTileResolver::affected({at[0].x, at[0].y, 1, 1}))); })));
    edit = *TilemapBuilder("flood").size(size, size).layer("a").build();
    const LayerId f = edit.layers()[0].id();
    MUST(edit.fillRegion(f, all, w.lands[0]));
    t.add("flood fill the whole map", col, time(best([&] {
              ++value;
              MapEditTransaction e(edit);
              MUST(e.floodFill(f, {5, 5}, w.lands[1 + value % 40]));
              MUST(e.commit());
          })));

    const WorldRect camera{size * 8.0, size * 8.0, 1920, 1080};
    std::vector<ChunkCoord> chunks;
    t.add("visible chunks (1920 x 1080)", col, time(best([&] {
              for (int i = 0; i < 1000; ++i) {
                  q.getVisibleChunks(l, camera, chunks);
              }
          }) / 1000));
    TileRenderData render;
    t.add("render data, 1920 x 1080", col, time(best([&] { MUST(buildRenderData(m, w.tilesets, camera, {}, render)); })));
    TileRenderCache cache;
    MUST(cache.update(m, w.tilesets, camera));
    t.add("render cache, nothing changed", col, time(best([&] { MUST(cache.update(m, w.tilesets, camera)); })));
    u32 flip = 0;
    t.add("render cache, one tile changed", col, time(best([&] {
              MUST(m.setTile(l, m.converter().worldToTile({camera.x + 500, camera.y + 500}).value(), w.lands[++flip % 40]));
              MUST(cache.update(m, w.tilesets, camera));
          })));

    std::vector<u8> plain;
    t.add("encode, not compressed", col, time(best([&] { plain = *encodeMap(m); })));
    t.add("decode, not compressed", col, time(best([&] { MUST(decodeMap(plain)); })));
    t.add("size, not compressed", col, megabytes(static_cast<f64>(plain.size())));
#if defined(BENCH_HAS_IO)
    const std::filesystem::path file = dir / "bench.tlmap";
    t.add("save a file (zstd)", col, time(best([&] { MUST(saveMap(file, m)); })));
    t.add("load a file (zstd)", col, time(best([&] { MUST(loadMap(file)); })));
    t.add("size, zstd", col, megabytes(static_cast<f64>(std::filesystem::file_size(file))));
    t.add("open and load only the visible chunks", col, time(best([&] {
              auto open = MapFile::open(file);
              MUST(open);
              Tilemap part = open->metadata().map;
              MUST(open->loadRegion(m.converter().tilesInWorldRect(camera), part));
          })));
    std::error_code ec;
    std::filesystem::remove(file, ec);
#else
    (void)dir;
#endif
}

void benchChunks(Table& t) {
    for (usize i = 0; const u32 size : {8u, 16u, 32u, 64u, 128u}) {
        constexpr u32 kChunks = 1000;
        Tilemap m = *TilemapBuilder("chunks").infinite().chunkSize(size).layer("a").build();
        const LayerId l = m.layers()[0].id();
        f64 remove = 1e300;
        const f64 create = best([&] {
            for (u32 k = 0; k < kChunks; ++k) {
                MUST(m.setTile(l, {static_cast<i32>(k * size), 0}, {TileId::make({1}, 1), {}, {}, 0}));
            }
            for (u32 k = 0; k < kChunks; ++k) {
                MUST(m.eraseTile(l, {static_cast<i32>(k * size), 0}));
            }
            const auto t0 = std::chrono::steady_clock::now();
            MUST(m.trimEmptyChunks() == kChunks);
            remove = std::min(remove, std::chrono::duration<f64, std::milli>(std::chrono::steady_clock::now() - t0).count());
        });
        MUST(m.setTile(l, {0, 0}, {TileId::make({1}, 1), {}, {}, 0}));
        t.add("create, write, erase and trim (per chunk)", i, time(create / kChunks));
        t.add("trim only (per chunk)", i, time(remove / kChunks));
        t.add("memory of one chunk", i, format("%.0f bytes", static_cast<f64>(m.statistics().chunks.memoryBytes)));
        ++i;
    }
}

void benchSubGrid(const World& w, u32 size, usize col, Table& t) {
    Tilemap m = *TilemapBuilder("sub").size(size, size).layer("a").build();
    const LayerId l = m.layers()[0].id();
    MUST(m.fillRegion(l, {0, 0, size, size}, w.lands[0]));
    Rng rng;
    for (u32 i = 0; i < size * size / 5; ++i) {
        MUST(m.setTile(l, {static_cast<i32>(rng.below(size)), static_cast<i32>(rng.below(size))}, {TileId::make({1}, 50), {}, {}, 0}));
    }
    const MapQuery q(m, w.tilesets, w.terrains);
    std::optional<SubGrid> g;
    t.add("build the movement grid", col, time(best([&] { g = std::move(*SubGrid::create(q, {.subdivisions = 4})); })));
    t.add("movement grid memory", col, megabytes(static_cast<f64>(g->memoryBytes())));
    const u32 n = size * 4;
    std::vector<GridCoord> at(100'000);
    for (GridCoord& c : at) {
        c = {static_cast<i32>(rng.below(n - 16)), static_cast<i32>(rng.below(n - 16))};
    }
    const auto each = [&](auto&& fn) {
        return format("%.2f ns", best([&] {
                                     u64 s = 0;
                                     for (const GridCoord c : at) {
                                         s += fn(c);
                                     }
                                     g_sink = s;
                                 }) * 1e6 / static_cast<f64>(at.size()));
    };
    t.add("movementCost, random (each)", col, each([&](GridCoord c) { return u64{g->movementCost(c, w.ground)}; }));
    t.add("canFit 4 x 4, random (each)", col, each([&](GridCoord c) { return u64{g->canFit(c, 4, 4, w.ground)}; }));
    t.add("canPlace 12 x 12, random (each)", col, each([&](GridCoord c) { return u64{static_cast<bool>(g->canPlace({c.x, c.y, 12, 12}))}; }));
    t.add("add and remove a 12 x 12 blocker", col, each([&](GridCoord c) {
              const auto id = g->addBlocker({.region = {c.x, c.y, 12, 12}});
              MUST(id);
              MUST(g->removeBlocker(*id));
              return u64{1};
          }));
    t.add("refresh one changed tile", col, time(best([&] { MUST(g->refresh(q, {5, 5, 1, 1})); })));
    std::optional<NavigationGrid> nav;
    t.add("navigation grid, unit size 1", col, time(best([&] { nav = std::move(*NavigationGrid::build(*g, {w.ground, 1, true})); })));
    t.add("navigation grid, unit size 4", col, time(best([&] { MUST(NavigationGrid::build(*g, {w.ground, 4, true})); })));
    t.add("navigation update after a 12 x 12 building", col, time(best([&] { nav->update(*g, {100, 100, 12, 12}); })));
    t.add("connected regions", col, time(best([&] { g_sink = findNavigationRegions(*nav).regions.size(); })));
    t.add("collision grid and merged rectangles", col, time(best([&] { g_sink = CollisionGrid::build(q)->shapes(q).rects.size(); })));
}

const char* compiler() {
#if defined(_MSC_VER) && !defined(__clang__)
    return "MSVC";
#elif defined(__clang__)
    return "Clang " __clang_version__;
#else
    return "GCC " __VERSION__;
#endif
}

} // namespace

int main(int argc, char** argv) {
    u32 maxSize = 1024;
    std::string suite = "all";
    std::filesystem::path dir = std::filesystem::temp_directory_path();
    for (int i = 1; i + 1 < argc; i += 2) {
        const std::string a = argv[i];
        if (a == "--max-size") {
            maxSize = static_cast<u32>(std::strtoul(argv[i + 1], nullptr, 10));
        } else if (a == "--suite") {
            suite = argv[i + 1];
        } else if (a == "--dir") {
            dir = argv[i + 1];
        } else {
            std::fprintf(stderr, "unknown option %s\n", argv[i]);
            return 2;
        }
    }
    std::printf("Tiloryta %s, %s, %s, %u threads, %.1f GB free memory\n", std::string(libraryVersionString()).c_str(), compiler(), TILORYTA_BENCH_CONFIG,
                std::thread::hardware_concurrency(), static_cast<f64>(availableMemory()) / 1073741824.0);
#if defined(_MSC_VER)
    std::printf("_MSC_FULL_VER %d\n", _MSC_FULL_VER);
#endif
    const World w;
    const auto sizes = [&](std::initializer_list<u32> list, u64 bytesPerTile, auto&& run) {
        Table t;
        std::vector<std::string> columns;
        for (const u32 s : list) {
            if (s > maxSize) {
                continue;
            }
            if (u64{s} * s * bytesPerTile > availableMemory() / 2) {
                std::printf("%u x %u skipped: not enough free memory\n", s, s);
                continue;
            }
            run(s, columns.size(), t);
            columns.push_back(std::to_string(s) + " x " + std::to_string(s));
        }
        t.print(columns);
    };
    if (suite != "subgrid") {
        sizes({128, 256, 512, 1024, 4096}, 100, [&](u32 s, usize c, Table& t) { benchMap(w, s, c, t, dir); });
        Table t;
        benchChunks(t);
        t.print({"8 x 8", "16 x 16", "32 x 32", "64 x 64", "128 x 128"});
    }
    if (suite != "map") { // 타일 하나에 이동 셀 4 x 4. 2048 타일 = 8192 x 8192 셀
        sizes({128, 256, 512, 1024, 2048}, 600, [&](u32 s, usize c, Table& t) { benchSubGrid(w, s, c, t); });
    }
}
