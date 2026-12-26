#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "Grid.hpp"
#include "TerrainGen.hpp"
#include "FluidGrid.hpp"

// Format (version 7):
// Header
//   [4]  magic          : "VXLW"
//   [1]  version        : uint8  (1=legacy, 2=current)
//   v1: [4]  seed       : int32_t (little-endian)
//   v2: [8]  seed       : int64_t (little-endian)
//   [1]  worldType      : uint8  (0=default, 1=single_biome, 2=superflat)
//   # if worldType == 1 (single_biome)
//   [2]  biomeNameLen   : uint16_t
//   [N]  biomeName      : utf-8 bytes
//   # end if
//   # if worldType == 2 (superflat)
//   v1: [1]  layerCount : uint8  (0..255, bottom-to-top order)
//   v2: [2]  layerCount : uint16_t (0..512, bottom-to-top order)
//   for each layer:
//     [4]  blockID      : uint32_t
//     [1]  thickness    : uint8  (1..255)
//   # end if
//   [1]  datapackCount  : uint8
//   for each datapack:
//     [2]  pathLen      : uint16_t
//     [N]  path         : utf-8 bytes
//   v2: [4]  playerPosX : float  (IEEE 754, little-endian)
//   v2: [4]  playerPosY : float
//   v2: [4]  playerPosZ : float
//   v7: [4]  fluidIdOffset : uint32_t, the block-ID count when saved
//   [1]  endOfHeader    : 0xFF sentinel
//
// For v5+, compressed block records and fluid records are length-prefixed.
// Block record:
//   [4]  blockID        : uint32_t
//   [4]  x              : int32_t
//   [4]  y              : int32_t
//   [4]  z              : int32_t
//   [1]  rotation       : uint8
//   v6: [1] layers      : uint8
// Fluid record: uint32 ID, three int32 coordinates, uint8 level, uint8 source.
//
// All multi-byte integers are little-endian.

struct WorldFile {
    enum class WorldType : uint8_t {
        Default     = 0,
        SingleBiome = 1,
        Superflat   = 2,
    };

    // Metadata stored in the file header.
    struct Header {
        int64_t          seed         = 0;
        WorldType        worldType    = WorldType::Default;
        std::string      singleBiome;    // only used when worldType == SingleBiome
        std::vector<SuperflatLayer> superflatLayers; // only used when worldType == Superflat
        std::vector<std::string> datapacks;
        glm::vec3        playerPos    = {0.0f, 0.0f, 0.0f};
        bool             hasPlayerPos = false;
        std::optional<uint32_t> legacyFluidOffset;
    };

    // Save the current grid to `path`. Returns true on success.
    static bool Save(const std::string& path,
                     const Header& header,
                     const Grid& grid,
                     const FluidGrid& fluidGrid);

    // Load a world file from `path`.
    // On success: populates `headerOut`, clears `grid`, and fills it with the saved blocks.
    // Returns false and leaves both grids unmodified on any error. Version 6
    // files containing fluids require their original ID offset; if omitted,
    // needsLegacyFluidOffset is set so the caller can request it.
    static bool Load(const std::string& path,
                     Header& headerOut,
                     Grid& grid,
                     FluidGrid& fluidGrid,
                     std::optional<uint32_t> legacyFluidOffset = std::nullopt,
                     bool* needsLegacyFluidOffset = nullptr);

    // Read only the header from a world file, without loading block data.
    // Useful for listing worlds without the memory cost of loading the full grid.
    static bool ReadHeader(const std::string& path, Header& headerOut);
};
