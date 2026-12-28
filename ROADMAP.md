# 로드맵

여기에 적힌 것은 **아직 없다**. 구현된 것은 [CHANGELOG](CHANGELOG.md), 지금의 제약은 [LIMITATIONS](docs/LIMITATIONS.md).

## 0.2.0 (권장)

- 비동기 청크 스트리밍: `ChunkSource` 를 작업 스레드에서 부르고 결과만 주 스레드에서 넣는다
- 편집 기록에 객체 · 레이어 구조 · 맵 크기 변경을 넣기
- 렌더 데이터에 타일 객체와 이미지 레이어
- Navoryta 의 큰 격자를 위한 부분 갱신 묶음, 타일 레이어의 압축된 메모리 표현 (한 값뿐인 청크)
- Linux · macOS 바이너리 패키지와 그것을 쓰는 소비자 시험을 CI 에 넣기

## 그다음

- 육각 자동 타일, 육각 타일의 60도 회전
- TMX · TSX · LDtk 가져오기, 외부 포맷 내보내기, 사용자 지정 가져오기 등록
- C ABI (불투명 핸들 + 버퍼 함수) 와 Nova FFI
- 안개 · 시야 데이터, 건설 규칙 확장
- Archivoryta 맵 패키지, Thesoryta 에셋 로더, Cytoryta 객체 생성 어댑터
