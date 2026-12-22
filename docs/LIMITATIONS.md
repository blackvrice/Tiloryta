# 한계 (0.1.0)

## 기능

- **편집 기록** 은 타일 · Override · 속성 값만 되돌린다. 객체, 레이어 추가 · 삭제 · 순서, 맵 크기의 변경은 기록하지 않는다. 그런 변경 뒤에는 `history.clear()` 를 부르는 것이 안전하다.
- **렌더 데이터** 에는 타일 객체와 이미지 레이어가 없다. 객체는 `makeTileDrawData` 로 하나씩, 이미지는 렌더러가 그린다.
- **육각 맵**: 자동 타일, 이동 격자의 내보내기 (`NavigationGrid`), 1 보다 큰 `subdivisions` 를 지원하지 않는다. 타일을 60도 단위로 돌릴 수 없다. 조회와 `SubGrid` (subdivisions 1) 는 된다.
- **청크 스트리밍** 은 동기식이다. 읽기가 끝날 때까지 부른 스레드가 기다린다.
- 등각 맵의 높이는 그리는 위치만 옮긴다. Picking 은 높이를 보지 않는다.
- Tiled 는 가져오기만, JSON 만. TMX · TSX · LDtk · staggered 는 없다 ([TILEMAP_FORMAT](TILEMAP_FORMAT.md)).
- C ABI 는 없다.

## 크기

- 타일셋 4094개, 타일셋마다 타일 약 104만 개, 이동 유형 31개, 지형 65535개, 타일 좌표 ±2³⁰
- `SubGrid` 는 셀마다 14바이트이고 희소하지 않다. 4096 × 4096 타일을 4 로 나누면 3.5 GB 라서 기본 한도 (`maxCells` 6700만) 에 걸린다. 영역을 나누어 만든다.
- 바이너리를 저장할 때 파일 전체를 메모리에 만든 뒤 쓴다.

## 어댑터

- Navoryta: 직교 · 정사각형 셀만, 비용 255 까지 (`costDivisor` 로 줄인다)
- Dynamoryta: 볼록한 모양만, 부분 갱신 없이 강체를 다시 만든다
- Spriteryta: Trim · 회전한 프레임은 쓸 수 없다
- Navoryta 0.1.0 과 정적 `Tiloryta::IO` 는 Axiontela 버전이 달라 함께 링크할 수 없다 ([DEPENDENCIES](DEPENDENCIES.md))

## 스레드

읽기는 함께 할 수 있지만 쓰는 동안에는 읽어도 안 된다. 잠금은 게임이 한다.
