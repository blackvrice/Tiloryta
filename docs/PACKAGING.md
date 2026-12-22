# 패키징

```powershell
.\build.cmd --build --preset windows-msvc-debug
.\build.cmd --build --preset windows-msvc-release
.\build.cmd -DPRESET=windows-msvc -P tools/package.cmake
.\build.cmd -DPACKAGE_DIR=out/packages/Tiloryta-0.1.0-windows-x64-msvc -P tools/test_consumer.cmake
```

공유 라이브러리는 `windows-msvc-shared` 로 같은 순서다. 결과는 `out/packages/`: 폴더, `.zip`, `-symbols.zip` (PDB), 각각의 `.sha256`.

```
Tiloryta-0.1.0-windows-x64-msvc/
  include/tiloryta/        공개 헤더
  lib/                     Debug (접미사 d) · Release 라이브러리
  lib/cmake/Tiloryta/      find_package 설정, sdks.lock.json
  bin/                     tiloryta 도구 (공유 패키지는 DLL 도)
  docs/  licenses/  share/tiloryta/samples/
  LICENSE  README.md  CHANGELOG.md  ROADMAP.md  VERSION
  manifest.json  checksums.sha256
```

`cmake/` · `tools/` · `samples/` 폴더를 따로 두지 않고 `lib/cmake` · `bin` · `share/tiloryta/samples` 에 넣는 것은 다른 SDK 의 패키지와 같은 배치다.

`package.cmake` 는 개발 환경의 절대 경로가 텍스트 파일에 남으면 실패한다. `test_consumer.cmake` 는 압축 파일을 저장소 밖에 풀고
체크섬 · 내부 파일 유출을 확인한 뒤, 코어 소비자 (다른 SDK 없이) · IO 소비자를 Debug · Release 로, 패키지의 샘플을 Release 로 빌드해 돌리고 도구를 실행한다.

버전 규칙: 0.x 에서는 MINOR 가 같아야 `find_package` 가 받아들인다. 인라인 네임스페이스 `abi_v0_1` 이 다른 버전의 기호와 섞이는 것을 막는다.
MSVC 는 동적 런타임 (/MD · /MDd) 이고 RelWithDebInfo 소비자는 Release 라이브러리를 쓴다.
