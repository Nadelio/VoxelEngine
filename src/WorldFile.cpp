#ifdef _MSC_VER
#define _CRT_SECURE_NO_WARNINGS
#endif
#include "WorldFile.hpp"
#include "Compress.hpp"

#include <cstdio>
#include <cstring>
#include <vector>

namespace {
    bool writeU8(std::FILE* f, uint8_t v) {
        return std::fwrite(&v, 1, 1, f) == 1;
    }

    bool writeU16(std::FILE* f, uint16_t v) {
        const uint8_t buf[2] = {
            static_cast<uint8_t>(v & 0xFF),
            static_cast<uint8_t>((v >> 8) & 0xFF),
        };
        return std::fwrite(buf, 1, 2, f) == 2;
    }

    bool writeI32(std::FILE* f, int32_t v) {
        const uint32_t u = static_cast<uint32_t>(v);
        const uint8_t buf[4] = {
            static_cast<uint8_t>(u        & 0xFF),
            static_cast<uint8_t>((u >>  8) & 0xFF),
            static_cast<uint8_t>((u >> 16) & 0xFF),
            static_cast<uint8_t>((u >> 24) & 0xFF),
        };
        return std::fwrite(buf, 1, 4, f) == 4;
    }

    bool writeU32(std::FILE* f, uint32_t v) {
        return writeI32(f, static_cast<int32_t>(v));
    }

    bool writeString(std::FILE* f, const std::string& s) {
        if (s.size() > 0xFFFF) return false;
        if (!writeU16(f, static_cast<uint16_t>(s.size()))) return false;
        if (!s.empty() && std::fwrite(s.data(), 1, s.size(), f) != s.size()) return false;
        return true;
    }

    bool readU8(std::FILE* f, uint8_t& out) {
        return std::fread(&out, 1, 1, f) == 1;
    }

    bool readU16(std::FILE* f, uint16_t& out) {
        uint8_t buf[2];
        if (std::fread(buf, 1, 2, f) != 2) return false;
        out = static_cast<uint16_t>(buf[0]) | (static_cast<uint16_t>(buf[1]) << 8);
        return true;
    }

    bool readI32(std::FILE* f, int32_t& out) {
        uint8_t buf[4];
        if (std::fread(buf, 1, 4, f) != 4) return false;
        const uint32_t u = static_cast<uint32_t>(buf[0])
                        | (static_cast<uint32_t>(buf[1]) <<  8)
                        | (static_cast<uint32_t>(buf[2]) << 16)
                        | (static_cast<uint32_t>(buf[3]) << 24);
        out = static_cast<int32_t>(u);
        return true;
    }

    bool readU32(std::FILE* f, uint32_t& out) {
        int32_t v;
        if (!readI32(f, v)) return false;
        out = static_cast<uint32_t>(v);
        return true;
    }

    bool readString(std::FILE* f, std::string& out) {
        uint16_t len;
        if (!readU16(f, len)) return false;
        out.resize(len);
        if (len > 0 && std::fread(out.data(), 1, len, f) != len) return false;
        return true;
    }

    bool writeI64(std::FILE* f, int64_t v) {
        const uint64_t u = static_cast<uint64_t>(v);
        const uint8_t buf[8] = {
            static_cast<uint8_t>(u        & 0xFF),
            static_cast<uint8_t>((u >>  8) & 0xFF),
            static_cast<uint8_t>((u >> 16) & 0xFF),
            static_cast<uint8_t>((u >> 24) & 0xFF),
            static_cast<uint8_t>((u >> 32) & 0xFF),
            static_cast<uint8_t>((u >> 40) & 0xFF),
            static_cast<uint8_t>((u >> 48) & 0xFF),
            static_cast<uint8_t>((u >> 56) & 0xFF),
        };
        return std::fwrite(buf, 1, 8, f) == 8;
    }

    bool readI64(std::FILE* f, int64_t& out) {
        uint8_t buf[8];
        if (std::fread(buf, 1, 8, f) != 8) return false;
        const uint64_t u = static_cast<uint64_t>(buf[0])
                        | (static_cast<uint64_t>(buf[1]) <<  8)
                        | (static_cast<uint64_t>(buf[2]) << 16)
                        | (static_cast<uint64_t>(buf[3]) << 24)
                        | (static_cast<uint64_t>(buf[4]) << 32)
                        | (static_cast<uint64_t>(buf[5]) << 40)
                        | (static_cast<uint64_t>(buf[6]) << 48)
                        | (static_cast<uint64_t>(buf[7]) << 56);
        out = static_cast<int64_t>(u);
        return true;
    }

    bool writeFloat(std::FILE* f, float v) {
        uint32_t u;
        std::memcpy(&u, &v, sizeof(u));
        return writeU32(f, u);
    }

    bool readFloat(std::FILE* f, float& out) {
        uint32_t u;
        if (!readU32(f, u)) return false;
        std::memcpy(&out, &u, sizeof(out));
        return true;
    }
}

bool WorldFile::Save(const std::string& path,
                     const Header& header,
                     const Grid& grid,
                     const FluidGrid& fluidGrid) {
    if (fluidGrid.FluidCount() > 0 && !fluidGrid.GetRegistry()) {
        std::fprintf(stderr, "Cannot save fluids without a fluid registry.\n");
        return false;
    }
    bool validFluids = true;
    fluidGrid.VisitFluids([&](glm::ivec3, uint32_t fluidID, uint8_t, bool) {
        const FluidRegistry* registry = fluidGrid.GetRegistry();
        if (!registry || fluidID < registry->IDOffset() || !registry->Get(fluidID))
            validFluids = false;
    });
    if (!validFluids) {
        std::fprintf(stderr, "Cannot save a world with unregistered fluid IDs.\n");
        return false;
    }
    std::FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;

    // header
    // magic
    if (std::fwrite("VXLW", 1, 4, f) != 4)          goto fail;
    if (!writeU8(f, 7))                               goto fail;
    // seed (int64)
    if (!writeI64(f, header.seed))                    goto fail;
    // world type
    if (!writeU8(f, static_cast<uint8_t>(header.worldType))) goto fail;
    // optional single-biome name
    if (header.worldType == WorldType::SingleBiome) {
        if (!writeString(f, header.singleBiome))      goto fail;
    }
    // optional superflat layers (bottom to top)
    if (header.worldType == WorldType::Superflat) {
        if (header.superflatLayers.size() > 0xFFFF)   goto fail;
        if (!writeU16(f, static_cast<uint16_t>(header.superflatLayers.size()))) goto fail;
        for (const auto& layer : header.superflatLayers) {
            if (!writeU32(f, layer.blockID))              goto fail;
            const int t = std::max(1, std::min(255, layer.thickness));
            if (!writeU8(f, static_cast<uint8_t>(t)))     goto fail;
        }
    }
    // datapack paths
    if (header.datapacks.size() > 0xFF)               goto fail;
    if (!writeU8(f, static_cast<uint8_t>(header.datapacks.size()))) goto fail;
    for (const auto& dp : header.datapacks) {
        if (!writeString(f, dp))                      goto fail;
    }
    // player position
    if (!writeFloat(f, header.playerPos.x))           goto fail;
    if (!writeFloat(f, header.playerPos.y))           goto fail;
    if (!writeFloat(f, header.playerPos.z))           goto fail;
    if (!writeU32(f, fluidGrid.GetRegistry() ? fluidGrid.GetRegistry()->IDOffset() : 0)) goto fail;
    // end-of-header sentinel
    if (!writeU8(f, 0xFF))                            goto fail;

    // block records
    {
        std::vector<uint8_t> raw;
        grid.VisitBlocks([&](const glm::ivec3& pos, uint32_t blockID) {
            auto pushU32 = [&](uint32_t v) {
                raw.push_back(static_cast<uint8_t>(v        & 0xFF));
                raw.push_back(static_cast<uint8_t>((v >>  8) & 0xFF));
                raw.push_back(static_cast<uint8_t>((v >> 16) & 0xFF));
                raw.push_back(static_cast<uint8_t>((v >> 24) & 0xFF));
            };
            pushU32(blockID);
            pushU32(static_cast<uint32_t>(pos.x));
            pushU32(static_cast<uint32_t>(pos.y));
            pushU32(static_cast<uint32_t>(pos.z));
            raw.push_back(grid.GetBlockRotation(pos));
            raw.push_back(grid.GetBlockLayers(pos));
        });
        std::vector<uint8_t> payload;
        if (!Compress::Encode(raw.data(), raw.size(), payload)) goto fail;
        if (payload.size() > 0xFFFFFFFFu) goto fail;
        if (!writeU32(f, static_cast<uint32_t>(payload.size()))) goto fail;
        if (std::fwrite(payload.data(), 1, payload.size(), f) != payload.size()) goto fail;
    }

    // fluid records
    {
        std::vector<uint8_t> raw;
        fluidGrid.VisitFluids([&](glm::ivec3 pos, uint32_t fluidID, uint8_t level, bool isSource) {
            auto pushU32 = [&](uint32_t v) {
                raw.push_back(static_cast<uint8_t>(v        & 0xFF));
                raw.push_back(static_cast<uint8_t>((v >>  8) & 0xFF));
                raw.push_back(static_cast<uint8_t>((v >> 16) & 0xFF));
                raw.push_back(static_cast<uint8_t>((v >> 24) & 0xFF));
            };
            pushU32(fluidID);
            pushU32(static_cast<uint32_t>(pos.x));
            pushU32(static_cast<uint32_t>(pos.y));
            pushU32(static_cast<uint32_t>(pos.z));
            raw.push_back(level);
            raw.push_back(isSource ? 1u : 0u);
        });
        std::vector<uint8_t> payload;
        if (!Compress::Encode(raw.data(), raw.size(), payload)) goto fail;
        if (payload.size() > 0xFFFFFFFFu) goto fail;
        if (std::fwrite("FLD!", 1, 4, f) != 4) goto fail;
        if (!writeU32(f, static_cast<uint32_t>(payload.size()))) goto fail;
        if (std::fwrite(payload.data(), 1, payload.size(), f) != payload.size()) goto fail;
    }

    std::fclose(f);
    return true;

fail:
    std::fclose(f);
    return false;
}

bool WorldFile::Load(const std::string& path,
                     Header& headerOut,
                     Grid& grid,
                     FluidGrid& fluidGrid,
                     std::optional<uint32_t> legacyFluidOffset,
                     bool* needsLegacyFluidOffset) {
    if (needsLegacyFluidOffset) *needsLegacyFluidOffset = false;
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;

    Header h;
    struct BlockRecord { uint32_t id; int32_t x, y, z; uint8_t rotation = 0; uint8_t layers = 0; };
    struct FluidRecord { uint32_t id; int32_t x, y, z; uint8_t level; bool isSource; };
    std::vector<BlockRecord> records;
    std::vector<FluidRecord> fluidRecords;
    uint32_t savedFluidOffset = 0;

    // magic
    char magic[4];
    if (std::fread(magic, 1, 4, f) != 4 || std::memcmp(magic, "VXLW", 4) != 0) goto fail;

    // version
    uint8_t version;
    if (!readU8(f, version) || version < 1 || version > 7) goto fail;

    // seed
    if (version == 1) {
        int32_t s32;
        if (!readI32(f, s32)) goto fail;
        h.seed = static_cast<int64_t>(s32);
    } else {
        if (!readI64(f, h.seed)) goto fail;
    }

    // world type
    {
        uint8_t wt;
        if (!readU8(f, wt)) goto fail;
        h.worldType = static_cast<WorldType>(wt);
    }

    // optional single-biome name
    if (h.worldType == WorldType::SingleBiome) {
        if (!readString(f, h.singleBiome)) goto fail;
    }
    // optional superflat layers
    if (h.worldType == WorldType::Superflat) {
        if (version == 1) {
            uint8_t layerCount;
            if (!readU8(f, layerCount)) goto fail;
            h.superflatLayers.resize(layerCount);
        } else {
            uint16_t layerCount;
            if (!readU16(f, layerCount)) goto fail;
            h.superflatLayers.resize(layerCount);
        }
        for (auto& layer : h.superflatLayers) {
            if (!readU32(f, layer.blockID)) goto fail;
            uint8_t thick;
            if (!readU8(f, thick)) goto fail;
            layer.thickness = static_cast<int>(thick);
        }
    }

    // datapack paths
    {
        uint8_t dpCount;
        if (!readU8(f, dpCount)) goto fail;
        h.datapacks.resize(dpCount);
        for (auto& dp : h.datapacks) {
            if (!readString(f, dp)) goto fail;
        }
    }

    // player position (v2 only)
    if (version >= 2) {
        if (!readFloat(f, h.playerPos.x)) goto fail;
        if (!readFloat(f, h.playerPos.y)) goto fail;
        if (!readFloat(f, h.playerPos.z)) goto fail;
        h.hasPlayerPos = true;
    }
    if (version >= 7 && !readU32(f, savedFluidOffset)) goto fail;

    // end-of-header sentinel
    {
        uint8_t sentinel;
        if (!readU8(f, sentinel) || sentinel != 0xFF) goto fail;
    }

    // block records
    {
        if (version >= 4) {
            std::vector<uint8_t> fileBuf;
            if (version >= 5) {
                uint32_t blockPayloadSize;
                if (!readU32(f, blockPayloadSize)) goto fail;
                fileBuf.resize(blockPayloadSize);
                if (blockPayloadSize > 0 &&
                    std::fread(fileBuf.data(), 1, blockPayloadSize, f) != blockPayloadSize)
                    goto fail;
            } else {
                uint8_t chunk[4096];
                std::size_t n;
                while ((n = std::fread(chunk, 1, sizeof(chunk), f)) > 0)
                    fileBuf.insert(fileBuf.end(), chunk, chunk + n);
            }
            std::vector<uint8_t> raw;
            if (!Compress::Decode(fileBuf.data(), fileBuf.size(), raw)) goto fail;
            std::size_t pos = 0;
            const std::size_t rawLen = raw.size();
            if (rawLen % (version >= 6 ? 18 : 17) != 0) goto fail;
            while (pos + (version >= 6 ? 18 : 17) <= rawLen) {
                BlockRecord r;
                r.id = static_cast<uint32_t>(raw[pos])
                     | (static_cast<uint32_t>(raw[pos+1]) <<  8)
                     | (static_cast<uint32_t>(raw[pos+2]) << 16)
                     | (static_cast<uint32_t>(raw[pos+3]) << 24);
                pos += 4;
                r.x = static_cast<int32_t>(static_cast<uint32_t>(raw[pos])
                    | (static_cast<uint32_t>(raw[pos+1]) <<  8)
                    | (static_cast<uint32_t>(raw[pos+2]) << 16)
                    | (static_cast<uint32_t>(raw[pos+3]) << 24));
                pos += 4;
                r.y = static_cast<int32_t>(static_cast<uint32_t>(raw[pos])
                    | (static_cast<uint32_t>(raw[pos+1]) <<  8)
                    | (static_cast<uint32_t>(raw[pos+2]) << 16)
                    | (static_cast<uint32_t>(raw[pos+3]) << 24));
                pos += 4;
                r.z = static_cast<int32_t>(static_cast<uint32_t>(raw[pos])
                    | (static_cast<uint32_t>(raw[pos+1]) <<  8)
                    | (static_cast<uint32_t>(raw[pos+2]) << 16)
                    | (static_cast<uint32_t>(raw[pos+3]) << 24));
                pos += 4;
                r.rotation = raw[pos++];
                r.layers = version >= 6 ? raw[pos++] : 0;
                records.push_back(r);
            }
        } else {
            for (;;) {
                uint32_t id;
                if (!readU32(f, id)) {
                    if (std::feof(f)) break;
                    goto fail;
                }
                int32_t x, y, z;
                if (!readI32(f, x) || !readI32(f, y) || !readI32(f, z)) goto fail;
                uint8_t rot = 0;
                if (version >= 3) {
                    if (!readU8(f, rot)) goto fail;
                }
                records.push_back({id, x, y, z, rot});
            }
        }

    }

    if (version >= 5) {
        char marker[4];
        if (std::fread(marker, 1, 4, f) != 4 ||
            std::memcmp(marker, "FLD!", 4) != 0)
            goto fail;
        uint32_t fluidPayloadSize;
        if (!readU32(f, fluidPayloadSize)) goto fail;
        std::vector<uint8_t> fileBuf(fluidPayloadSize);
        if (fluidPayloadSize > 0 &&
            std::fread(fileBuf.data(), 1, fluidPayloadSize, f) != fluidPayloadSize)
            goto fail;
        std::vector<uint8_t> raw;
        if (!Compress::Decode(fileBuf.data(), fileBuf.size(), raw)) goto fail;
        if (raw.size() % 18 != 0) goto fail;
        if (version == 6 && !raw.empty() && !legacyFluidOffset) {
            if (needsLegacyFluidOffset) *needsLegacyFluidOffset = true;
            std::fprintf(stderr, "World '%s' needs its original fluid ID offset.\n", path.c_str());
            goto fail;
        }
        if (!raw.empty() && !fluidGrid.GetRegistry()) {
            std::fprintf(stderr, "Cannot load fluids without a fluid registry.\n");
            goto fail;
        }
        if (version == 6 && legacyFluidOffset) {
            savedFluidOffset = *legacyFluidOffset;
            h.legacyFluidOffset = legacyFluidOffset;
        }
        std::size_t pos = 0;
        while (pos + 18 <= raw.size()) {
            auto readRawU32 = [&](uint32_t& value) {
                value = static_cast<uint32_t>(raw[pos])
                      | (static_cast<uint32_t>(raw[pos + 1]) << 8)
                      | (static_cast<uint32_t>(raw[pos + 2]) << 16)
                      | (static_cast<uint32_t>(raw[pos + 3]) << 24);
                pos += 4;
            };
            uint32_t fluidID, ux, uy, uz;
            readRawU32(fluidID);
            readRawU32(ux);
            readRawU32(uy);
            readRawU32(uz);
            const int32_t x = static_cast<int32_t>(ux);
            const int32_t y = static_cast<int32_t>(uy);
            const int32_t z = static_cast<int32_t>(uz);
            const uint8_t level = raw[pos++];
            const bool isSource = raw[pos++] != 0;
            if (version < 6) {
                if (fluidID == 12 && fluidGrid.GetRegistry()) {
                    if (const FluidData* water = fluidGrid.GetRegistry()->GetByName("WATER"))
                        fluidID = water->fluidID;
                } else if (fluidID == 13 && fluidGrid.GetRegistry()) {
                    if (const FluidData* lava = fluidGrid.GetRegistry()->GetByName("LAVA"))
                        fluidID = lava->fluidID;
                }
            } else {
                if (fluidID < savedFluidOffset) {
                    std::fprintf(stderr, "Invalid saved fluid ID %u for offset %u.\n", fluidID, savedFluidOffset);
                    goto fail;
                }
                const uint64_t translated = static_cast<uint64_t>(fluidID - savedFluidOffset) +
                                            fluidGrid.GetRegistry()->IDOffset();
                if (translated > UINT32_MAX || !fluidGrid.GetRegistry()->Get(static_cast<uint32_t>(translated))) {
                    std::fprintf(stderr, "Saved fluid ID %u cannot be resolved with offset %u.\n", fluidID, savedFluidOffset);
                    goto fail;
                }
                fluidID = static_cast<uint32_t>(translated);
            }
            fluidRecords.push_back({fluidID, x, y, z, level, isSource});
        }
    }

    grid.Clear();
    for (const auto& r : records) {
        uint8_t layers = r.layers;
        if (version < 6 && grid.GetRegistry()) {
            const BlockData* block = grid.GetRegistry()->Get(r.id);
            if (block && block->layers.enabled) layers = block->layers.maxLayers;
        }
        grid.AddBlockBulk(r.x, r.y, r.z, r.id, r.rotation, layers);
    }
    fluidGrid.Clear();
    for (const auto& r : fluidRecords)
        fluidGrid.SetFluidBulk(r.x, r.y, r.z, r.id, r.level, r.isSource);
    fluidGrid.MarkAllDirty();

    std::fclose(f);
    headerOut = h;
    return true;

fail:
    std::fclose(f);
    return false;
}

bool WorldFile::ReadHeader(const std::string& path, Header& headerOut) {
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;

    Header h;

    char magic[4];
    if (std::fread(magic, 1, 4, f) != 4 || std::memcmp(magic, "VXLW", 4) != 0) goto fail;

    uint8_t version;
    if (!readU8(f, version) || version < 1 || version > 7) goto fail;

    // seed
    if (version == 1) {
        int32_t s32;
        if (!readI32(f, s32)) goto fail;
        h.seed = static_cast<int64_t>(s32);
    } else {
        if (!readI64(f, h.seed)) goto fail;
    }

    {
        uint8_t wt;
        if (!readU8(f, wt)) goto fail;
        h.worldType = static_cast<WorldType>(wt);
    }

    if (h.worldType == WorldType::SingleBiome) {
        if (!readString(f, h.singleBiome)) goto fail;
    }
    // optional superflat layers
    if (h.worldType == WorldType::Superflat) {
        if (version == 1) {
            uint8_t layerCount;
            if (!readU8(f, layerCount)) goto fail;
            h.superflatLayers.resize(layerCount);
        } else {
            uint16_t layerCount;
            if (!readU16(f, layerCount)) goto fail;
            h.superflatLayers.resize(layerCount);
        }
        for (auto& layer : h.superflatLayers) {
            if (!readU32(f, layer.blockID)) goto fail;
            uint8_t thick;
            if (!readU8(f, thick)) goto fail;
            layer.thickness = static_cast<int>(thick);
        }
    }

    {
        uint8_t dpCount;
        if (!readU8(f, dpCount)) goto fail;
        h.datapacks.resize(dpCount);
        for (auto& dp : h.datapacks) {
            if (!readString(f, dp)) goto fail;
        }
    }

    // player position (v2 only)
    if (version >= 2) {
        if (!readFloat(f, h.playerPos.x)) goto fail;
        if (!readFloat(f, h.playerPos.y)) goto fail;
        if (!readFloat(f, h.playerPos.z)) goto fail;
        h.hasPlayerPos = true;
    }
    if (version >= 7) {
        uint32_t savedFluidOffset;
        if (!readU32(f, savedFluidOffset)) goto fail;
    }

    {
        uint8_t sentinel;
        if (!readU8(f, sentinel) || sentinel != 0xFF) goto fail;
    }

    std::fclose(f);
    headerOut = h;
    return true;

fail:
    std::fclose(f);
    return false;
}
