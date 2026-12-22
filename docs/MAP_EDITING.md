# 편집

화면은 없다. 편집기가 부를 명령과 되돌리기만 있다.

사용자의 동작 하나 = `MapEditTransaction` 하나 = 되돌리기 한 번.

```cpp
MapEditTransaction edit(map, "road");
edit.stroke(layer, from, to, brush);
edit.autoTile(layer, resolver);
auto command = edit.commit();
if (command) history.push(std::move(*command));
```

- 쓰는 순간 맵이 바뀐다 (미리 보기). `commit` 하지 않고 없어지면 되돌린다.
- 작업이 하나라도 실패하면 그 트랜잭션은 실패다. `commit` 이 모두 되돌리고 처음 오류를 준다.
- 맵 밖으로 나간 붓 · 원 · 선 · 붙여넣기는 잘리고, `setTile` 하나가 맵 밖이면 오류다.

| 도구 | 함수 |
|---|---|
| 연필 · 붓 | `setTile`, `paint`, `stroke` (`TileBrush`: 모양 · 크기 · 팔레트의 무작위 타일) |
| 지우개 | `erase` (Override 도 지운다) |
| 사각형 · 원 · 선 | `fillRect`, `fillCircle`, `drawLine`, `fillSelection` |
| 채우기 · 바꾸기 | `floodFill`, `replaceTile` |
| 복사 · 잘라내기 · 붙이기 | `TileStamp::copy`, `cut`, `paste` |
| 회전 · 뒤집기 | `TileStamp::rotated`, `flippedX`, `flippedY` — 자리와 그림이 함께 돈다 |
| 값 · 칸 속성 | `setValue`, `fillValues`, `setOverride` |

**Flood Fill** 은 변으로 이어진 같은 타일을 채운다. 무한 맵에서는 `region` 이나 `maxCells` 가 있어야 하고, `maxCells` 를 넘으면 아무것도 바꾸지 않는다.

**되돌리기** 는 바뀐 칸의 앞 · 뒤 값만 가진다 (칸마다 18바이트). `MapEditHistory` 는 64 MB · 1000개가 기본 한도이고 넘으면 오래된 것부터 버린다.
명령 하나가 한도보다 크면 `push` 가 거짓을 돌려주고 기록을 모두 비운다 (앞의 기록이 맵과 맞지 않게 되므로). 기록 밖에서 바뀐 칸이 있으면 되돌리기를 거절한다 — 다른 변경을 덮어쓰지 않는다.

객체 · 레이어 구조 · 맵 크기의 변경은 기록하지 않는다 ([LIMITATIONS](LIMITATIONS.md)).
