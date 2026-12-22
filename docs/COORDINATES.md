# 좌표

| 자료형 | 뜻 |
|---|---|
| `TileCoord` | 정수 타일 좌표. 게임 로직의 기준 |
| `ChunkCoord` · `LocalCoord` | 청크와 그 안의 자리 (0 ~ 청크 크기 − 1) |
| `GridCoord` | `SubGrid` 의 셀 = 타일 × subdivisions + 타일 안의 자리 |
| `WorldCoord` | `f64`, +X 오른쪽, +Y 아래. 단위는 게임이 정한다 (보통 픽셀) |
| `AxialCoord` | 육각의 (q, r) |

타일 좌표는 ±2³⁰ 까지 쓸 수 있다. 넘으면 쓰기는 `OutOfRange`, 변환은 `nullopt` 다.

## 음수

청크 = ⌊타일 ÷ 크기⌋ (내림), 자리 = 0 이상의 나머지. 크기 32 에서 타일 −1 은 청크 −1 의 31번째 칸이다.

## 경계

타일은 왼쪽 · 위 경계를 포함하고 오른쪽 · 아래 경계를 포함하지 않는다: 32 픽셀 타일에서 x = 32.0 은 타일 1 이다. 등각도 타일 축을 따라 같다.
육각의 변 위 점은 cube 반올림으로 언제나 한 타일에만 속한다. 모든 격자에서 `worldToTile(tileCenter(c)) == c` 다.

## 격자

타일 크기 (w, h) 는 타일을 둘러싼 사각형이고 `GridLayout::origin` 만큼 옮긴다.

- **Orthogonal**: 타일 (x, y) 의 왼쪽 위 = (x·w, y·h)
- **Isometric**: 타일 (0, 0) 의 위쪽 꼭짓점이 원점. 중심 = ((x − y)·w/2, (x + y + 1)·h/2)
- **Hexagonal**: `TileCoord` 는 오프셋 좌표 (열, 행) 다. Pointy Top 은 행 간격이 h·3/4 이고 홀수 (또는 짝수, `HexOffset`) 행이 w/2 밀린다.
  Flat Top 은 열이 그렇게 밀린다. `toAxial` · `fromAxial` 로 바꾼다.

## 이웃과 거리

`neighbors(c, Neighborhood::Edge)` 는 4방향 (육각 6방향), `EdgeAndCorner` 는 8방향이다. `gridDistance` 는 그 이웃을 건너는 최소 걸음 수다:
맨해튼, 체비쇼프, 육각 거리.
