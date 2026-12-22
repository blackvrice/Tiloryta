# 지형

`TerrainRegistry` 에 이동 유형 (최대 31) 과 지형을 등록한다. 이름과 개수는 게임이 정한다. SDK 가 아는 지형은 없다.

```cpp
const auto ground = *terrains.addMovementType("Ground");
const auto naval  = *terrains.addMovementType("Naval");
terrains.add({.name = "Water", .properties = {.passable = TerrainMask::of(naval), .cost = {.base = 12}, .buildable = false}});
```

속성: 통과할 수 있는 이동 유형, 기본 비용과 유형별 비용, 건설, 시야 · 투사체 차단, 높이, 사용자 속성.

## 칸의 성질을 정하는 순서

`MapQuery` 가 `MapQueryOptions::layers` (비우면 모든 타일 레이어) 를 위에서부터 본다.

- **지형**: 지형이 있는 타일 가운데 맨 위의 것. 물 위에 다리를 놓으면 다리다. 레이어의 표시 여부는 보지 않는다.
- **비용**: 칸의 Override → 타일의 `movementCost` → 지형의 비용 → 1. 비용 0 은 "통과할 수 없음".
- **막힘**: 어느 레이어든 충돌 모양 · `BlocksMovement` · `solid` 가 있거나 `movementBlockLayers` 의 값이 0 이 아니면 막힌다.
- **건설**: 모든 타일과 지형이 허락하고 `buildingBlockLayers` 가 0 이어야 한다.
- 타일이 하나도 없는 칸은 막히고 지을 수 없다 (`emptyIsWalkable` · `emptyIsBuildable` 로 바꾼다).

## 세부 격자: SubGrid

타일 하나를 n × n 셀로 나눈다 (1 ~ 64). 32 픽셀 타일과 8 픽셀 이동 셀이면 `subdivisions = 4`.

- 만들 때 맵에서 고정 정보를 복사한다. 맵을 고치면 `refresh(query, 바뀐 타일 영역)`.
- 타일의 일부만 막는 충돌 모양은 겹치는 셀만 막는다. `setSolid` · `setTerrain` 등으로 셀을 직접 칠할 수도 있다 (`refresh` 하면 사라진다).
- 셀마다 14바이트다. 256 × 256 타일, n = 4 면 14 MB. `maxCells` 를 넘으면 `OutOfRange`.

## 동적 장애물

```cpp
const auto id = *grid.addBlocker({.region = cells, .blocks = TerrainMask::of(ground)});
grid.removeBlocker(id);   // 원래 지형이 그대로 드러난다
```

고정 정보와 따로, 셀마다 겹친 장애물의 수를 센다. 하나를 지워도 겹친 다른 장애물은 남고 막는 이동 유형도 다시 계산된다. 한 셀에 65535 개까지 겹친다.
핸들에는 세대가 있어 지운 장애물의 핸들은 다시 쓰이지 않는다.

`canFit(셀, 폭, 높이, 유형)` 은 큰 유닛, `canPlace(영역, 규칙)` 은 건물 배치를 확인하고 걸린 까닭과 셀을 알려 준다
(`OutOfBounds` · `NotBuildable` · `Occupied` · `HeightDifference`). `clearance` 는 셀마다 들어갈 수 있는 가장 큰 정사각형이다.
