# API

이름공간은 `tiloryta`. `#include <tiloryta/Tiloryta.hpp>` 가 코어 전부를 넣는다. 함수마다의 약속은 헤더의 주석에 있고 여기는 지도다.

## core

| | |
|---|---|
| `Result<T>`, `Error{code, message, context}`, `makeError` | 실패할 수 있는 모든 함수. `describe()` 가 사람이 읽는 문장 |
| `Properties` | 정렬된 키 → `bool` · `i64` · `f64` · 문자열. `set`, `get<T>`, `erase` |
| `libraryVersion()`, `TILORYTA_VERSION_STRING` | 링크된 버전 · 헤더의 버전 |

## coordinate — [COORDINATES](COORDINATES.md)

`TileCoord` · `ChunkCoord` · `LocalCoord` · `GridCoord` · `WorldCoord` · `AxialCoord` · `CubeCoord`, `TileRegion` (`intersected` · `united` · `expanded`),
`GridLayout`, `CoordinateConverter` (`worldToTile` · `tileToWorld` · `tileCenter` · `tileCorners` · `neighbors` · `gridDistance` · `tilesInWorldRect` · `toAxial`), `BitGrid`

## tile · tileset

| | |
|---|---|
| `TileId::make(타일셋, 번호)` | `isEmpty()` 는 빈 칸, `isValid()` 는 해석할 수 있는 값. `invalid()` 와 `empty()` 는 다르다 |
| `TileInstance` | 셀 하나 (8바이트): id · `TileTransform` · `TileFlags` · 높이 |
| `TileOverride` | 셀 하나만의 지형 · 비용 · 건설 · 막힘 · 속성 |
| `TileDescriptor` → `TileDefinition` | 이름 · 분류 · 그림 · 지형 · `TileCollision` · `TileAnimation` · 속성 |
| `TilesetBuilder` | `setGridTexture`, `addImageTile`, `addTexture` + `addAtlasTile`, `describeTile`, `build` |
| `TilesetRegistry` | `add`, `replace`, `remove`, `find`, `handle` · `resolve` |
| `TilePalette` | 가중치가 있는 타일 묶음 (붓에서 쓴다) |

## map · layer · chunk — [CHUNK_SYSTEM](CHUNK_SYSTEM.md)

| | |
|---|---|
| `TilemapBuilder`, `Tilemap::create` | 격자 · 크기 · 청크 크기 · 레이어 |
| 레이어 | `addTileLayer` · `addObjectLayer` · `addPropertyLayer` · `addGroupLayer` · `addImageLayer`, `removeLayer`, `duplicateLayer`, `moveLayer`, `setLayerParent`, `setLayerVisible` · `Locked` · `Opacity`, `updateLayer`, `filterLayers` |
| 합치기 | `mergeLayers`, `merge` — `MergePolicy::Fail` (기본: 부딪히면 그대로 두고 오류) · `KeepExisting` · `Overwrite`, 결과는 `MergeReport` |
| 셀 | `getTile`, `lookupTile`, `setTile`, `setTiles`, `eraseTile`, `fillRegion`, `readRegion`, `writeRegion`, `setOverride`, `getValue`, `setValue`, `fillValues` |
| 객체 | `addObject`, `updateObject`, `removeObject`. `MapObjectShape`: Point · Rectangle · Ellipse · Polygon · Polyline · Tile |
| 맵 전체 | `resize`, `setOrigin`, `translate`, `extract`, `clear`, `statistics`, `trimEmptyChunks`, `clearDirty`, `sameContent` |
| `ChunkStorage` · `TileChunk` | 청크를 직접 읽는다: `cells()`, `version()`, `dirtyRegion()` |
| `ChunkManager` · `ChunkSource` | 불러오기 · 내보내기 |

잠긴 레이어에 쓰면 `PermissionDenied`, 맵 밖이면 `OutOfRange` 다.

## terrain — [TERRAIN_SYSTEM](TERRAIN_SYSTEM.md)

`TerrainRegistry`, `TerrainMask`, `TerrainCost`, `SubGrid` (`movementCost` · `canFit` · `canPlace` · `addBlocker` · `removeBlocker` · `moveBlocker` · `refresh` ·
`walkability` · `buildability` · `occupancyMask` · `movementCosts` · `heights` · `clearance`)

## query

`MapQuery(map, tilesets, terrains, options)`

| | |
|---|---|
| 콜백 | `forEachTileInRect`, `forEachTileInCircle`, `forEachTileAlongLine`, `forEachVisibleTile` |
| 버퍼 | `getTilesInRect`, `getTilesInCircle`, `getTilesAlongLine`, `findTilesById`, `findTilesByProperty`, `getVisibleTiles`, `getVisibleChunks` |
| 칸 하나 | `getTile`, `tryGetTile`, `getNeighbors`, `getTerrain`, `getMovementCost`, `isWalkable`, `isBuildable`, `blocksVision`, `blocksProjectiles`, `getCell`, `getCollision` |

버퍼 함수는 `QueryCount{written, total}` 을 돌려준다. `total` 이 더 크면 버퍼가 모자란 것이다. 점유 (`isOccupied`) 는 동적 정보라서 `SubGrid` 에 있다.

## autotile — [AUTO_TILING](AUTO_TILING.md) · editing — [MAP_EDITING](MAP_EDITING.md)

`AutoTileRuleSet` (`edge16` · `blob47`), `AutoTileRule`, `TerrainTransition`, `AutoTileResolver`, `neighbor::reduceCorners`, `blobIndex` · `blobMask`

`MapEditTransaction`, `MapEditCommand`, `MapEditHistory`, `TileSelection`, `TileStamp`, `TileBrush`

## rendering — [RENDERING](RENDERING.md)

`buildRenderData` → `TileRenderData`, `TileRenderCache`, `TileInstanceData`, `TileRenderBatch`, `writeVertices` · `writeIndices`, `makeTileDrawData`,
`collectVisibleChunks`, `layerRenderRegion`

## navigation

| | |
|---|---|
| `CollisionGrid` | 막힌 타일. `update` 가 바뀐 영역을 돌려준다. `shapes` 는 합친 사각형과 다각형 |
| `NavigationGrid` | 이동 유형 · 유닛 크기마다의 비용 배열. `view()` 는 읽기 전용 `NavigationGridView` |
| `findNavigationRegions` | 이어진 영역. `connected(a, b)` |
| `collectObstacles` | 장애물의 네 꼭짓점과 막는 유형 |

## validation · serialization · io · interop — [TILEMAP_FORMAT](TILEMAP_FORMAT.md)

| | |
|---|---|
| `validateMap` | 없는 타일 · 지형, 이름이 겹친 레이어, 맵 밖 객체 등 |
| `encodeMap` · `decodeMap` (`Tileset` · `Terrain` · `Rules` · `Chunk`) | 바이트. 코어에 있다 |
| `loadMap` · `saveMap` (…), `MapFile`, `DirectoryChunkSource` | 파일 (`Tiloryta::IO`) |
| `mapToJson` 등 `io/Json.hpp` | JSON 문자열 |
| `importTiledMapFile` · `importTiledMap` · `importTiledTileset`, `exportLayerCsv` · `parseCsv` · `importLayerCsv` | 외부 포맷. 경고는 `ImportReport` |

## 명령줄 도구

`tiloryta create · inspect · stats · validate · convert · export · benchmark · version · help`. 모두 `--json` 을 받는다.
종료 코드: 0 성공, 1 처리 실패, 2 사용법 오류, 3 검증에서 문제 발견.
