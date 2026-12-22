// 타이쿤 맵: 도로에 닿은 땅에만 짓고, 건물이 차지한 땅은 철거하면 원래 지형으로 돌아온다.
#include <map>

#include "Sample.hpp"
using namespace sample;

namespace {
class Park {
public:
    Park() {
        m_guest = must(m_terrains.addMovementType("Guest"));
        const TerrainId grass = must(m_terrains.add({.name = "Grass", .properties = {.cost = {.base = 20}}}));
        const TerrainId road = must(m_terrains.add({.name = "Road", .properties = {.cost = {.base = 5}, .buildable = false}}));
        const TerrainId water = must(m_terrains.add({.name = "Water", .properties = {.passable = TerrainMask::none(), .buildable = false}}));
        TilesetBuilder b({.id = {1}, .name = "park", .tileSize = {32, 32}});
        must(b.setGridTexture({"park.png", {576, 32}}));
        std::vector<TileInstance> roads;
        for (u32 i = 0; i < 16; ++i) {
            must(b.describeTile(i, {.properties = {.terrain = road}}));
            roads.push_back({TileId::make({1}, i), {}, {}, 0});
        }
        must(b.describeTile(16, {.properties = {.terrain = grass}}));
        must(b.describeTile(17, {.properties = {.terrain = water}}));
        must(m_tilesets.add(must(b.build())));
        AutoTileRuleSet rules = must(AutoTileRuleSet::edge16("road", road, roads));
        rules.connectsOutside = false;
        m_auto = must(AutoTileResolver::create({rules}, m_tilesets));

        map = must(TilemapBuilder("park").size(32, 14).layer("Ground").layer("Road").layer("Zone", LayerType::Property).build());
        ground = map->layers()[0].id();
        roadLayer = map->layers()[1].id();
        zone = map->layers()[2].id();
        must(map->fillRegion(ground, {0, 0, 32, 14}, {TileId::make({1}, 16), {}, {}, 0}));
        must(map->fillRegion(ground, {24, 0, 4, 14}, {TileId::make({1}, 17), {}, {}, 0}));
        grid = must(SubGrid::create(query(), {.subdivisions = 1}));
    }
    [[nodiscard]] MapQuery query() const { return MapQuery(*map, m_tilesets, m_terrains, {.layers = {ground, roadLayer}}); }

    void buildRoad(TileCoord from, TileCoord to) {
        MapEditTransaction e(*map, "road");
        must(e.drawLine(roadLayer, from, to, {TileId::make({1}, 0), {}, {}, 0}));
        must(e.autoTile(roadLayer, *m_auto));
        const MapEditCommand done = must(e.commit());
        must(grid->refresh(query(), done.changedRegion(roadLayer))); // 바뀐 곳만 다시 읽는다
        history.push(done);
    }
    [[nodiscard]] bool touchesRoad(const TileRegion& r) const {
        bool found = false;
        for (i64 y = r.y - 1; y <= r.bottom(); ++y) {
            for (i64 x = r.x - 1; x <= r.right(); ++x) {
                const bool corner = (x < r.x || x == r.right()) && (y < r.y || y == r.bottom());
                found = found || (!corner && !map->getTile(roadLayer, {static_cast<i32>(x), static_cast<i32>(y)}).isEmpty());
            }
        }
        return found;
    }
    // 지을 수 없으면 이유를 돌려준다
    std::string build(const std::string& name, const TileRegion& r) {
        if (const PlacementResult p = grid->canPlace(grid->tilesToCells(r)); !p) {
            static const char* const kReason[] = {"", "outside the park", "bad ground", "occupied", "not flat"};
            return kReason[static_cast<usize>(p.status)];
        }
        if (!touchesRoad(r)) {
            return "no road";
        }
        buildings[name] = must(grid->addBlocker({.region = grid->tilesToCells(r)}));
        return "";
    }
    void demolish(const std::string& name) {
        must(grid->removeBlocker(buildings.at(name)));
        buildings.erase(name);
    }
    void draw(const char* title) const {
        std::printf("%s\n", title);
        print({0, 0, 32, 14}, [&](TileCoord c) {
            return grid->isTileOccupied(c) ? 'B' : !map->getTile(roadLayer, c).isEmpty() ? '+' : query().isBuildable(c) ? '.' : '~';
        });
    }

    std::optional<Tilemap> map;
    std::optional<SubGrid> grid;
    LayerId ground{}, roadLayer{}, zone{};
    MapEditHistory history;
    std::map<std::string, BlockerId> buildings;
    [[nodiscard]] MovementTypeId guest() const { return m_guest; }

private:
    TerrainRegistry m_terrains;
    TilesetRegistry m_tilesets;
    std::optional<AutoTileResolver> m_auto;
    MovementTypeId m_guest{};
};
} // namespace

int main() {
    Park park;
    park.buildRoad({2, 7}, {22, 7});
    park.buildRoad({10, 2}, {10, 12});
    const MovementCostGrid before = park.grid->movementCosts(park.guest());
    const BuildabilityMask buildable = park.grid->buildability();

    SAMPLE_CHECK(park.build("carousel", {3, 4, 4, 3}).empty());
    SAMPLE_CHECK(park.build("cafe", {11, 8, 2, 2}).empty());
    SAMPLE_CHECK(park.build("shop", {6, 5, 2, 2}) == "occupied");
    SAMPLE_CHECK(park.build("hut", {1, 1, 2, 2}) == "no road");
    SAMPLE_CHECK(park.build("pier", {22, 8, 4, 2}) == "bad ground");
    SAMPLE_CHECK(park.build("tower", {31, 12, 2, 2}) == "outside the park");
    SAMPLE_CHECK(park.build("kiosk", {10, 6, 1, 1}) == "bad ground"); // 도로 위
    park.draw("open for business:");

    // 철거하면 원래 지형이 그대로 돌아온다
    park.demolish("carousel");
    SAMPLE_CHECK(park.grid->isTileOccupied({11, 8}));
    park.demolish("cafe");
    SAMPLE_CHECK(park.grid->movementCosts(park.guest()) == before);
    SAMPLE_CHECK(park.grid->buildability() == buildable);
    park.draw("after demolition:");

    // 도로도 되돌릴 수 있다
    const TileRegion changed = park.history.nextUndo()->changedRegion(park.roadLayer);
    must(park.history.undo(*park.map));
    must(park.grid->refresh(park.query(), changed));
    SAMPLE_CHECK(park.grid->movementCost({10, 3}, park.guest()) == 20);
    SAMPLE_CHECK(park.grid->movementCost({10, 7}, park.guest()) == 5);
}
