// c/c++ stdlib
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <optional>
#include <vector>

// glm
#define GLM_ENABLE_EXPERIMENTAL
#include <glm/gtx/norm.hpp>

// voxel engine
#include "Physics.hpp"
#include "Camera.hpp"
namespace {
bool BlockIntersectsAabb(const glm::ivec3& blockPos, const Physics::AABB& aabb, float height = 1.0f) {
    const glm::vec3 blockMin = glm::vec3(blockPos) - glm::vec3(0.5f);
    const glm::vec3 blockMax = blockMin + glm::vec3(1.0f, height, 1.0f);
    constexpr float kEps = 0.0001f;
    return (aabb.min.x < blockMax.x - kEps && aabb.max.x > blockMin.x + kEps) &&
           (aabb.min.y < blockMax.y - kEps && aabb.max.y > blockMin.y + kEps) &&
           (aabb.min.z < blockMax.z - kEps && aabb.max.z > blockMin.z + kEps);
}
}

Physics::AABB Physics::EntityAABB(const Entity& entity) const {
    return {
        glm::vec3(entity.position.x - entity.radius,
                  entity.position.y - entity.eyeFromFeet,
                  entity.position.z - entity.radius),
        glm::vec3(entity.position.x + entity.radius,
                  entity.position.y + (entity.height - entity.eyeFromFeet),
                  entity.position.z + entity.radius)
    };
}

bool Physics::IntersectsWorld(const AABB& aabb) const {
    const int minX = static_cast<int>(std::ceil(aabb.min.x - 0.5f + 0.0001f));
    const int minY = static_cast<int>(std::ceil(aabb.min.y - 0.5f + 0.0001f));
    const int minZ = static_cast<int>(std::ceil(aabb.min.z - 0.5f + 0.0001f));
    const int maxX = static_cast<int>(std::floor(aabb.max.x + 0.5f - 0.0001f));
    const int maxY = static_cast<int>(std::floor(aabb.max.y + 0.5f - 0.0001f));
    const int maxZ = static_cast<int>(std::floor(aabb.max.z + 0.5f - 0.0001f));
    for (int x = minX; x <= maxX; ++x)
    for (int y = minY; y <= maxY; ++y)
    for (int z = minZ; z <= maxZ; ++z) {
        const glm::ivec3 pos{x, y, z};
        if (!grid_.HasBlockAt(pos)) continue;
        const BlockData* block = registry_.Get(grid_.GetBlockID(pos));
        const float height = block ? block->layers.Height(grid_.GetBlockLayers(pos)) : 1.0f;
        if (BlockIntersectsAabb(pos, aabb, height)) return true;
    }
    return false;
}

bool Physics::TryStepUp(Entity& entity, int axis, float delta, float stepHeight) const {
    const AABB current = EntityAABB(entity);
    constexpr float kEps = 0.0001f;
    const int supportMinX = static_cast<int>(std::ceil(current.min.x - 0.5f + kEps));
    const int supportMaxX = static_cast<int>(std::floor(current.max.x + 0.5f - kEps));
    const int supportMinZ = static_cast<int>(std::ceil(current.min.z - 0.5f + kEps));
    const int supportMaxZ = static_cast<int>(std::floor(current.max.z + 0.5f - kEps));
    const int supportMinY = static_cast<int>(std::floor(current.min.y - kAxisStep + 0.5f)) - 1;
    const int supportMaxY = static_cast<int>(std::floor(current.min.y + 0.5f));
    float supportHeight = -(std::numeric_limits<float>::infinity)();
    for (int x = supportMinX; x <= supportMaxX; ++x)
    for (int y = supportMinY; y <= supportMaxY; ++y)
    for (int z = supportMinZ; z <= supportMaxZ; ++z) {
        const glm::ivec3 pos{x, y, z};
        if (!grid_.HasBlockAt(pos)) continue;
        const BlockData* block = registry_.Get(grid_.GetBlockID(pos));
        const float height = block ? block->layers.Height(grid_.GetBlockLayers(pos)) : 1.0f;
        const float top = static_cast<float>(y) - 0.5f + height;
        if (top <= current.min.y + kEps && top >= current.min.y - kAxisStep - kEps)
            supportHeight = std::max(supportHeight, top);
    }
    if (!std::isfinite(supportHeight)) return false;

    Entity candidate = entity;
    candidate.position[axis] += delta;
    const AABB bounds = EntityAABB(candidate);
    const int minX = static_cast<int>(std::ceil(bounds.min.x - 0.5f + 0.0001f));
    const int minY = static_cast<int>(std::ceil(bounds.min.y - 0.5f + 0.0001f));
    const int minZ = static_cast<int>(std::ceil(bounds.min.z - 0.5f + 0.0001f));
    const int maxX = static_cast<int>(std::floor(bounds.max.x + 0.5f - 0.0001f));
    const int maxY = static_cast<int>(std::floor(bounds.max.y + 0.5f - 0.0001f));
    const int maxZ = static_cast<int>(std::floor(bounds.max.z + 0.5f - 0.0001f));
    float rise = 0.0f;
    for (int x = minX; x <= maxX; ++x)
    for (int y = minY; y <= maxY; ++y)
    for (int z = minZ; z <= maxZ; ++z) {
        const glm::ivec3 pos{x, y, z};
        if (!grid_.HasBlockAt(pos)) continue;
        const BlockData* block = registry_.Get(grid_.GetBlockID(pos));
        const float height = block ? block->layers.Height(grid_.GetBlockLayers(pos)) : 1.0f;
        if (BlockIntersectsAabb(pos, bounds, height))
            rise = std::max(rise, static_cast<float>(y) - 0.5f + height - bounds.min.y);
    }
    if (rise <= 0.0f || bounds.min.y + rise - supportHeight > stepHeight + kEps) return false;

    Entity raised = entity;
    if (MoveEntityAxis(raised, 1, rise)) return false;
    raised.position[axis] += delta;
    if (IntersectsWorld(EntityAABB(raised))) return false;
    entity.position = raised.position;
    return true;
}

bool Physics::MoveEntityAxis(Entity& entity, int axis, float delta, float stepHeight) const {
    if (std::fabs(delta) < 0.00001f) {
        return false;
    }

    bool collided = false;
    const int steps = std::max(1, static_cast<int>(std::ceil(std::fabs(delta) / kAxisStep)));
    const float stepDelta = delta / static_cast<float>(steps);

    for (int i = 0; i < steps; ++i) {
        Entity candidate = entity;
        candidate.position[axis] += stepDelta;
        if (IntersectsWorld(EntityAABB(candidate))) {
            if (axis != 1 && stepHeight > 0.0f && TryStepUp(entity, axis, stepDelta, stepHeight))
                continue;
            collided = true;
            break;
        }
        entity.position = candidate.position;
    }

    return collided;
}

bool Physics::CanFitPosture(const Entity& entity, float newHeight, float newEyeFromFeet) const {
    Entity test = entity;
    const float feetY = entity.position.y - entity.eyeFromFeet;
    test.height = newHeight;
    test.eyeFromFeet = newEyeFromFeet;
    test.position.y = feetY + newEyeFromFeet;
    return !IntersectsWorld(EntityAABB(test));
}

void Physics::StepEntityEuler(Entity& entity,
                              float deltaSeconds,
                              const glm::vec3& desiredHorizontalVelocity,
                              bool jumpRequested,
                              bool crouchHeld,
                              bool crawlToggleThisFrame,
                              const PhysicsConstants& constants) {
    if (crawlToggleThisFrame) {
        entity.crawlActive = !entity.crawlActive;
    }

    PostureState desiredPosture = PostureState::STANDING;
    if (entity.crawlActive) {
        desiredPosture = PostureState::CRAWLING;
    } else if (crouchHeld) {
        desiredPosture = PostureState::CROUCHING;
    }

    auto ApplyPosture = [&](PostureState posture, float newHeight, float newEyeFromFeet) {
        const float feetY = entity.position.y - entity.eyeFromFeet;
        entity.posture = posture;
        entity.height = newHeight;
        entity.eyeFromFeet = newEyeFromFeet;
        entity.position.y = feetY + newEyeFromFeet;
    };

    if (desiredPosture != entity.posture) {
        float newH   = constants.standHeight;
        float newEye = constants.standEyeFromFeet;
        if (desiredPosture == PostureState::CROUCHING) {
            newH   = constants.crouchHeight;
            newEye = constants.crouchEyeFromFeet;
        } else if (desiredPosture == PostureState::CRAWLING) {
            newH   = constants.crawlHeight;
            newEye = constants.crawlEyeFromFeet;
        }

        const bool goingTaller = (newH > entity.height);
        if (!goingTaller || CanFitPosture(entity, newH, newEye)) {
            ApplyPosture(desiredPosture, newH, newEye);
        } else if (desiredPosture == PostureState::STANDING &&
                   entity.posture == PostureState::CRAWLING) {
            if (CanFitPosture(entity, constants.crouchHeight, constants.crouchEyeFromFeet)) {
                ApplyPosture(PostureState::CROUCHING,
                             constants.crouchHeight,
                             constants.crouchEyeFromFeet);
            }
        }
    }

    float slowdown = 0.0f;
    if (entity.posture == PostureState::CROUCHING) {
        slowdown = std::max(0.0f, constants.crouchSlowdown);
    } else if (entity.posture == PostureState::CRAWLING) {
        slowdown = std::max(0.0f, constants.proneSlowdown);
    }

    glm::vec2 desired2D(desiredHorizontalVelocity.x, desiredHorizontalVelocity.z);
    const float desiredSpeed = glm::length(desired2D);
    if (desiredSpeed > 0.0001f) {
        const float adjustedSpeed = std::max(0.0f, desiredSpeed - slowdown);
        desired2D = glm::normalize(desired2D) * adjustedSpeed;
    }
    glm::vec2 current2D(entity.velocity.x, entity.velocity.z);

    if (glm::length2(desired2D) > 0.0000001f) {
        const glm::vec2 diff    = desired2D - current2D;
        const float     diffLen = glm::length(diff);
        const float     step    = constants.acceleration * deltaSeconds;
        current2D += (step >= diffLen) ? diff : (glm::normalize(diff) * step);
    } else {
        const float speed = glm::length(current2D);
        float groundFriction = constants.groundFriction;
        if (entity.onGround) {
            const float feetY = entity.position.y - entity.eyeFromFeet;
            const int minX = static_cast<int>(std::floor(entity.position.x - entity.radius + 0.5f));
            const int maxX = static_cast<int>(std::floor(entity.position.x + entity.radius + 0.5f));
            const int minZ = static_cast<int>(std::floor(entity.position.z - entity.radius + 0.5f));
            const int maxZ = static_cast<int>(std::floor(entity.position.z + entity.radius + 0.5f));
            const int y = static_cast<int>(std::floor(feetY - 0.5f + 0.001f));
            float friction = 1.0f;
            bool found = false;
            for (int iy = y - 1; iy <= y + 1 && !found; ++iy)
            for (int iz = minZ; iz <= maxZ && !found; ++iz)
            for (int ix = minX; ix <= maxX && !found; ++ix) {
                const uint32_t belowID = grid_.GetBlockID({ix, iy, iz});
                if (belowID == 0) continue;
                if (const BlockData* below = registry_.Get(belowID)) {
                    friction = std::clamp(below->friction, 0.0f, 10.0f);
                    found = true;
                }
            }
            groundFriction *= friction;
        }
        const float dragRate =
            entity.fluidState == FluidState::SWIMMING || entity.fluidState == FluidState::WADING
                ? constants.waterDrag
                : (entity.onGround ? groundFriction : constants.airResistance);
        const float drag  = dragRate * deltaSeconds;
        if (speed <= drag) {
            current2D = glm::vec2(0.0f);
        } else {
            current2D -= glm::normalize(current2D) * drag;
        }
    }

    const float hSpeed = glm::length(current2D);
    const float horizontalLimit =
        entity.fluidState == FluidState::SWIMMING
            ? constants.maxVelocity * constants.swimmingSpeedMultiplier
            : constants.maxVelocity;
    if (hSpeed > horizontalLimit) {
        current2D *= (horizontalLimit / hSpeed);
    }

    entity.velocity.x = current2D.x;
    entity.velocity.z = current2D.y;

    if (entity.fluidState == FluidState::SWIMMING && jumpRequested) {
        entity.velocity.y = constants.swimmingUpSpeed;
        entity.onGround = false;
    } else if (entity.fluidState == FluidState::WADING && jumpRequested) {
        entity.velocity.y = constants.jumpSpeed * 0.35f;
        entity.onGround = false;
    } else if (entity.onGround && jumpRequested) {
        entity.velocity.y = constants.jumpSpeed;
        entity.onGround   = false;
    } else if (entity.onGround) {
        entity.velocity.y = -constants.gravity * deltaSeconds;
    } else if (entity.fluidState == FluidState::SWIMMING) {
        entity.velocity.y -= constants.gravity * constants.swimmingGravityScale * deltaSeconds;
        entity.velocity.y = std::clamp(entity.velocity.y, -3.0f, constants.swimmingUpSpeed);
    } else if (entity.fluidState == FluidState::WADING) {
        entity.velocity.y -= constants.gravity * 0.55f * deltaSeconds;
    } else {
        entity.velocity.y -= constants.gravity * deltaSeconds;
    }

    const float stepHeight = entity.onGround && entity.velocity.y <= 0.0f
        ? constants.stepHeight : 0.0f;
    MoveEntityAxis(entity, 0, entity.velocity.x * deltaSeconds, stepHeight);
    MoveEntityAxis(entity, 2, entity.velocity.z * deltaSeconds, stepHeight);

    const bool collidedY = MoveEntityAxis(entity, 1, entity.velocity.y * deltaSeconds);
    if (collidedY) {
        if (entity.velocity.y < 0.0f) {
            entity.onGround = true;
        }
        entity.velocity.y = 0.0f;
    } else {
        Entity probe     = entity;
        probe.position.y -= kGroundProbe;
        entity.onGround  = IntersectsWorld(EntityAABB(probe));
    }
}

void Physics::StepEntityFlying(Entity& entity, float deltaSeconds, const glm::vec3& desiredVelocity) {
    entity.velocity = desiredVelocity;
    entity.onGround = false;
    MoveEntityAxis(entity, 0, entity.velocity.x * deltaSeconds);
    MoveEntityAxis(entity, 2, entity.velocity.z * deltaSeconds);
    MoveEntityAxis(entity, 1, entity.velocity.y * deltaSeconds);
}

void Physics::StepBlockGravity(float deltaSeconds) {
    blockGravityAccumulator_ += deltaSeconds;

    constexpr size_t kMaxGravityChecksPerFrame = 64;
    size_t remaining = kMaxGravityChecksPerFrame;
    std::vector<std::pair<glm::ivec3, uint32_t>> gravityBlocks;
    gravityBlocks.reserve(std::min(kMaxGravityChecksPerFrame, grid_.GravityBlocks().size()));

    while (blockGravityAccumulator_ >= kBlockStepSeconds && remaining > 0 &&
           !grid_.GravityBlocks().empty()) {
        blockGravityAccumulator_ -= kBlockStepSeconds;

        gravityBlocks.clear();
        for (const glm::ivec3& pos : grid_.GravityBlocks()) {
            gravityBlocks.emplace_back(pos, grid_.GetBlockID(pos));
            if (gravityBlocks.size() == remaining) break;
        }
        remaining -= gravityBlocks.size();

        std::sort(gravityBlocks.begin(), gravityBlocks.end(),
                  [](const std::pair<glm::ivec3, uint32_t>& a,
                     const std::pair<glm::ivec3, uint32_t>& b) {
                      return a.first.y < b.first.y;
                  });

        for (const auto& block : gravityBlocks) {
            const glm::ivec3& pos = block.first;
            const uint32_t blockID = block.second;

            if (!grid_.HasBlockAt(pos)) {
                grid_.RestGravityBlock(pos);
                continue;
            }

            const glm::ivec3 below = pos + glm::ivec3(0, -1, 0);
            if (grid_.HasBlockAt(below)) {
                grid_.RestGravityBlock(pos);
                continue;
            }

            if (below.y < -16) {
                grid_.RemoveBlock(pos);
                continue;
            }

            const uint8_t rotation = grid_.GetBlockRotation(pos);
            const uint8_t layers = grid_.GetBlockLayers(pos);
            if (grid_.RemoveBlock(pos)) {
                fallingBlocks_.push_back({below, glm::vec3(pos), blockID, rotation, layers});
            }
        }
        if (grid_.GravityBlocks().empty())
            blockGravityAccumulator_ = std::fmod(blockGravityAccumulator_, kBlockStepSeconds);
    }
}

void Physics::StepBlockUpdates(float deltaSeconds,
                               const std::function<std::string(glm::ivec3)>& biomeAt) {
    constexpr size_t kMaxUpdatesPerFrame = 64;
    const float elapsed = std::max(0.0f, deltaSeconds);
    blockSimulationTime_ += elapsed;
    const size_t activeCount = grid_.UpdatingBlocks().size();
    if (blockUpdateGeneration_ != grid_.UpdatingBlocksGeneration()) {
        blockUpdateGeneration_ = grid_.UpdatingBlocksGeneration();
        blockUpdateCredits_ = 0.0;
        blockUpdateCursor_ = 0;
        blockUpdatesRemaining_ = 0;
    }
    if (activeCount == 0) {
        blockUpdateCredits_ = 0.0;
        blockUpdateCursor_ = 0;
        blockUpdatesRemaining_ = 0;
        return;
    }
    if (blockUpdatesRemaining_ == 0) {
        blockUpdatesRemaining_ = activeCount;
        blockUpdateRate_ = activeCount;
    }
    blockUpdateCredits_ = std::min<double>(
        kMaxUpdatesPerFrame, blockUpdateCredits_ +
            std::max(0.0f, deltaSeconds) * static_cast<double>(blockUpdateRate_));
    const size_t updates = std::min(blockUpdatesRemaining_, static_cast<size_t>(blockUpdateCredits_));
    blockUpdateCredits_ -= static_cast<double>(updates);
    blockUpdatesRemaining_ -= updates;
    if (blockUpdatesRemaining_ == 0) blockUpdateCredits_ = std::fmod(blockUpdateCredits_, 1.0);

    for (size_t i = 0; i < updates && !grid_.UpdatingBlocks().empty(); ++i) {
        blockUpdateCursor_ %= grid_.UpdatingBlocks().size();
        const glm::ivec3 pos = grid_.UpdatingBlocks()[blockUpdateCursor_++];
        const uint32_t blockID = grid_.GetBlockID(pos);
        const BlockData* block = registry_.Get(blockID);
        if (!block) continue;

        if (block->decay.enabled) {
            bool shouldDecay = false;

            const auto& directions = block->decay.directions;
            static constexpr glm::ivec3 kOffsets[] = {
                {0, 0, 1}, {0, 0, -1}, {-1, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, -1, 0}
            };
            const bool directional = std::any_of(directions.begin(), directions.end(),
                                                  [](bool enabled) { return enabled; });
            const auto distance = block->decay.distance.value_or(
                directional ? BlockDecayRule::DistanceRange{1, 1} : BlockDecayRule::DistanceRange{1, 2});
            const auto offsetPosition = [&](int64_t dx, int64_t dy, int64_t dz) -> std::optional<glm::ivec3> {
                const int64_t x = static_cast<int64_t>(pos.x) + dx;
                const int64_t y = static_cast<int64_t>(pos.y) + dy;
                const int64_t z = static_cast<int64_t>(pos.z) + dz;
                constexpr int64_t minCoord = (std::numeric_limits<int>::min)();
                constexpr int64_t maxCoord = (std::numeric_limits<int>::max)();
                if (x < minCoord || x > maxCoord || y < minCoord || y > maxCoord ||
                    z < minCoord || z > maxCoord) return std::nullopt;
                return glm::ivec3(static_cast<int>(x), static_cast<int>(y), static_cast<int>(z));
            };
            const auto matchesOffset = [&](int64_t dx, int64_t dy, int64_t dz) {
                const auto neighbor = offsetPosition(dx, dy, dz);
                if (!neighbor || !grid_.HasBlockAt(*neighbor)) return false;
                if (block->decay.requiredBlockName.empty() && block->decay.requiredGroup.empty())
                    return true;
                const BlockData* neighborBlock = registry_.Get(grid_.GetBlockID(*neighbor));
                if (!neighborBlock) return false;
                if (!block->decay.requiredBlockName.empty())
                    return neighborBlock->name == block->decay.requiredBlockName;
                return std::find(neighborBlock->groups.begin(), neighborBlock->groups.end(),
                                 block->decay.requiredGroup) != neighborBlock->groups.end();
            };
            if (directional) {
                for (size_t face = 0; face < directions.size() && !shouldDecay; ++face) {
                    if (!directions[face]) continue;
                    for (int64_t d = std::max(1, distance.min); d <= distance.max; ++d) {
                        const glm::ivec3& offset = kOffsets[face];
                        if (matchesOffset(offset.x * d, offset.y * d, offset.z * d)) {
                            shouldDecay = true;
                            break;
                        }
                    }
                }
            } else {
                bool foundSource = false;
                const int64_t radius = distance.max;
                for (int64_t dx = -radius; dx <= radius && !foundSource; ++dx)
                for (int64_t dy = -radius; dy <= radius && !foundSource; ++dy)
                for (int64_t dz = -radius; dz <= radius && !foundSource; ++dz) {
                    const int64_t separation = std::max({std::abs(dx), std::abs(dy), std::abs(dz)});
                    if (separation == 0 || separation < distance.min) continue;
                    foundSource = matchesOffset(dx, dy, dz);
                }
                shouldDecay = !foundSource;
            }
            if (shouldDecay) {
                for (size_t face = 0; face < block->decay.clearDirections.size(); ++face) {
                    if (!block->decay.clearDirections[face]) continue;
                    const glm::ivec3& offset = kOffsets[face];
                    const auto neighbor = offsetPosition(offset.x, offset.y, offset.z);
                    if (neighbor && grid_.HasBlockAt(*neighbor)) {
                        shouldDecay = false;
                        break;
                    }
                }
            }

            if (grid_.CheckDecayDelay(pos, block->decay.delay, shouldDecay)) {
                if (block->decay.replacementID && !registry_.Get(*block->decay.replacementID)) {
                    std::fprintf(stderr, "Invalid decay replacement for block %s.\n", block->name.c_str());
                    continue;
                }
                if (grid_.RemoveBlock(pos)) {
                    --blockUpdateCursor_;
                    const BlockData* replacement = block->decay.replacementID
                        ? registry_.Get(*block->decay.replacementID) : nullptr;
                    if (block->decay.replacementID &&
                        !grid_.AddBlock(pos.x, pos.y, pos.z, *block->decay.replacementID, 0,
                                        replacement ? replacement->layers.RandomPlacedLayers() : 0)) {
                        std::fprintf(stderr, "Failed to replace decayed block at (%d, %d, %d).\n",
                                     pos.x, pos.y, pos.z);
                    }
                }
                continue;
            }
        }

        if (!block->growth.enabled || !grid_.GrowthCheckDue(pos, blockSimulationTime_)) continue;
        const bool eligibleBiome = block->growth.biomes.empty() ||
            (biomeAt && [&] {
                const std::string biome = biomeAt(pos);
                return std::find(block->growth.biomes.begin(), block->growth.biomes.end(), biome) !=
                       block->growth.biomes.end();
            }());
        if (block->growth.enabled && eligibleBiome &&
            grid_.CheckGrowthInterval(pos, blockSimulationTime_, block->growth.intervalSeconds,
                                      block->growth.intervalMaxSeconds)) {
            if (block->layers.enabled && block->growth.replacementName.empty() &&
                !block->growth.replacementID) {
                const size_t countBeforeGrowth = grid_.UpdatingBlocks().size();
                grid_.IncrementBlockLayers(pos, blockID);
                if (grid_.UpdatingBlocks().size() < countBeforeGrowth) --blockUpdateCursor_;
            } else if (block->growth.replacementName == "OAK_TREE") {
                const BlockData* log = registry_.GetByName("OAK_LOG");
                const BlockData* leaves = registry_.GetByName("OAK_LEAVES");
                if (!log || !leaves ||
                    pos.x < (std::numeric_limits<int>::min)() + 2 ||
                    pos.x > (std::numeric_limits<int>::max)() - 2 ||
                    pos.y > (std::numeric_limits<int>::max)() - 6 ||
                    pos.z < (std::numeric_limits<int>::min)() + 2 ||
                    pos.z > (std::numeric_limits<int>::max)() - 2) {
                    std::fprintf(stderr, "Cannot grow OAK_TREE at (%d, %d, %d): missing tree blocks or invalid height.\n",
                                 pos.x, pos.y, pos.z);
                    continue;
                }

                std::vector<std::pair<glm::ivec3, uint32_t>> treeBlocks;
                treeBlocks.reserve(40);
                for (int y = 0; y < 4; ++y)
                    treeBlocks.push_back({pos + glm::ivec3(0, y, 0), log->blockID});
                const glm::ivec3 crown = pos + glm::ivec3(0, 4, 0);
                for (int dx = -2; dx <= 2; ++dx)
                for (int dz = -2; dz <= 2; ++dz)
                for (int dy = -1; dy <= 1; ++dy) {
                    if (std::abs(dx) + std::abs(dz) + std::abs(dy) > 4) continue;
                    const glm::ivec3 leafPos = crown + glm::ivec3(dx, dy, dz);
                    if (leafPos == pos || (leafPos.y <= pos.y + 3 && leafPos.x == pos.x && leafPos.z == pos.z))
                        continue;
                    treeBlocks.push_back({leafPos, leaves->blockID});
                }
                treeBlocks.push_back({crown + glm::ivec3(0, 2, 0), leaves->blockID});
                const bool obstructed = std::any_of(treeBlocks.begin(), treeBlocks.end(),
                    [&](const auto& entry) {
                        return entry.first != pos && grid_.HasBlockAt(entry.first);
                    });
                if (obstructed) continue;
                if (!grid_.RemoveBlock(pos)) continue;
                --blockUpdateCursor_;
                for (const auto& [treePos, treeID] : treeBlocks) {
                    if (!grid_.AddBlock(treePos.x, treePos.y, treePos.z, treeID)) {
                        std::fprintf(stderr, "Failed to place OAK_TREE block at (%d, %d, %d).\n",
                                     treePos.x, treePos.y, treePos.z);
                    }
                }
            } else if (block->growth.replacementID) {
                if (grid_.RemoveBlock(pos)) {
                    --blockUpdateCursor_;
                    const BlockData* replacement = registry_.Get(*block->growth.replacementID);
                    if (!grid_.AddBlock(pos.x, pos.y, pos.z, *block->growth.replacementID, 0,
                                        replacement ? replacement->layers.RandomPlacedLayers() : 0)) {
                        std::fprintf(stderr, "Failed to grow block %s at (%d, %d, %d).\n",
                                     block->name.c_str(), pos.x, pos.y, pos.z);
                    }
                }
            }
        }
    }
}

void Physics::UpdateFallingBlocks(float deltaSeconds) {
    const float kFallSpeed = constants_.fallingBlockFallSpeed;

    for (int i = static_cast<int>(fallingBlocks_.size()) - 1; i >= 0; --i) {
        FallingBlock& fb = fallingBlocks_[i];
        fb.pos.y -= kFallSpeed * deltaSeconds;

        if (fb.pos.y < -16.0f) {
            fallingBlocks_[i] = std::move(fallingBlocks_.back());
            fallingBlocks_.pop_back();
            continue;
        }

        const float targetY = static_cast<float>(fb.gridTarget.y);
        if (fb.pos.y > targetY) {
            continue;
        }

        const glm::ivec3 below = fb.gridTarget + glm::ivec3(0, -1, 0);
        if (!grid_.HasBlockAt(below) && !grid_.HasBlockAt(fb.gridTarget)) {
            fb.gridTarget = below;
            continue;
        }

        glm::ivec3 landPos = fb.gridTarget;
        for (int tries = 0; tries < 4 && grid_.HasBlockAt(landPos); ++tries) {
            landPos.y += 1;
        }
        if (!grid_.HasBlockAt(landPos)) {
            if (!grid_.AddBlock(landPos.x, landPos.y, landPos.z, fb.blockID, fb.rotation, fb.layers))
                std::fprintf(stderr, "Failed to land block at (%d, %d, %d).\n", landPos.x, landPos.y, landPos.z);
        }
        fallingBlocks_[i] = std::move(fallingBlocks_.back());
        fallingBlocks_.pop_back();
    }
}

bool Physics::CanPlaceBlockAt(const Entity& entity,
                              const Camera& camera,
                              const glm::ivec3& placePos) const {
    const AABB entityAabb = EntityAABB(entity);

    if (BlockIntersectsAabb(placePos, entityAabb)) {
        return false;
    }

    if (IntersectsWorld(entityAabb)) {
        glm::vec3 toPlace = glm::vec3(placePos) - entity.position;
        if (glm::length2(toPlace) > 0.0000001f) {
            toPlace = glm::normalize(toPlace);
            const glm::vec3 forward = glm::normalize(camera.Forward());
            if (glm::dot(forward, toPlace) < 0.0f) {
                return false;
            }
        }
    }

    return true;
}

bool Physics::ForceEntityUpIfInsideBlock(Entity& entity) const {
    if (!IntersectsWorld(EntityAABB(entity))) {
        return false;
    }

    constexpr float kPushStep = 0.05f;
    constexpr int kMaxPushSteps = 200;
    for (int i = 0; i < kMaxPushSteps && IntersectsWorld(EntityAABB(entity)); ++i) {
        entity.position.y += kPushStep;
    }

    if (entity.velocity.y < 0.0f) {
        entity.velocity.y = 0.0f;
    }
    entity.onGround = false;
    return true;
}

void Physics::teleportTo(Entity& entity, const glm::vec3& newPosition, Camera* camera) const {
    entity.teleportTo(newPosition);
    if (camera != nullptr) {
        camera->position = entity.position;
    }
}
