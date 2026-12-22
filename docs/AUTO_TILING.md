# 자동 타일

주변의 지형을 보고 그림을 고른다. 규칙 묶음 (`AutoTileRuleSet`) 은 지형마다 하나다.

```cpp
auto rules = *AutoTileRuleSet::blob47("grass", grass, tiles47);
auto resolver = *AutoTileResolver::create({rules}, tilesets, seed);
resolver.apply(map, layer, AutoTileResolver::affected(changed));   // 바뀐 영역과 그 둘레 한 칸
```

편집 트랜잭션에서는 `edit.autoTile(layer, resolver)` 가 그 트랜잭션이 바꾼 곳의 둘레만 다시 계산하고 되돌리기에도 넣는다.

## 이웃 마스크

`N=1 E=2 S=4 W=8 NE=16 SE=32 SW=64 NW=128`. 같은 지형이거나 `connects` 에 적은 지형이면 이어진다.
맵 밖은 `connectsOutside` (기본 참) 를 따른다. 무한 맵의 빈 칸은 이어지지 않는다.

**대각선 규칙**: 대각선은 양옆의 변이 모두 이어져 있을 때만 센다. 북동은 북과 동이 모두 이어져야 한다. 이렇게 줄이면 256가지가 정확히 47가지가 된다.

- `edge16`: 타일 16개, 배열의 자리 = 마스크 0 ~ 15
- `blob47`: 타일 47개, 배열의 자리 = `blobIndex(마스크)` (줄인 마스크를 작은 값부터 센 번호). 거꾸로는 `blobMask(번호)`

## 사용자 규칙

`AutoTileRule` 은 이어져야 하는 이웃 (`required`) 과 끊겨야 하는 이웃 (`forbidden`) 을 정한다. 여럿이 맞으면 우선순위가 큰 것, 같으면 조건이 많은 것,
그다음 먼저 적은 것이다. 맞는 규칙이 없으면 타일을 그대로 둔다.

- **변형**: 규칙에 타일을 여럿 넣고 `weight` 를 준다. seed 와 좌표만으로 고르므로 언제 어떤 순서로 계산해도 같다.
- **지형 경계**: `transitions` 는 특정 지형과 맞닿을 때만 쓰는 규칙이다 (풀 ↔ 물, 풀 ↔ 모래를 다르게).

규칙이 고르는 타일은 모두 그 묶음의 지형이어야 한다 (아니면 `ValidationFailed`). 그래서 결과가 이웃의 판정을 바꾸지 않고, 청크 크기 · 경계 · 순서와
관계없이 같은 그림이 나온다. 칸의 높이와 플래그는 남긴다. 육각 맵은 지원하지 않는다.
