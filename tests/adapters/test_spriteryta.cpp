#include <tiloryta/adapters/SpriterytaAdapter.hpp>

#include "TestUtil.hpp"
using namespace testutil;

TEST_CASE("Spriteryta: 아틀라스로 타일셋을 만든다") {
    const auto frame = [](const char* name, spriteryta::RectU rect) {
        spriteryta::SpriteFrame f;
        f.name = name;
        f.id = spriteryta::SpriteId::fromName(name);
        f.originalSize = {rect.width, rect.height};
        f.sourceRect = {0, 0, rect.width, rect.height};
        f.region.rect = rect;
        return f;
    };
    std::vector<spriteryta::SpriteFrame> frames{frame("grass", {0, 0, 32, 32}), frame("water", {32, 0, 32, 32})};
    const auto atlas = spriteryta::TextureAtlas::create({{{64, 32}, "terrain.png"}}, frames);
    REQUIRE(atlas);
    const auto set = tilesetFromAtlas({3}, "terrain", *atlas, [](const auto& f, TileDescriptor& t) { t.properties.buildable = f.name != "water"; });
    REQUIRE(set);
    const TileDefinition* water = (*set)->find("water");
    REQUIRE(water != nullptr);
    CHECK(water->id == TileId::make({3}, 1));
    CHECK(water->sprite.rect == RectU{32, 0, 32, 32});
    CHECK(water->sprite.spriteId == spriteryta::SpriteId::fromName("water").value);
    CHECK_FALSE(water->properties.buildable);
    CHECK((*set)->textures()[0].source == "terrain.png");
    CHECK(tilesetFromAtlas({3}, "t", *atlas, {}, [](const auto& f) { return f.name == "grass" ? 7u : 9u; })->get()->find(9u) != nullptr);
    frames[0].sourceRect = {1, 1, 32, 32};
    frames[0].originalSize = {34, 34};
    const auto trimmed = spriteryta::TextureAtlas::create({{{64, 32}, "terrain.png"}}, frames);
    REQUIRE(trimmed);
    CHECK(tilesetFromAtlas({3}, "t", *trimmed).error().code == ErrorCode::Unsupported);
}
