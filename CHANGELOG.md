# 변경 기록

버전은 [유의적 버전](https://semver.org) 을 따른다. 0.x 에서는 MINOR 가 바뀌면 API · ABI 가 바뀔 수 있다.

## 0.1.0

첫 버전.

- 타일 · 타일셋 (Grid · Images · Atlas) · 레지스트리 · 팔레트 · 애니메이션
- 직교 · 등각 · 육각 좌표, 유한 · 무한 맵, 8 ~ 128 청크, Dirty 영역과 버전, 동기식 `ChunkManager` · `ChunkSource`
- 타일 · 객체 · 이미지 · 묶음 · 속성 레이어, 합치기 정책
- 지형 · 이동 유형, `SubGrid` (이동 · 건설 · 점유 · 높이 · 여유 공간), 겹치는 동적 장애물
- 조회, 자동 타일 (16 · 47 · 사용자 규칙 · 지형 경계 · 변형), 편집 트랜잭션과 되돌리기
- 렌더링 데이터와 청크 캐시, 충돌 모양 병합, 이동 격자와 이어진 영역
- 바이너리 (형식 버전 1) · JSON (버전 1), zstd 압축, 부분 읽기
- Tiled JSON · CSV, 맵 검사, `tiloryta` 명령줄 도구
- Axiontela · Navoryta · Dynamoryta · Spriteryta 어댑터 헤더
