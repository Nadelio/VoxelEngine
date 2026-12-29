#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include <glm/glm.hpp>

#include "BlockRegistry.hpp"
#include "Grid.hpp"
#include "PhysicsConstants.hpp"

class Camera;

class Physics {
public:
    struct AABB {
        glm::vec3 min{};
        glm::vec3 max{};
    };

    enum class PostureState { STANDING, CROUCHING, CRAWLING };
    enum class FluidState { NONE, WADING, SWIMMING };

    struct Entity {
        glm::vec3 position{0.0f};
        glm::vec3 velocity{0.0f};

        float radius = 0.30f;
        float height = 1.80f;
        float eyeFromFeet = 1.62f;

        bool onGround = false;

        PostureState posture   = PostureState::STANDING;
        bool crawlActive = false;
        FluidState fluidState = FluidState::NONE;

        void teleportTo(const glm::vec3& newPosition) {
            position = newPosition;
            velocity = glm::vec3(0.0f);
            onGround = false;
        }

        const char* getPosture() {
            switch(posture) {
                case PostureState::STANDING: return "STANDING";
                case PostureState::CROUCHING: return "CROUCHED";
                case PostureState::CRAWLING: return "CRAWLING";
                default: return "UNKNOWN";
            }
        }

        const char* getFluidState() {
            switch(fluidState) {
                case FluidState::NONE: return "NONE";
                case FluidState::WADING: return "WADING";
                case FluidState::SWIMMING: return "SWIMMING";
                default: return "UNKNOWN";
            }
        }
    };

    // A gravity block that was removed from the integer grid and is falling smoothly.
    struct FallingBlock {
        glm::ivec3 gridTarget;  // integer grid cell currently being targeted
        glm::vec3  pos;         // continuous visual position (center of block)
        uint32_t   blockID;
        uint8_t    rotation;
        uint8_t    layers;
    };

    Physics(Grid& grid, const BlockRegistry& registry, std::string structuresDir = {})
        : grid_(grid), registry_(registry), structuresDir_(std::move(structuresDir)) {}

    void StepEntityEuler(Entity& entity,
                         float deltaSeconds,
                         const glm::vec3& desiredHorizontalVelocity,
                         bool jumpRequested,
                         bool crouchHeld,
                         bool crawlToggleThisFrame,
                         const PhysicsConstants& constants);

    void StepEntityFlying(Entity& entity,
                          float deltaSeconds,
                          const glm::vec3& desiredVelocity);

    void SetConstants(const PhysicsConstants& constants) { constants_ = constants; }
    const PhysicsConstants& GetConstants() const { return constants_; }

    // Checks at most 64 gravity candidates per call; remaining candidates stay active.
    void StepBlockGravity(float deltaSeconds);
    // Applies data-driven decay/growth rules with at most 64 checks per frame.
    void StepBlockUpdates(float deltaSeconds,
                          const std::function<std::string(glm::ivec3)>& biomeAt = {});

    // Smoothly advance all in-flight falling blocks and land them when they arrive.
    void UpdateFallingBlocks(float deltaSeconds);

    const std::vector<FallingBlock>& GetFallingBlocks() const { return fallingBlocks_; }

    // Returns true when a block may be placed at placePos for this entity/camera state.
    bool CanPlaceBlockAt(const Entity& entity, const Camera& camera, const glm::ivec3& placePos) const;

    // If entity is intersecting blocks, pushes it upward until clear (or safety cap).
    // Returns true if a push was applied.
    bool ForceEntityUpIfInsideBlock(Entity& entity) const;

    void teleportTo(Entity& entity, const glm::vec3& newPosition, Camera* camera = nullptr) const;

private:
    AABB EntityAABB(const Entity& entity) const;
    bool IntersectsWorld(const AABB& aabb) const;
    bool MoveEntityAxis(Entity& entity, int axis, float delta, float stepHeight = 0.0f) const;
    bool TryStepUp(Entity& entity, int axis, float delta, float stepHeight) const;
    bool CanFitPosture(const Entity& entity, float newHeight, float newEyeFromFeet) const;

    Grid& grid_;
    const BlockRegistry& registry_;
    std::string structuresDir_;

    float blockGravityAccumulator_ = 0.0f;
    double blockSimulationTime_ = 0.0;
    double blockUpdateCredits_ = 0.0;
    size_t blockUpdateCursor_ = 0;
    size_t blockUpdatesRemaining_ = 0;
    size_t blockUpdateRate_ = 0;
    uint64_t blockUpdateGeneration_ = 0;
    std::vector<FallingBlock> fallingBlocks_;
    PhysicsConstants constants_;

    static constexpr float kAxisStep = 0.05f;
    static constexpr float kGroundProbe = 0.03f;
    static constexpr float kBlockStepSeconds = 0.12f;
};
