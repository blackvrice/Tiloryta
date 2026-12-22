# Tiloryta

타일맵과 지형 데이터를 다루는 C++20 SDK. 맵 · 레이어 · 청크 · 지형 · 이동 격자 · 자동 타일 · 편집 · 저장을 맡고, 그리기 · 경로 탐색 · 물리는
다른 SDK 나 게임이 맡는다. 엔진 · 그래픽 API · 창이 없어도 돈다 (서버에서도 쓴다).

```cpp
#include <tiloryta/Tiloryta.hpp>
using namespace tiloryta;

TilesetBuilder tiles({.id = {1}, .name = "terrain", .tileSize = {32, 32}});
tiles.setGridTexture({"terrain.png", {256, 256}});
TilesetRegistry tilesets;
tilesets.add(*tiles.build());

auto map = TilemapBuilder("world").size(256, 256).tileSize(32, 32).layer("Ground").build();
if (!map) return fail(map.error().describe());
const LayerId ground = map->findLayer("Ground")->id();
map->fillRegion(ground, {0, 0, 256, 256}, {TileId::make({1}, 0)});
map->setTile(ground, {3, 4}, TileId::make({1}, 7));
```

## 할 수 있는 일

- 직교 · 등각 · 육각 (Pointy/Flat Top) 격자, 음수 좌표, 유한 맵과 청크만큼만 메모리를 쓰는 무한 맵
- 타일 · 객체 · 이미지 · 묶음 · 속성 레이어. 순서 · 묶기 · 숨기기 · 잠그기 · 합치기
- 지형과 이동 유형 (사용자가 정한다), 타일보다 잘게 나눈 이동 · 건설 격자, 겹쳐도 되는 동적 장애물
- 16종 · 47종 자동 타일과 사용자 규칙, 붓 · 채우기 · 복사 · 회전 · 되돌리기
- 렌더링 · 충돌 · 이동 데이터 (연속 메모리, 바뀐 부분만 갱신)
- 바이너리와 JSON 저장, 필요한 청크만 읽기, Tiled JSON · CSV 가져오기, `tiloryta` 명령줄 도구

## 타깃

| 타깃 | 내용 | 필요한 것 |
|---|---|---|
| `Tiloryta::Tiloryta` | 코어 전부 (바이너리 직렬화 포함) | C++20 표준 라이브러리 |
| `Tiloryta::IO` | 파일 · JSON · 압축 · Tiled · CSV | Axiontela · Serivexa · Compressoryta ([DEPENDENCIES](docs/DEPENDENCIES.md)) |

Navoryta · Dynamoryta · Spriteryta 와 잇는 헤더는 `tiloryta/adapters/` 에 있다.

```cmake
find_package(Tiloryta CONFIG REQUIRED)
target_link_libraries(MyGame PRIVATE Tiloryta::Tiloryta)
```

## 빌드

```powershell
.\build.cmd --preset windows-msvc
.\build.cmd --build --preset windows-msvc-debug
.\build.cmd ctest --preset windows-msvc-debug
```

자세한 것은 [BUILD](docs/BUILD.md).

## 문서

[시작하기](docs/GETTING_STARTED.md) · [API](docs/API_REFERENCE.md) · [구조](docs/ARCHITECTURE.md) · [좌표](docs/COORDINATES.md) ·
[청크](docs/CHUNK_SYSTEM.md) · [지형](docs/TERRAIN_SYSTEM.md) · [자동 타일](docs/AUTO_TILING.md) · [편집](docs/MAP_EDITING.md) ·
[렌더 데이터](docs/RENDERING.md) · [RTS 연동](docs/RTS_INTEGRATION.md) · [파일 형식](docs/TILEMAP_FORMAT.md) · [성능](docs/PERFORMANCE.md) ·
[패키징](docs/PACKAGING.md) · [시험 결과](docs/TEST_REPORT.md) · [한계](docs/LIMITATIONS.md) · [로드맵](ROADMAP.md)

MIT 라이선스.
