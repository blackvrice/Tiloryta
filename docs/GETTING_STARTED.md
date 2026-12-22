# 시작하기

패키지를 풀고 `CMAKE_PREFIX_PATH` 에 넣는다.

```cmake
find_package(Tiloryta 0.1 CONFIG REQUIRED)                 # 코어
target_link_libraries(MyGame PRIVATE Tiloryta::Tiloryta)
# 파일 · JSON · Tiled 까지: find_package(Tiloryta 0.1 CONFIG REQUIRED COMPONENTS IO) 와 Tiloryta::IO
```

아래 코드는 줄이려고 `Result` 확인을 뺐다. 실제로는 `if (!r)` 로 `r.error().describe()` 를 본다.

## 1. 지형과 타일셋

```cpp
TerrainRegistry terrains;
const auto ground = *terrains.addMovementType("Ground");
const auto grass  = *terrains.add({.name = "Grass", .properties = {.cost = {.base = 10}}});
const auto water  = *terrains.add({.name = "Water", .properties = {.passable = TerrainMask::none(), .buildable = false}});

TilesetBuilder b({.id = {1}, .name = "terrain", .tileSize = {32, 32}});
b.setGridTexture({"terrain.png", {256, 256}});           // 이미지는 열지 않는다. 이름과 크기만 쓴다
b.describeTile(0, {.metadata = {"grass"}, .properties = {.terrain = grass}});
b.describeTile(1, {.metadata = {"water"}, .properties = {.terrain = water}});
TilesetRegistry tilesets;
tilesets.add(*b.build());
```

## 2. 맵

```cpp
Tilemap map = *TilemapBuilder("world").size(128, 128).layer("Ground").layer("Decoration").build();
const LayerId layer = map.findLayer("Ground")->id();
map.fillRegion(layer, {0, 0, 128, 128}, {TileId::make({1}, 0)});
map.setTile(layer, {5, 5}, TileId::make({1}, 1));
map.lookupTile(layer, {200, 0}).status;                  // CellStatus::OutOfBounds
```

끝이 없는 맵은 `.infinite()`. 쓴 청크만 메모리를 쓴다.

## 3. 묻기

```cpp
MapQuery query(map, tilesets, terrains);
query.isWalkable({5, 5}, ground);                        // false
query.forEachTileInRect(layer, {0, 0, 10, 10}, [](TileCoord c, const TileInstance& t) { /* … */ });
const auto picked = map.converter().worldToTile(mouse);  // 화면의 점 → 타일
```

## 4. 편집과 되돌리기

```cpp
MapEditHistory history;
MapEditTransaction edit(map, "lake");
edit.fillCircle(layer, {40, 40}, 6, {TileId::make({1}, 1)});
if (auto command = edit.commit()) history.push(std::move(*command));
history.undo(map);
```

## 5. 그리기

```cpp
TileRenderData frame;                                    // 다시 쓰면 할당하지 않는다
buildRenderData(map, tilesets, camera, {.timeMs = now}, frame);
upload(frame.instances());
for (const TileRenderBatch& batch : frame.batches()) draw(batch);
```

## 6. 저장

```cpp
#include <tiloryta/io/Files.hpp>
saveMap("world.tlmap", map);
auto loaded = loadMap("world.tlmap");
```

코어만 쓰면 `encodeMap` · `decodeMap` 으로 바이트를 직접 다룬다. 실행되는 예제 아홉 개가 `samples/` 에 있다.
