#include "TestUtil.hpp"
using namespace testutil;

namespace {
TileInstance tile(u32 local, u8 transform = 0) { return {World::id(local), {transform}, {}, 0}; }
} // namespace

TEST_CASE("editing: 무작위 편집을 모두 되돌리고 다시 해도 같다") {
    for (const bool infinite : {false, true}) {
        Tilemap m = infinite ? infiniteMap(16) : makeMap(80, 60, 16);
        const LayerId l = *m.addTileLayer("g");
        const LayerId v = *m.addPropertyLayer("v");
        MapEditHistory history;
        std::vector<Tilemap> states{m};
        Rng rng(infinite ? 2u : 1u);
        const auto coord = [&] { return TileCoord{rng.range(-10, 85), rng.range(-10, 65)}; };
        const auto region = [&] { const TileCoord c = coord(); return TileRegion{c.x, c.y, static_cast<u32>(rng.range(1, 30)), static_cast<u32>(rng.range(1, 30))}; };
        for (int i = 0; i < 120; ++i) {
            MapEditTransaction tx(m, "edit " + std::to_string(i));
            for (int k = rng.range(1, 4); k > 0; --k) {
                const TileInstance t = tile(static_cast<u32>(rng.range(0, 8)), static_cast<u8>(rng.range(0, 7)));
                switch (rng.range(0, 11)) {
                case 0: REQUIRE(tx.fillRect(l, region(), t)); break;
                case 1: REQUIRE(tx.fillCircle(l, coord(), rng.range(0, 90) / 10.0, t)); break;
                case 2: REQUIRE(tx.drawLine(l, coord(), coord(), t)); break;
                case 3: REQUIRE(tx.erase(l, region())); break;
                case 4: {
                    const TileRegion area{0, 0, 80, 60};
                    TileCoord c = coord();
                    c = {std::clamp(c.x, 0, 79), std::clamp(c.y, 0, 59)};
                    REQUIRE(tx.floodFill(l, c, t, {area, 0}));
                    break;
                }
                case 5: REQUIRE(tx.replaceTile(l, World::id(static_cast<u32>(rng.range(0, 8))), t.id)); break;
                case 6: {
                    TileOverride o;
                    o.movementCost = static_cast<u16>(rng.range(0, 5));
                    TileCoord c = coord();
                    c = {std::clamp(c.x, 0, 79), std::clamp(c.y, 0, 59)};
                    REQUIRE(tx.setOverride(l, c, rng.chance(30) ? TileOverride{} : o));
                    break;
                }
                case 7: REQUIRE(tx.fillValues(v, region(), rng.range(-3, 3))); break;
                case 8: REQUIRE(tx.stroke(l, coord(), coord(), TileBrush::single(t, static_cast<u32>(rng.range(1, 5)), BrushShape::Circle))); break;
                case 9: REQUIRE(tx.erase(l, TileSelection(region()))); break;
                default: {
                    const TileCoord at{rng.range(0, 60), rng.range(0, 40)};
                    const auto stamp = rng.chance(50) ? tx.cut(l, TileSelection({at.x, at.y, 9, 7})) : TileStamp::copy(m, l, TileSelection({at.x, at.y, 9, 7}));
                    REQUIRE(stamp);
                    REQUIRE(tx.paste(l, coord(), *stamp->rotated(static_cast<u32>(rng.range(0, 3))), {rng.chance(50)}));
                }
                }
            }
            auto c = tx.commit();
            REQUIRE(c);
            const usize before = history.size();
            CHECK(history.push(std::move(*c)));
            if (history.size() != before) {
                states.push_back(m);
            }
        }
        REQUIRE(states.size() == history.size() + 1);
        for (usize i = states.size() - 1; i-- > 0;) {
            REQUIRE(history.undo(m));
            CHECK(m.sameContent(states[i]));
        }
        CHECK_FALSE(history.undo(m));
        for (usize i = 1; i < states.size(); ++i) {
            REQUIRE(history.redo(m));
            CHECK(m.sameContent(states[i]));
        }
        CHECK_FALSE(history.redo(m));
    }
}
TEST_CASE("editing: 실패한 트랜잭션은 앞의 작업까지 되돌린다") {
    Tilemap m = makeMap(32, 32);
    const LayerId a = *m.addTileLayer("a");
    const LayerId b = *m.addTileLayer("locked");
    TileOverride o;
    o.solid = true;
    REQUIRE(m.setTile(a, {3, 3}, tile(1)));
    REQUIRE(m.setOverride(a, {3, 3}, o));
    REQUIRE(m.setLayerLocked(b, true));
    const Tilemap before = m;
    {
        MapEditTransaction tx(m);
        CHECK(tx.erase(a, TileRegion{0, 0, 32, 32}));
        CHECK(tx.fillRect(a, {10, 10, 5, 5}, tile(2)));
        CHECK(m.getTile(a, {10, 10}).id == World::id(2)); // 바로 보인다
        CHECK(tx.setTile(b, {0, 0}, tile(1)).error().code == ErrorCode::PermissionDenied);
        CHECK_FALSE(tx.setTile(a, {0, 0}, tile(1))); // 실패한 뒤에는 쓰지 않는다
        CHECK(tx.commit().error().code == ErrorCode::PermissionDenied);
    }
    CHECK(m.sameContent(before));
    CHECK(m.statistics().chunks.chunkCount == before.statistics().chunks.chunkCount);
    {
        MapEditTransaction tx(m);
        CHECK(tx.fillRect(a, {0, 0, 32, 32}, tile(2)));
    } // commit 하지 않았다
    CHECK(m.sameContent(before));
    {
        MapEditTransaction tx(m);
        CHECK_FALSE(tx.setTile(a, {32, 0}, tile(1)));
        CHECK_FALSE(tx.commit());
        CHECK(tx.setTile(a, {31, 0}, tile(1))); // 되돌린 뒤 다시 쓸 수 있다
        CHECK(tx.commit());
    }
}
TEST_CASE("editing: Flood Fill 의 범위와 한도") {
    Tilemap m = infiniteMap();
    const LayerId l = *m.addTileLayer("g");
    {
        MapEditTransaction tx(m);
        CHECK(tx.floodFill(l, {0, 0}, tile(1)).error().code == ErrorCode::InvalidArgument);
    }
    {
        MapEditTransaction tx(m);
        CHECK(tx.floodFill(l, {0, 0}, tile(1), {{}, 1000}).error().code == ErrorCode::OutOfRange);
    }
    CHECK(m.statistics().chunks.chunkCount == 0);
    MapEditTransaction tx(m);
    REQUIRE(tx.fillRect(l, {-10, -10, 21, 21}, tile(2)));
    REQUIRE(tx.fillRect(l, {-9, -9, 19, 19}, {}));
    CHECK(*tx.floodFill(l, {0, 0}, tile(1), {{}, 361}) == 361); // 벽 안쪽
    CHECK(*tx.floodFill(l, {-10, -10}, tile(3), {TileRegion{-10, -10, 5, 5}, 0}) == 9);
    CHECK(*tx.floodFill(l, {0, 0}, tile(1), {{}, 361}) == 0); // 같은 타일
    CHECK(tx.commit());
}
TEST_CASE("editing: 조각을 돌리면 자리와 그림이 함께 돈다") {
    const std::vector<TileInstance> v{tile(0), tile(1), tile(2), tile(3), tile(4), tile(5)}; // 3×2
    const auto s = TileStamp::fromTiles({3, 2}, v);
    REQUIRE(s);
    const auto r = s->rotated();
    CHECK(r->size() == SizeU{2, 3});
    CHECK(r->at(1, 0).id == World::id(0)); // 왼쪽 위 → 오른쪽 위
    CHECK(r->at(0, 0).id == World::id(3));
    CHECK(r->at(1, 0).transform.rotation() == 1);
    CHECK(s->flippedX()->at(2, 0).id == World::id(0));
    CHECK(s->flippedX()->at(2, 0).transform.flipX());
    auto four = *s;
    for (int i = 0; i < 4; ++i) {
        four = *four.rotated();
    }
    const auto twice = *s->flippedX()->flippedX();
    const auto half = *s->flippedX()->flippedY();
    for (u32 y = 0; y < 2; ++y) {
        for (u32 x = 0; x < 3; ++x) {
            CHECK(four.at(x, y) == s->at(x, y));
            CHECK(twice.at(x, y) == s->at(x, y));
            CHECK(half.at(x, y) == s->rotated(2)->at(x, y));
        }
    }
    const auto iso = TileStamp::fromTiles({3, 2}, v, GridType::Isometric);
    CHECK(iso->rotated()->at(1, 0).transform.identity());
    CHECK_FALSE(TileStamp::fromTiles({3, 2}, v, GridType::Hexagonal)->rotated());
    CHECK_FALSE(TileStamp::fromTiles({3, 3}, v));
}
TEST_CASE("editing: 붙이기는 Override 를 옮기고 빈 셀은 건너뛴다") {
    Tilemap m = makeMap(16, 16);
    const LayerId l = *m.addTileLayer("g");
    TileOverride o;
    o.solid = true;
    REQUIRE(m.setTile(l, {0, 0}, tile(1)));
    REQUIRE(m.setOverride(l, {0, 0}, o));
    REQUIRE(m.setTile(l, {9, 8}, tile(7)));
    const auto s = TileStamp::copy(m, l, TileSelection({0, 0, 2, 1}));
    REQUIRE(s);
    MapEditTransaction tx(m);
    CHECK(*tx.paste(l, {8, 8}, *s) == 1);
    CHECK(m.getTile(l, {9, 8}).id == World::id(7));
    CHECK(m.layer(l)->tiles()->findOverride({8, 8})->solid == true);
    CHECK(*tx.paste(l, {8, 8}, *s, {true}) == 1);
    CHECK(m.getTile(l, {9, 8}).isEmpty());
    CHECK(tx.paste(l, {15, 15}, *s->rotated())); // 맵 밖은 버린다
    CHECK(tx.commit());
}
TEST_CASE("editing: Hex 조각은 홀짝이 맞을 때만 붙는다") {
    auto m = TilemapBuilder("h").size(16, 16).grid(GridType::Hexagonal).layer("g").build();
    const LayerId l = m->layers()[0].id();
    REQUIRE(m->setTile(l, {2, 2}, tile(1)));
    const auto s = TileStamp::copy(*m, l, TileSelection({2, 2, 2, 2}));
    MapEditTransaction ok(*m);
    CHECK(ok.paste(l, {5, 4}, *s));
    CHECK(ok.commit());
    MapEditTransaction bad(*m);
    CHECK(bad.paste(l, {5, 5}, *s).error().code == ErrorCode::Unsupported);
}
TEST_CASE("editing: 기록은 바뀐 셀만 가지고 메모리 한도를 지킨다") {
    Tilemap m = makeMap(512, 512);
    const LayerId l = *m.addTileLayer("g");
    REQUIRE(m.fillRegion(l, {0, 0, 512, 512}, tile(0)));
    const auto edit = [&](TileRegion r, u32 t) {
        MapEditTransaction tx(m);
        REQUIRE(tx.fillRect(l, r, tile(t)));
        return std::move(*tx.commit());
    };
    const MapEditCommand one = edit({100, 100, 1, 1}, 1);
    CHECK(one.changedCells() == 1);
    CHECK(one.changedRegion(l) == TileRegion{100, 100, 1, 1});
    CHECK(one.memoryBytes() < 1024);
    MapEditHistory h({64 * 1024, 1000});
    for (i32 i = 0; i < 40; ++i) {
        CHECK(h.push(edit({i, i, 32, 32}, static_cast<u32>(i % 5) + 1)));
        CHECK(h.memoryBytes() <= 64 * 1024);
    }
    CHECK(h.size() < 40);
    CHECK(h.canUndo());
    const usize kept = h.size();
    while (h.canUndo()) {
        REQUIRE(h.undo(m));
    }
    CHECK(h.size() == kept);
    CHECK_FALSE(h.push(edit({0, 0, 512, 512}, 7))); // 명령 하나가 한도보다 크다
    CHECK(h.size() == 0);
    MapEditHistory few({usize{1} << 20, 2});
    for (u32 i = 1; i < 5; ++i) {
        CHECK(few.push(edit({0, 0, 2, 2}, i)));
    }
    CHECK(few.size() == 2);
}
TEST_CASE("editing: 밖에서 바뀐 맵은 되돌리지 않는다") {
    Tilemap m = makeMap(16, 16);
    const LayerId l = *m.addTileLayer("g");
    MapEditHistory h;
    MapEditTransaction tx(m, "fill");
    REQUIRE(tx.fillRect(l, {0, 0, 4, 4}, tile(1)));
    REQUIRE(h.push(*tx.commit()));
    CHECK(h.nextUndo()->label() == "fill");
    REQUIRE(m.setTile(l, {1, 1}, tile(2)));
    const Tilemap before = m;
    CHECK(h.undo(m).error().code == ErrorCode::ValidationFailed);
    CHECK(m.sameContent(before));
    CHECK(h.canUndo());
    REQUIRE(m.setTile(l, {1, 1}, tile(1)));
    REQUIRE(m.setLayerLocked(l, true));
    CHECK(h.undo(m).error().code == ErrorCode::PermissionDenied);
    REQUIRE(m.setLayerLocked(l, false));
    CHECK(h.undo(m));
    CHECK(m.statistics().chunks.nonEmptyCells == 0);
}
TEST_CASE("editing: 선택 영역") {
    TileSelection s(TileRegion{-5, -5, 4, 4});
    s.add(TileCoord{10, 10});
    CHECK(s.count() == 17);
    CHECK(s.bounds() == TileRegion{-5, -5, 16, 16});
    s.remove({-5, -5, 4, 1});
    CHECK(s.count() == 13);
    s.intersect(TileSelection(TileRegion{-5, -5, 5, 5}));
    CHECK(s.count() == 12);
    CHECK(s.bounds() == TileRegion{-5, -4, 4, 3});
}
TEST_CASE("editing: 붓의 모양") {
    const auto cells = [](u32 size, BrushShape shape) {
        const TileBrush b = TileBrush::single(tile(1), size, shape);
        int n = 0;
        for (i32 y = -10; y <= 10; ++y) {
            for (i32 x = -10; x <= 10; ++x) {
                n += b.covers(x, y) ? 1 : 0;
            }
        }
        return n;
    };
    CHECK(cells(1, BrushShape::Circle) == 1);
    CHECK(cells(4, BrushShape::Square) == 16);
    CHECK(cells(3, BrushShape::Circle) == 9);
    CHECK(cells(5, BrushShape::Circle) == 21);
}
