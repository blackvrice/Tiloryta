# 의존

## 링크하는 것

| SDK | 버전 | 쓰는 곳 | 하는 일 |
|---|---|---|---|
| (없음) | | `Tiloryta::Tiloryta` | |
| Axiontela | 0.3.0 | `Tiloryta::IO` | 파일 읽기 · 원자적 저장 |
| Serivexa | 0.2.0 | `Tiloryta::IO`, 도구 | JSON |
| Compressoryta | 0.1.0 | `Tiloryta::IO` | zstd, Tiled 의 gzip · zlib |

공개 헤더에는 나오지 않는다. 정적 `Tiloryta::IO` 는 링크할 때 이 패키지들이 필요하고, 공유 라이브러리는 안에 담고 있다.

`sdks.lock.json` 이 버전과 SHA-256 을 고정한다. 찾는 순서: `CMAKE_PREFIX_PATH` → `TILORYTA_SDK_ARCHIVE_DIRS` 의 압축 파일 (개발 환경은 나란히 놓인
`<이름>/out/packages`) → 잠금 파일의 URL.

> **잠금 파일의 URL 은 아직 열리지 않는다.** 작성 시점에 GitHub 릴리스에는 Axiontela · Serivexa 0.1.0 만 있고 Compressoryta 저장소는 공개되어 있지 않다.
> 그때까지 정적 IO 를 쓰려면 위 버전의 패키지를 직접 준비해 `CMAKE_PREFIX_PATH` 나 `TILORYTA_SDK_ARCHIVE_DIRS` 로 알려 준다. 코어와 공유 패키지는 상관없다.

## 어댑터 (헤더만, 쓰는 사람이 링크한다)

| 헤더 | 확인한 버전 | 하는 일 |
|---|---|---|
| `AxiontelaAdapter.hpp` | 0.3.0 | `Result` · `Error` 변환 |
| `NavorytaAdapter.hpp` | 0.1.0 | 이동 격자 → `GridMap` · `NavWorld` 레이어, 부분 갱신 |
| `DynamorytaAdapter.hpp` | 0.3.0 | 충돌 모양 → 2D 정적 강체 |
| `SpriterytaAdapter.hpp` | 0.1.0 | `TextureAtlas` → Atlas 타일셋 |

`tools/test_adapters.cmake` 가 실제 패키지와 맞물려 시험한다. Navoryta 0.1.0 은 Axiontela 0.1.0 을, 나머지는 0.3.0 을 쓰므로 한 프로그램에
Navoryta 0.1.0 과 `Tiloryta::IO` (정적) 를 함께 링크하면 버전이 부딪힌다. 공유 라이브러리 패키지를 쓰거나 Navoryta 의 새 버전을 기다린다.

## 어댑터를 만들지 않은 것

- **Graphoryta**: `TileInstanceData` 는 그대로 버퍼에 올릴 수 있는 배열이라 옮길 것이 없다. 셰이더와 파이프라인은 게임이 정한다.
- **Thesoryta**: 바이트를 받아 `decodeMap` 을 부르면 된다.
- **Cytoryta**: 객체를 엔티티로 바꾸는 규칙은 게임마다 다르다.
- **Archivoryta**: 맵 파일은 평범한 파일이다. 그대로 넣고 꺼낸 바이트를 읽는다.
- **Imagoryta**: Tiloryta 는 이미지를 열지 않는다.
