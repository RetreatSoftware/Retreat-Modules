#include "floor.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "retreat_engine_gpu/image.hpp"

namespace retreat::modules_arena {

namespace {

// Tiles along each side of the floor (3 m tiles on the 60 m arena).
constexpr std::uint32_t tiles = 20;
// The two tile colors, sRGB.
constexpr std::array<std::uint8_t, 4> light{176, 174, 168, 255};
constexpr std::array<std::uint8_t, 4> dark{146, 148, 150, 255};

}  // namespace

engine_assets::TextureRef floor_tiles() {
    std::vector<std::uint8_t> pixels;
    pixels.reserve(std::size_t{tiles} * tiles * 4);
    for (std::uint32_t index = 0; index < tiles * tiles; ++index) {
        const auto& color = ((index % tiles) + (index / tiles)) % 2 == 0 ? light : dark;
        pixels.insert(pixels.end(), color.begin(), color.end());
    }
    auto texture = std::make_shared<engine_assets::TextureAsset>();
    texture->state = engine_assets::AssetState::Ready;
    texture->levels.push_back({.width = tiles, .height = tiles, .rgba = std::move(pixels)});
    engine_assets::SamplerSpec sampler;
    sampler.filter = engine_gpu::Filter::Nearest;
    sampler.mip_filter = engine_gpu::Filter::Nearest;
    sampler.anisotropy = 1;
    return {.texture = std::move(texture), .sampler = sampler};
}

}  // namespace retreat::modules_arena
