#pragma once
// Spriteryta TextureAtlas → Atlas 타일셋 (헤더 전용). Spriteryta 0.1 링크가 필요하다.
//
//   auto tileset = tiloryta::tilesetFromAtlas({1}, "terrain", atlas);
//
// 아틀라스의 프레임 순서가 타일 번호가 되고 스프라이트 이름이 타일 이름이 된다. 순서가 바뀌면 번호도 바뀌므로 맵을 만든 뒤에는
// 아틀라스 끝에만 더하거나 tileNumber 로 번호를 정한다. 타일은 칸을 가득 채우므로 Trim · 회전한 프레임은 Unsupported 다
// (spriteryta pack --no-trim 으로 만든다).

#include <functional>

#include <spriteryta/atlas/TextureAtlas.hpp>

#include <tiloryta/tileset/Tileset.hpp>

namespace tiloryta::inline TILORYTA_ABI_NAMESPACE {

// describe: 이름을 뺀 타일의 성질을 채운다. tileNumber: 프레임의 타일 번호. 둘 다 없어도 된다
[[nodiscard]] inline Result<std::shared_ptr<const Tileset>> tilesetFromAtlas(TilesetId id, std::string name, const spriteryta::TextureAtlas& atlas,
                                                                             const std::function<void(const spriteryta::SpriteFrame&, TileDescriptor&)>& describe = {},
                                                                             const std::function<u32(const spriteryta::SpriteFrame&)>& tileNumber = {}) {
    TilesetDescriptor d;
    d.id = id;
    d.name = std::move(name);
    d.kind = TilesetKind::Atlas;
    TilesetBuilder b(std::move(d));
    for (const spriteryta::AtlasPage& p : atlas.pages()) {
        if (auto r = b.addTexture({p.imageName, {p.size.width, p.size.height}}); !r) {
            return r.failure();
        }
    }
    u32 next = 0;
    for (const spriteryta::SpriteFrame& f : atlas.frames()) {
        if (f.region.rotated || f.trimmed()) {
            return makeError(ErrorCode::Unsupported, "tiles cannot use trimmed or rotated sprites", f.name);
        }
        TileDescriptor t;
        if (describe) {
            describe(f, t);
        }
        t.metadata.name = f.name;
        const spriteryta::RectU& r = f.region.rect;
        if (auto ok = b.addAtlasTile({f.region.page, {r.x, r.y, r.width, r.height}, f.id.value}, std::move(t), tileNumber ? tileNumber(f) : next); !ok) {
            return ok.failure();
        }
        ++next;
    }
    return b.build();
}

} // namespace tiloryta
