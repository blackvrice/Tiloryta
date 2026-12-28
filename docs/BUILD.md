# 빌드

필요한 것: CMake 3.28, Ninja, C++20 컴파일러. IO 와 도구는 C++23 (`std::expected`): MSVC 19.40+, GCC 14+, Clang 19+, AppleClang 17 (CI 에서 확인한 버전).

## Windows

`build.cmd` 가 Visual Studio 환경을 잡고 cmake 를 부른다.

```powershell
.\build.cmd --preset windows-msvc
.\build.cmd --build --preset windows-msvc-debug
.\build.cmd ctest --preset windows-msvc-debug
```

| 프리셋 | 내용 |
|---|---|
| `windows-msvc` · `-shared` | 정적 · 공유 라이브러리 |
| `windows-msvc-core` | 코어만. 다른 SDK 가 필요 없다 |
| `windows-msvc-asan` | AddressSanitizer. 개발자 환경에서 실행해야 한다 (런타임 DLL) |
| `windows-clang-cl` | clang-cl |
| `linux-gcc` · `-shared` · `-asan`, `linux-clang` · `-asan`, `macos-clang` | 상태는 [TEST_REPORT](TEST_REPORT.md) |

## Linux · macOS

코어만이면 바로 된다.

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DTILORYTA_BUILD_IO=OFF
cmake --build build && ctest --test-dir build
```

IO 까지는 Axiontela 0.3.1 · Serivexa 0.2.0 · Compressoryta 0.1.0 을 소스에서 설치한 뒤 (`-DCMAKE_POSITION_INDEPENDENT_CODE=ON`)
`-DTILORYTA_SDK_MODE=SYSTEM -DCMAKE_PREFIX_PATH=<설치 폴더>` 로 구성한다. `.github/workflows/ci.yml` 에 같은 순서가 있다.
Serivexa 0.2.0 · Compressoryta 0.1.0 의 잠금 파일은 Axiontela 0.3.0 을 찾으므로, CI 처럼 그 버전을 0.3.1 로 바꾸고 빌드해야 한 벌로 맞는다.

## 옵션

| 옵션 | 기본 | |
|---|---|---|
| `TILORYTA_BUILD_SHARED` | OFF | 공유 라이브러리 |
| `TILORYTA_BUILD_IO` | ON | `Tiloryta::IO` |
| `TILORYTA_BUILD_TOOLS` | IO 와 같음 | `tiloryta` 도구 |
| `TILORYTA_BUILD_TESTS` · `_SAMPLES` · `_BENCHMARKS` | 최상위 프로젝트일 때 ON | |
| `TILORYTA_INSTALL` | ON | 설치 규칙 |
| `TILORYTA_ENABLE_SANITIZERS` | OFF | ASan, GCC · Clang 은 UBSan 도 |
| `TILORYTA_WARNINGS_AS_ERRORS` | OFF (프리셋은 ON) | |
| `TILORYTA_SDK_MODE` | PACKAGE | SYSTEM 이면 `find_package` 만 쓴다 |

정적 분석은 `scripts/tidy.sh <빌드 폴더>`, 어댑터 시험은 `cmake -P tools/test_adapters.cmake`.
