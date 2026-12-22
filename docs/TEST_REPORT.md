# 시험 결과 (0.1.0)

2026-12-22, Windows 11, i7-14700K. Linux 는 같은 컴퓨터의 Docker (Ubuntu 24.04) 다.

## 실행한 것

ctest 항목 13개 = 단위 (91 사례, 검사 약 33.8만), 통합 · 회귀 (5 사례, 8.7만), IO (9 사례, 1.3만), 명령줄 도구, 샘플 9개. 코어만이면 11개.

| 구성 | 컴파일러 | 결과 |
|---|---|---|
| `windows-msvc` Debug · Release | MSVC 19.44.35228 | 13 / 13 |
| `windows-msvc-shared` Debug · Release | 〃 | 13 / 13 |
| `windows-msvc-asan` Debug | 〃, ASan | 13 / 13 |
| `windows-msvc-core` Debug (다른 SDK 없음) | 〃 | 11 / 11 |
| Linux 코어, ASan + UBSan | GCC 14 | 11 / 11 |
| Linux 코어, ASan + UBSan | Clang 19 | 11 / 11 |
| Linux 전체 Release | GCC 14 | 13 / 13 |
| Linux 전체 Release, 공유 라이브러리 | GCC 14 | 13 / 13 (아래 참고) |
| Linux 전체, ASan + UBSan | Clang 19 | 13 / 13 |

- 모든 구성에서 컴파일러 경고 0. MSVC 는 `/W4 /WX`.
- clang-tidy (`clang-analyzer` · `bugprone` · `performance`): src · tools 에서 지적 0.
- 어댑터: Navoryta 0.1.0 · Dynamoryta 0.3.0 · Spriteryta 0.1.0 의 실제 Windows 패키지와 링크해 통과. 다리를 놓고 부수면 Navoryta 의 경로가 생기고
  사라지는 것, 벽이 Dynamoryta 의 떨어지는 물체를 막는 것까지 본다.
- 패키지: 정적 · 공유 모두 저장소 밖에 풀어 코어 소비자 · IO 소비자 (Debug · Release), 패키지의 샘플, 도구를 실행했다.
- Linux 의 IO 시험은 나란히 놓인 Axiontela · Serivexa · Compressoryta 소스를 컨테이너 안에서 빌드해 연결했다.

Linux 공유 라이브러리 구성을 다시 돌릴 때 GCC 14 가 **Compressoryta 의** `Stream.cpp` 를 컴파일하다 내부 오류 (ICE) 로 한 번 죽었다. 같은 순간 다른
컨테이너에서는 같은 파일이 컴파일되었고, 혼자 다시 돌리면 통과했다. 원인은 밝히지 못했다.

## 무엇을 보는가

- **전수 비교**: 무작위 맵의 조회 · 보이는 타일 · 렌더 순서 · 이동 비용 · 큰 유닛 · 충돌 사각형 병합을 단순하게 모두 훑은 결과와 견준다
- **부분 갱신 = 전체 재계산**: 편집 · 되돌리기 · 건물을 섞어 가며 매 단계에서 이동 격자 · 충돌 · 렌더 캐시를 새로 만든 것과 견준다
- **손상된 파일**: 모든 길이에서 자르기, 모든 바이트 바꾸기, 체크섬까지 맞춘 조작 9000개, 잘못된 위치 · 과도한 크기. JSON · Tiled 도 무작위로 망가뜨린다
- **결정론**: 골든 해시 셋 (파일 바이트, 자동 타일, 좌표 · 병합) 이 MSVC · GCC · Clang 에서 같다
- **할당**: 준비가 끝난 뒤의 조회 · 쓰기 · 장애물 · 이동 격자 갱신 · 렌더 데이터는 힙을 할당하지 않는다

## 검증하지 못한 것

- **macOS**: 빌드하지 않았다. 프리셋과 CI 정의만 있다.
- **clang-cl**: 이 컴퓨터에 없어 돌리지 않았다.
- **ARM64**: 돌리지 않았다.
- **GitHub Actions**: 워크플로를 적었지만 실행한 적이 없다. 다른 SDK 의 릴리스가 먼저 있어야 한다.
- **Linux 바이너리 패키지**: 만들지 않았다. Linux 에서 설치된 패키지로 소비자를 빌드해 보지 않았다.
- **어댑터** 는 Windows · MSVC 에서만 시험했다.
- 저장이 중간에 끊겼을 때의 안전은 쓰기 실패로 확인했고, 실제 전원 차단은 시험하지 않았다.
