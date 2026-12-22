# 성능

모두 `tiloryta_bench` 로 직접 잰 값이다. 되풀이한 것 가운데 가장 빠른 값이고, 다른 컴퓨터에서는 다르게 나온다.

- 2026-12-22, Windows 11, Intel Core i7-14700K, 메모리 64 GB (잴 때 41 GB 비어 있음)
- MSVC 19.44.35228, Release x64, 정적 라이브러리, 한 스레드

```powershell
build\windows-msvc\benchmarks\Release\tiloryta_bench.exe --suite map --max-size 4096
```

`--max-size` 의 기본은 1024 다. 4096 은 따로 켜고, 필요한 메모리가 남은 메모리의 절반을 넘으면 건너뛴다.

## 맵 (타일 레이어 하나, 청크 32 × 32)

호수가 흩어진 땅에 47종 자동 타일을 적용한 맵이다. 파일 크기는 이런 무늬에서의 값이고, 무작위 타일이면 훨씬 덜 줄어든다.

| | 128 x 128 | 256 x 256 | 512 x 512 | 1024 x 1024 | 4096 x 4096 |
|---|--:|--:|--:|--:|--:|
| create and fill one layer | 40.70 us | 156.70 us | 1.38 ms | 6.35 ms | 122.43 ms |
| auto-tile the whole map | 724.80 us | 2.87 ms | 12.83 ms | 55.72 ms | 835.31 ms |
| map memory | 0.13 MB | 0.51 MB | 2.04 MB | 8.14 MB | 130.25 MB |
| read the same tile (per tile) | 11.87 ns | 11.89 ns | 11.87 ns | 12.44 ns | 11.87 ns |
| read random tiles (per tile) | 15.62 ns | 17.51 ns | 20.66 ns | 43.50 ns | 178.43 ns |
| read every tile with getTile (per tile) | 12.01 ns | 12.04 ns | 12.23 ns | 12.55 ns | 13.05 ns |
| visit every tile with forEachTileInRect (per tile) | 0.59 ns | 0.59 ns | 0.59 ns | 0.60 ns | 1.22 ns |
| query a 64 x 64 region into a buffer | 18.90 us | 18.80 us | 18.80 us | 18.80 us | 18.80 us |
| change 100,000 random tiles | 3.45 ms | 4.17 ms | 5.05 ms | 6.84 ms | 20.15 ms |
| the same with undo recorded | 7.07 ms | 9.06 ms | 15.32 ms | 28.89 ms | 170.43 ms |
| auto-tile after one change | 0.80 us | 1.20 us | 1.10 us | 1.30 us | 1.10 us |
| flood fill the whole map | 2.82 ms | 12.46 ms | 49.12 ms | 205.67 ms | 3374.97 ms |
| visible chunks (1920 x 1080) | 0.23 us | 0.23 us | 0.23 us | 0.23 us | 0.15 us |
| render data, 1920 x 1080 | 71.90 us | 71.70 us | 71.80 us | 71.70 us | 71.80 us |
| render cache, nothing changed | 2.00 us | 2.00 us | 2.10 us | 2.00 us | 2.00 us |
| render cache, one tile changed | 38.90 us | 37.90 us | 38.20 us | 37.90 us | 37.90 us |
| encode, not compressed | 103.90 us | 351.90 us | 1.41 ms | 8.34 ms | 142.94 ms |
| decode, not compressed | 108.70 us | 363.90 us | 1.70 ms | 6.77 ms | 135.06 ms |
| size, not compressed | 0.03 MB | 0.11 MB | 0.45 MB | 1.96 MB | 32.27 MB |
| save a file (zstd) | 1.85 ms | 2.35 ms | 4.32 ms | 12.07 ms | 185.77 ms |
| load a file (zstd) | 349.60 us | 702.10 us | 3.06 ms | 8.71 ms | 161.29 ms |
| size, zstd | 0.00 MB | 0.01 MB | 0.03 MB | 0.11 MB | 1.77 MB |
| open and load only the visible chunks | 261.90 us | 288.20 us | 291.70 us | 356.20 us | 1.58 ms |


## 청크

| | 8 x 8 | 16 x 16 | 32 x 32 | 64 x 64 | 128 x 128 |
|---|--:|--:|--:|--:|--:|
| create, write, erase and trim (per chunk) | 0.31 us | 0.37 us | 0.69 us | 17.89 us | 26.21 us |
| trim only (per chunk) | 0.07 us | 0.07 us | 0.11 us | 0.46 us | 1.66 us |
| memory of one chunk | 17192 bytes | 18728 bytes | 24872 bytes | 49448 bytes | 147752 bytes |


"create, write, erase and trim" 은 청크 1000개를 만들고 한 칸을 쓰고 지운 뒤 정리한 시간을 나눈 것이다. 메모리에는 저장소 표의 최소 크기가 들어 있다.

## 이동 격자 (타일 하나 = 4 × 4 셀)

맨 윗줄은 타일 수다. 1024 × 1024 타일은 4096 × 4096 셀이다. "each" 는 한 번 부르는 시간이다.

| | 128 x 128 | 256 x 256 | 512 x 512 | 1024 x 1024 | 2048 x 2048 |
|---|--:|--:|--:|--:|--:|
| build the movement grid | 2.25 ms | 9.47 ms | 38.60 ms | 146.71 ms | 664.46 ms |
| movement grid memory | 3.50 MB | 14.00 MB | 56.00 MB | 224.00 MB | 896.00 MB |
| movementCost, random (each) | 7.88 ns | 13.42 ns | 24.15 ns | 78.27 ns | 51.16 ns |
| canFit 4 x 4, random (each) | 91.66 ns | 162.53 ns | 484.07 ns | 552.44 ns | 603.49 ns |
| canPlace 12 x 12, random (each) | 84.86 ns | 145.13 ns | 508.27 ns | 606.81 ns | 639.35 ns |
| add and remove a 12 x 12 blocker | 724.18 ns | 861.23 ns | 1968.20 ns | 3119.73 ns | 3547.95 ns |
| refresh one changed tile | 0.10 us | 0.10 us | 0.10 us | 0.10 us | 0.20 us |
| navigation grid, unit size 1 | 5.18 ms | 20.85 ms | 85.43 ms | 335.09 ms | 1353.36 ms |
| navigation grid, unit size 4 | 5.59 ms | 22.17 ms | 92.95 ms | 380.38 ms | 1541.90 ms |
| navigation update after a 12 x 12 building | 2.70 us | 2.30 us | 2.50 us | 2.40 us | 2.30 us |
| connected regions | 7.42 ms | 35.26 ms | 151.22 ms | 596.80 ms | 2421.45 ms |
| collision grid and merged rectangles | 1.68 ms | 6.74 ms | 27.76 ms | 108.94 ms | 439.28 ms |

## 읽는 법

- 셀은 8바이트다. 1024 × 1024 레이어 하나가 약 8 MB, 4096 × 4096 이 약 130 MB.
- 많이 읽을 때는 `getTile` 을 되풀이하지 말고 `forEachTileInRect` 를 쓴다 (약 20배 빠르다).
- 화면을 그리는 비용은 맵 크기와 관계없다. 바뀐 것이 없으면 캐시 갱신은 약 2 µs.
- `connected regions` 는 전체를 훑는다. 매 프레임 부르지 말고 건물이 바뀔 때만 부른다.
- 무작위 조회는 맵이 커질수록 캐시에서 벗어나 느려진다.

## 0.1.0 에서 고친 것

큰 유닛의 이동 격자를 셀마다 k × k 를 훑는 방식에서 두 배씩 넓히는 창으로 바꾸었다. RTSMap 샘플 전체 (유닛 크기 16 · 17 포함) 가 4.2초에서 0.58초가 되었다.
결과는 1 ~ 30 크기에서 하나씩 훑은 값과 같은지 시험한다.
