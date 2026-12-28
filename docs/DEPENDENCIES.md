# 의존

## 링크하는 것

| SDK | 버전 | 쓰는 곳 | 하는 일 |
|---|---|---|---|
| (없음) | | `Tiloryta::Tiloryta` | |
| Axiontela | 0.3.1 | `Tiloryta::IO` | 파일 읽기 · 원자적 저장 |
| Serivexa | 0.2.0 | `Tiloryta::IO`, 도구 | JSON |
| Compressoryta | 0.1.0 | `Tiloryta::IO` | zstd, Tiled 의 gzip · zlib |

공개 헤더에는 나오지 않는다. 정적 `Tiloryta::IO` 는 링크할 때 이 패키지들이 필요하고, 공유 라이브러리는 안에 담고 있다.

`sdks.lock.json` 이 버전과 SHA-256 을 고정한다. 찾는 순서: `CMAKE_PREFIX_PATH` → `TILORYTA_SDK_ARCHIVE_DIRS` 의 압축 파일 (개발 환경은 나란히 놓인
`<이름>/out/packages`) → 잠금 파일의 URL.

로컬 압축 파일의 해시가 잠금 파일과 다르면 경고하고 건너뛴다. 이름과 버전이 같아도 직접 다시 만든 패키지는 해시가 다르다.

잠금 파일의 URL 은 GitHub 릴리스를 가리킨다 (2026-12-28 에 모두 열리는 것을 확인했다). Serivexa · Compressoryta 는 Windows 패키지만 적혀 있으므로
Linux · macOS 에서는 소스에서 설치한다 ([BUILD](BUILD.md)).

Tiloryta 를 빌드할 때는 잠금 파일과 버전이 똑같아야 한다. 설치된 정적 패키지를 쓰는 쪽은 `find_package` 가 받아들이는 같은 MINOR 의 버전 (Axiontela 0.3.1 이상 0.3.x) 이면 된다.

## 어댑터 (헤더만, 쓰는 사람이 링크한다)

| 헤더 | 확인한 버전 | 하는 일 |
|---|---|---|
| `AxiontelaAdapter.hpp` | 0.3.1 | `Result` · `Error` 변환 |
| `NavorytaAdapter.hpp` | 0.1.0 | 이동 격자 → `GridMap` · `NavWorld` 레이어, 부분 갱신 |
| `DynamorytaAdapter.hpp` | 0.3.0 | 충돌 모양 → 2D 정적 강체 |
| `SpriterytaAdapter.hpp` | 0.1.0 | `TextureAtlas` → Atlas 타일셋 |

`tools/test_adapters.cmake` 가 실제 패키지와 맞물려 시험한다. Navoryta 0.1.0 은 Axiontela 0.1.0 을, `Tiloryta::IO` 는 0.3.1 을 쓰므로 한 프로그램에
Navoryta 0.1.0 과 `Tiloryta::IO` (정적) 를 함께 링크하면 버전이 부딪힌다. 공유 라이브러리 패키지를 쓰거나 Navoryta 의 새 버전을 기다린다.

## 어댑터를 만들지 않은 것

- **Graphoryta**: `TileInstanceData` 는 그대로 버퍼에 올릴 수 있는 배열이라 옮길 것이 없다. 셰이더와 파이프라인은 게임이 정한다.
- **Thesoryta**: 바이트를 받아 `decodeMap` 을 부르면 된다.
- **Cytoryta**: 객체를 엔티티로 바꾸는 규칙은 게임마다 다르다.
- **Archivoryta**: 맵 파일은 평범한 파일이다. 그대로 넣고 꺼낸 바이트를 읽는다.
- **Imagoryta**: Tiloryta 는 이미지를 열지 않는다.
