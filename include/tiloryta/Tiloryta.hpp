#pragma once
// 코어 전체. 파일 · JSON · 외부 포맷은 Tiloryta::IO 를 링크하고 <tiloryta/io/…>, <tiloryta/interop/…> 를 따로 포함한다.
// 다른 SDK 와의 어댑터는 <tiloryta/adapters/…> 에 있다.

#include <tiloryta/autotile/AutoTile.hpp>
#include <tiloryta/chunk/Chunk.hpp>
#include <tiloryta/coordinate/BitGrid.hpp>
#include <tiloryta/coordinate/Coordinate.hpp>
#include <tiloryta/core/Base.hpp>
#include <tiloryta/core/Properties.hpp>
#include <tiloryta/core/VersionInfo.hpp>
#include <tiloryta/editing/Editing.hpp>
#include <tiloryta/layer/Layer.hpp>
#include <tiloryta/layer/MapObject.hpp>
#include <tiloryta/map/Tilemap.hpp>
#include <tiloryta/navigation/NavigationData.hpp>
#include <tiloryta/query/MapQuery.hpp>
#include <tiloryta/query/PathQuery.hpp>
#include <tiloryta/rendering/RenderData.hpp>
#include <tiloryta/serialization/Binary.hpp>
#include <tiloryta/terrain/SubGrid.hpp>
#include <tiloryta/terrain/Terrain.hpp>
#include <tiloryta/tile/Tile.hpp>
#include <tiloryta/tileset/Tileset.hpp>
#include <tiloryta/validation/Validation.hpp>
