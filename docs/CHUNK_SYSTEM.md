# 청크

크기는 8 · 16 · 32 · 64 · 128 (기본 32), 맵마다 하나다.

- 비어 있지 않은 값을 처음 쓸 때 만들어진다. 읽기와 빈 값 쓰기는 만들지 않는다.
- 셀은 행 우선 연속 배열, Override 는 셀 번호 순의 작은 표다. 32 × 32 타일 청크는 셀만 8 KB 다.
- 유한 맵은 표에서, 무한 맵은 해시에서 청크를 찾는다. 순회는 언제나 (y, x) 순이다.
- 다 지워진 청크는 `trimEmptyChunks` 를 부를 때 사라진다 (쓰기 도중에 저절로 사라지지 않는다).

| `lookupTile` 의 상태 | 뜻 |
|---|---|
| `Present` | 청크가 있다 (칸은 비어 있을 수 있다) |
| `NotCreated` | 맵 안이지만 아직 청크가 없다 |
| `OutOfBounds` | 유한 맵의 밖 |
| `NoLayer` | 타일 레이어가 아니다 |

## 무엇이 바뀌었나

- `version()` — 바뀔 때마다 커지고 되돌아가지 않는다. 렌더 캐시처럼 여러 소비자가 저마다 비교한다.
- `dirtyRegion()` — 마지막 `clearDirty` 뒤에 바뀐 칸을 감싸는 사각형. 저장처럼 소비자가 하나일 때 쓴다.

같은 값을 다시 쓰는 것은 변경이 아니다.

## 불러오기와 내보내기

`ChunkSource` 를 구현하거나 `DirectoryChunkSource` (청크마다 `.tlchunk` 파일 하나) 를 쓴다.

```cpp
ChunkManager chunks(map.layer(ground)->tiles()->storage(), source);
chunks.requestRegion(around(player, 80));   // 없으면 불러온다
chunks.unloadOutside(around(player, 120));  // 바뀐 것은 저장한 뒤 내린다
chunks.flush();                             // 바뀐 것을 모두 저장한다
```

저장에 실패한 청크는 내리지 않는다. 0.1.0 은 동기식이다: `load` 가 끝날 때까지 기다린다. 큰 맵 파일 하나에서 일부만 읽으려면
`MapFile::open` → `loadRegion`.

통계는 `Tilemap::statistics()` (청크 수, 비어 있지 않은 칸, 메모리), 청크 하나는 `memoryBytes()`.
