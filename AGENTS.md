# AGENTS.md — Tiloryta 개발 가이드

- **언어**: 코어와 모든 공개 헤더는 C++20. IO 구현 · 도구 · Axiontela/Navoryta/Dynamoryta 어댑터만 C++23 (다른 SDK 의 `std::expected` 때문).
- **의존**: 코어는 표준 라이브러리만 쓴다. 다른 저장소의 소스를 복사 · 수정하지 않는다. A*, 물리, GPU, 이미지 디코딩, 압축 알고리즘을 여기에 구현하지 않는다.
- **구현되지 않은 기능을 지원한다고 쓰지 않는다.** 미래 기능은 ROADMAP.md 에만. 성능 수치는 `tiloryta_bench` 실측만.
- **예외를 공개 경계 밖으로 내보내지 않는다.** 실패는 `Result<T>`, 내부 예외는 `detail::guarded`. 실패한 연산은 대상을 바꾸지 않는다.
- **입력을 믿지 않는다.** 크기 · 개수 · 오프셋을 확인한 뒤에만 할당한다. 형식을 바꾸면 `kBinaryFormatVersion` 과 `test_binary.cpp` 의 변조 시험도 고친다.
- **결정론**: 해시맵을 순회하지 않는다, 정렬은 동점까지 정한다. 시험에서도 함수 인자 안에서 난수를 두 번 꺼내지 않는다 (평가 순서가 컴파일러마다 다르다).
  `test_golden.cpp` 의 값이 바뀌면 이유를 CHANGELOG 에 적는다.
- **런타임 조회 · 렌더 갱신은 할당하지 않는다** (`test_allocation.cpp`).
- **부분 갱신은 전체 재계산과 같아야 한다** (`test_world.cpp`).
- 레이어 · 지형 · 이동 유형의 이름을 SDK 안에 박아 넣지 않는다.
- 경고 0 (`/W4 /WX`). 주석 · 문서는 한국어, 식별자와 오류 문구는 영어.

```powershell
.\build.cmd --preset windows-msvc
.\build.cmd --build --preset windows-msvc-debug
.\build.cmd ctest --preset windows-msvc-debug
```

공개 API · 패키징을 바꾸면 정적 · 공유 모두 `tools/package.cmake` → `tools/test_consumer.cmake`. 어댑터를 바꾸면 `tools/test_adapters.cmake`.
경계 검사를 바꾸면 `windows-msvc-asan` 도 돌린다.
