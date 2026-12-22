# RTS 연동

실행되는 전체 예제: `samples/RTSMap` (256 × 256 타일, 32 픽셀, 8 픽셀 이동 격자), 철거와 복원은 `samples/TycoonMap`.

## 역할

| 일 | 맡는 곳 |
|---|---|
| 지형 · 절벽 · 건설 가능 여부 · 점유 · 비용 | Tiloryta |
| 경로 탐색, 군집 이동 | Navoryta |
| 충돌 판정 | Dynamoryta |
| 유닛 · 자원 · 생산 | 게임 (Cytoryta 등) |

## 레이어

SDK 에는 정해진 레이어 이름이 없다. 게임이 어느 레이어를 무엇으로 읽을지 `MapQueryOptions` 로 알려 준다.

```cpp
MapQuery query(map, tilesets, terrains, {.layers = {ground, terrain},
                                         .movementBlockLayers = {collision, resource},
                                         .buildingBlockLayers = {resource, buildingPlacement}});
SubGrid grid = *SubGrid::create(query, {.subdivisions = 4});
```

시작 위치는 객체 레이어의 점으로, 자원량 · 지역 번호는 속성 레이어의 정수로 둔다.

## 건물

```cpp
const GridRegion cells = grid.tilesToCells({x, y, 4, 3});
if (const auto can = grid.canPlace(cells, {.maxHeightDifference = 0}); !can) return reason(can.status, can.cell);
building.blocker = *grid.addBlocker({.region = cells, .blocks = TerrainMask::of(ground)});
```

파괴되면 `removeBlocker`. 지형을 따로 저장했다가 되돌릴 필요가 없다.

## Navoryta

```cpp
#include <tiloryta/adapters/NavorytaAdapter.hpp>            // C++23

auto nav   = *NavigationGrid::build(grid, {.type = ground});
navoryta::NavWorld world({.up = navoryta::UpAxis::Z});
auto layer = *addNavorytaLayer(world, nav.view());

// 건물이 생기거나 사라진 뒤, 한 프레임에 한 번
const GridRegion changed = nav.update(grid, grid.dirtyRegion());
grid.clearDirty();
updateNavoryta(world, layer, nav.view(), changed);
```

- 큰 유닛은 `unitSize` 로 따로 만든다. 셀의 값은 "왼쪽 위가 여기인 유닛" 의 비용이다.
- Navoryta 의 비용은 1 ~ 255 다. 더 크면 `costDivisor` 로 나눈다 (올림). 셀은 정사각형이어야 한다.
- 경로를 찾기 전에 `findNavigationRegions(nav).connected(a, b)` 로 갈 수 없는 곳을 걸러 낼 수 있다.

## Dynamoryta

```cpp
#include <tiloryta/adapters/DynamorytaAdapter.hpp>          // C++23, Dynamoryta::Physics

auto collision = *CollisionGrid::build(query);
auto body = createStaticBody(world, collision.shapes(query), {.unitsPerMeter = 32});
```

막힌 타일은 큰 사각형으로 합쳐진다. 오목한 타일 모양은 거절하므로 볼록하게 나눈다.
