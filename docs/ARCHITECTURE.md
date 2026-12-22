# 구조

## 모듈

아래에서 위로만 의존한다 (순환 없음).

```
adapters/*  (헤더 전용, 선택)      tools/cli
        │                              │
        │        Tiloryta::IO ─ io · interop ── Axiontela · Serivexa · Compressoryta
        │              │
Tiloryta::Tiloryta ────┘
  rendering   navigation   editing   validation   serialization
       └────────┬──────────┴──┬─────────┴───────────┘
              query · terrain/SubGrid · autotile
                          │
                         map
                          │
              layer ── chunk ── tileset ── terrain/Terrain
                          │
                 tile · coordinate · core
```

| 모듈 | 하는 일 |
|---|---|
| core | 자료형, `Result` · `Error`, `Properties`, 버전 |
| coordinate | 타일 · 청크 · 월드 좌표, 영역, 격자 변환, 비트 격자 |
| tile, tileset | 셀 데이터 (8바이트), 공유되는 정의, 레지스트리 |
| chunk | 연속 배열 + 희소 Override, Dirty 영역, 불러오기 · 내보내기 |
| layer, map | 레이어 다섯 종류, 맵 |
| terrain | 지형 · 이동 유형, 세부 격자와 장애물 |
| query, autotile, editing | 조회, 자동 타일, 편집 · 되돌리기 |
| rendering, navigation | 렌더러 · 물리 · 경로 탐색이 읽을 데이터 |
| serialization | 바이너리 형식 (메모리 ↔ 바이트) |
| io, interop | 파일 · JSON · 압축, Tiled · CSV |

## 결정과 까닭

- **셀은 8바이트.** 타일 id 4 + 변환 1 + 플래그 1 + 높이 2. 드물게 쓰는 것 (지형 · 비용 · 속성 덮어쓰기) 은 청크의 희소 표에 둔다.
  이름 · 충돌 모양 · 애니메이션은 `Tileset` 이 한 번만 가진다.
- **타일 id = 타일셋 번호 12비트 + 타일 번호 20비트.** 맵이 들고 있는 값이 그대로 저장된다. 타일셋을 등록하는 순서가 바뀌어도 밀리지 않는다.
  타일셋을 바꿀 때 사라지는 타일이 있으면 `replace` 가 기본으로 거절한다. 실행 중에 오래 들고 있을 참조는 `TileHandle` 로 확인한다.
- **`Tileset` 은 불변이고 `shared_ptr<const>` 로 나눠 쓴다.** 여러 맵과 스레드가 함께 읽는다.
- **유한 맵은 청크 표, 무한 맵은 해시.** 어느 쪽도 쓰지 않은 청크의 셀은 할당하지 않는다. 순회 순서는 언제나 (y, x) 다.
- **고정 정보와 점유를 나눈다.** `SubGrid` 는 지형과 장애물 수를 따로 저장하므로 장애물을 지우면 지형이 그대로 드러난다.
- **자동 타일은 지형으로 이웃을 판정한다.** 고른 타일의 지형이 같으므로 결과가 이웃의 판정을 바꾸지 않는다. 한 번에 끝나고 순서와 관계없다.
- **렌더링은 데이터까지.** 좌표는 화면 왼쪽 위를 원점으로 한 `f32` 라서 먼 곳에서도 떨리지 않는다.
- **코어는 의존이 없다.** 압축은 `ChunkCodec`, 청크 저장은 `ChunkSource` 인터페이스로 밖에서 꽂는다.

## 오류 · 수명 · 스레드

- 실패할 수 있는 함수는 `Result<T>` 를 돌려준다. 실패한 연산은 대상을 바꾸지 않는다. 오류 번호는 Axiontela 와 같다.
- `Result` 의 값을 확인하지 않고 꺼내면 (`*`, `->`) 프로그램을 멈춘다. 잘못된 값으로 계속 가지 않는다.
- `MapQuery` · `AutoTileResolver` · `ChunkManager` 는 참조만 가진다. 맵 · 레지스트리가 더 오래 살아야 한다.
- 전역 상태가 없다. 읽기는 여러 스레드에서 해도 되고, 쓰기는 한 객체에 한 스레드만 한다. SDK 는 스레드를 만들지 않는다.

## C ABI 를 위한 준비

공개 자료형 가운데 셀 · 좌표 · 영역 · 렌더 인스턴스는 고정 크기의 단순한 구조체이고, 큰 결과는 호출자의 버퍼나 `span` 으로 준다.
예외가 경계를 넘지 않는다. C 함수 자체는 아직 없다 ([ROADMAP](../ROADMAP.md)).
