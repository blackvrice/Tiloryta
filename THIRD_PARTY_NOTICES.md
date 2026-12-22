# Third-party notices

Tiloryta 자체는 MIT 라이선스다 (LICENSE). 코어 라이브러리에는 서드파티 코드가 없다.

## Tiloryta::IO · 명령줄 도구가 쓰는 것

- Axiontela 0.3.0 · Serivexa 0.2.0 · Compressoryta 0.1.0 (같은 저장소 계열). 정적 패키지에는 들어 있지 않고 링크할 때 필요하다.
  공유 라이브러리와 `tiloryta` 실행 파일에는 정적으로 포함되어 있다.
- 그 가운데 Compressoryta 는 zstd · zlib 등 서드파티 코드를 포함한다. 고지 파일은 패키지의 `licenses/Compressoryta/` 에 있다.

## 시험 전용 (배포물에 포함하지 않음)

- doctest (MIT) — `tests/third_party/doctest/`

샘플과 시험의 데이터는 모두 직접 만들었다. 외부 에셋은 없다. Tiled 는 파일 형식의 이름으로만 언급한다.
