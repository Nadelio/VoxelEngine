#include "BlockLighting.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

#include <glm/gtc/matrix_transform.hpp>

namespace {
constexpr LightId kEmitterIdBit = LightId{1} << 63;
constexpr std::size_t kEmitterShadowBudget = 16;
constexpr double kTau = 6.2831853071795864769;

glm::mat4 PlacedModel(const glm::ivec3& pos, uint8_t rotation, BlockModel model) {
    glm::mat4 result = glm::translate(glm::mat4(1.0f), glm::vec3(pos));
    if (model != BlockModel::Cube) return result;
    switch (rotation) {
    case 1: return glm::rotate(result, glm::radians(180.0f), glm::vec3(1, 0, 0));
    case 2: return glm::rotate(result, glm::radians(-90.0f), glm::vec3(0, 0, 1));
    case 3: return glm::rotate(result, glm::radians(90.0f), glm::vec3(0, 0, 1));
    case 4: return glm::rotate(result, glm::radians(90.0f), glm::vec3(1, 0, 0));
    case 5: return glm::rotate(result, glm::radians(-90.0f), glm::vec3(1, 0, 0));
    default: return result;
    }
}
}

std::size_t BlockLighting::PositionHash::operator()(const glm::ivec3& pos) const noexcept {
    return static_cast<std::size_t>(pos.x) * 2654435761u ^
           static_cast<std::size_t>(pos.y) * 805459861u ^
           static_cast<std::size_t>(pos.z) * 3674653429u;
}

void BlockLighting::Clear() {
    emitters_.Clear();
    placed_.clear();
    moving_.clear();
    held_.reset();
    grid_ = nullptr;
    registry_ = nullptr;
    initialized_ = false;
    time_ = 0.0;
}

PointLight BlockLighting::MakeLight(const Emitter& emitter) const {
    const BlockLightEmission& def = emitter.definition;
    float blend = 0.5f;
    if (def.flickerPeriod) {
        const double phase = std::fmod(time_, static_cast<double>(*def.flickerPeriod)) /
                             static_cast<double>(*def.flickerPeriod) * kTau +
                             static_cast<double>(emitter.id % 997) * 2.399963;
        blend = static_cast<float>(0.5 + 0.5 * std::sin(phase));
    }
    PointLight light;
    light.position = glm::vec3(emitter.model * glm::vec4(def.position, 1.0f));
    light.color = def.color;
    light.intensity = glm::mix(def.intensity.x, def.intensity.y, blend);
    light.range = glm::clamp(glm::mix(def.range.x, def.range.y, blend), def.range.x, def.range.y);
    light.shadowRange = def.range.y;
    return light;
}

void BlockLighting::Replace(std::optional<Emitter>& emitter, const BlockRegistry& registry,
                            const std::optional<MovingBlock>& block) {
    const BlockData* data = block ? registry.Get(block->blockID) : nullptr;
    if (!data || !data->emitsLight) {
        if (emitter) emitters_.Remove(emitter->id);
        emitter.reset();
        return;
    }
    if (!emitter || emitter->blockID != block->blockID) {
        if (emitter) emitters_.Remove(emitter->id);
        Emitter next;
        next.blockID = block->blockID;
        next.definition = *data->emitsLight;
        next.model = block->model;
        next.id = emitters_.Add(MakeLight(next));
        emitter = next;
    } else {
        emitter->model = block->model;
    }
    emitters_.Update(emitter->id, MakeLight(*emitter));
}

void BlockLighting::UpdatePlaced(const Grid& grid, const BlockRegistry& registry) {
    std::vector<glm::ivec3> changes;
    const bool full = !initialized_ || !grid.ChangesSince(gridRevision_, changes);
    if (full) {
        for (auto it = placed_.begin(); it != placed_.end();) {
            const BlockData* data = grid.HasBlockAt(it->first) ? registry.Get(grid.GetBlockID(it->first)) : nullptr;
            if (!data || !data->emitsLight) {
                emitters_.Remove(it->second.id);
                it = placed_.erase(it);
            } else {
                ++it;
            }
        }
        grid.VisitBlocks([&](const glm::ivec3& pos, uint32_t id) {
            const BlockData* data = registry.Get(id);
            if (data && data->emitsLight) changes.push_back(pos);
        });
    }
    for (const glm::ivec3& pos : changes) {
        auto found = placed_.find(pos);
        std::optional<Emitter> emitter;
        if (found != placed_.end()) {
            emitter = found->second;
            placed_.erase(found);
        }
        const uint32_t id = grid.GetBlockID(pos);
        const BlockData* data = grid.HasBlockAt(pos) ? registry.Get(id) : nullptr;
        std::optional<MovingBlock> block;
        if (data) block = MovingBlock{id, PlacedModel(pos, grid.GetBlockRotation(pos), data->model)};
        Replace(emitter, registry, block);
        if (emitter) placed_.emplace(pos, *emitter);
    }
    gridRevision_ = grid.Revision();
}

void BlockLighting::UpdateMoving(const BlockRegistry& registry, const std::vector<MovingBlock>& moving,
                                 const std::optional<MovingBlock>& held) {
    for (std::size_t i = moving.size(); i < moving_.size(); ++i)
        Replace(moving_[i], registry, std::nullopt);
    moving_.resize(moving.size());
    for (std::size_t i = 0; i < moving.size(); ++i)
        Replace(moving_[i], registry, moving[i]);
    Replace(held_, registry, held);
}

void BlockLighting::Update(const Grid& grid, const BlockRegistry& registry,
                           const std::vector<MovingBlock>& moving,
                           const std::optional<MovingBlock>& held, double dt) {
    if (!std::isfinite(dt) || dt < 0.0) throw std::invalid_argument("Invalid block light elapsed time.");
    if (grid_ != &grid || registry_ != &registry || registryRevision_ != registry.Revision()) {
        Clear();
        grid_ = &grid;
        registry_ = &registry;
        registryRevision_ = registry.Revision();
    }
    time_ += dt;
    UpdatePlaced(grid, registry);
    UpdateMoving(registry, moving, held);
    for (auto& [pos, emitter] : placed_) {
        const BlockData* data = registry.Get(emitter.blockID);
        if (!data) throw std::runtime_error("Placed emitter is no longer registered.");
        emitter.model = PlacedModel(pos, grid.GetBlockRotation(pos), data->model) *
                        grid.AnimationRootTransform(pos);
        emitters_.Update(emitter.id, MakeLight(emitter));
    }
    initialized_ = true;
}

LightingFrame BlockLighting::BuildFrame(const LightingScene& manual, const glm::vec3& viewPosition) const {
    LightingFrame result = manual.BuildFrame(viewPosition);
    LightingFrame generated = emitters_.BuildFrame(viewPosition);
    std::sort(generated.points.begin(), generated.points.end(), [&](const LightEntry& a, const LightEntry& b) {
        const double da = glm::length(glm::dvec3(a.light.position) - glm::dvec3(viewPosition));
        const double db = glm::length(glm::dvec3(b.light.position) - glm::dvec3(viewPosition));
        return da != db ? da < db : a.id < b.id;
    });
    for (std::size_t i = 0; i < generated.points.size(); ++i) {
        LightEntry& entry = generated.points[i];
        entry.id |= kEmitterIdBit;
        entry.light.castsShadows = i < kEmitterShadowBudget;
        result.points.push_back(entry);
    }
    return result;
}
