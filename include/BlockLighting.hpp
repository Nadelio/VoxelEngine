#pragma once

#include <optional>
#include <unordered_map>
#include <vector>

#include "BlockRegistry.hpp"
#include "Grid.hpp"
#include "Lighting.hpp"

class BlockLighting {
public:
    static constexpr std::size_t ShadowBudget = 16;
    struct MovingBlock {
        uint32_t blockID = 0;
        glm::mat4 model{1.0f};
    };

    void Clear();
    void Update(const Grid& grid, const BlockRegistry& registry,
                const std::vector<MovingBlock>& moving,
                const std::optional<MovingBlock>& held, double dt);
    LightingFrame BuildFrame(const LightingScene& manual, const glm::vec3& viewPosition) const;

private:
    struct PositionHash {
        std::size_t operator()(const glm::ivec3& pos) const noexcept;
    };
    struct Emitter {
        LightId id = 0;
        uint32_t blockID = 0;
        BlockLightEmission definition;
        glm::mat4 model{1.0f};
    };

    void UpdatePlaced(const Grid& grid, const BlockRegistry& registry);
    void UpdateMoving(const BlockRegistry& registry, const std::vector<MovingBlock>& moving,
                      const std::optional<MovingBlock>& held);
    void Replace(std::optional<Emitter>& emitter, const BlockRegistry& registry,
                 const std::optional<MovingBlock>& block);
    PointLight MakeLight(const Emitter& emitter) const;

    LightingScene emitters_;
    std::unordered_map<glm::ivec3, Emitter, PositionHash> placed_;
    std::vector<std::optional<Emitter>> moving_;
    std::optional<Emitter> held_;
    const Grid* grid_ = nullptr;
    const BlockRegistry* registry_ = nullptr;
    std::uint64_t registryRevision_ = 0;
    std::uint64_t gridRevision_ = 0;
    bool initialized_ = false;
    double time_ = 0.0;
};
