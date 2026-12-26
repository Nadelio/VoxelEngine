#include "Lighting.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace {
bool Finite(const glm::vec3& value) {
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}

bool Color(const glm::vec3& value) {
    return Finite(value) && value.x >= 0 && value.y >= 0 && value.z >= 0;
}

void Validate(const PointLight& light) {
    if (!Finite(light.position) || !Color(light.color) ||
        !std::isfinite(light.intensity) || light.intensity < 0 ||
        !std::isfinite(light.range) || light.range < 0.001f ||
        !std::isfinite(light.shadowRange) || light.shadowRange < 0 ||
        (light.shadowRange > 0 && light.shadowRange < light.range)) {
        throw std::invalid_argument("Point lights require finite position, nonnegative RGB/intensity and range >= 0.001.");
    }
}
}

LightId LightingScene::Add(const PointLight& light) {
    Validate(light);
    if (nextId_ == (LightId{1} << 63))
        throw std::overflow_error("Light IDs exhausted.");
    const LightId id = nextId_;
    lights_.push_back({id, light});
    indices_.emplace(id, lights_.size() - 1);
    ++nextId_;
    return id;
}

void LightingScene::Update(LightId id, const PointLight& light) {
    Validate(light);
    const auto found = indices_.find(id);
    if (found == indices_.end()) throw std::out_of_range("Cannot update unknown light ID.");
    lights_[found->second].light = light;
}

void LightingScene::Remove(LightId id) {
    const auto found = indices_.find(id);
    if (found == indices_.end()) throw std::out_of_range("Cannot remove unknown light ID.");
    const std::size_t index = found->second;
    indices_.erase(found);
    lights_.erase(lights_.begin() + static_cast<std::ptrdiff_t>(index));
    for (std::size_t i = index; i < lights_.size(); ++i) indices_[lights_[i].id] = i;
}

const PointLight& LightingScene::Get(LightId id) const {
    const auto found = indices_.find(id);
    if (found == indices_.end()) throw std::out_of_range("Unknown light ID.");
    return lights_[found->second].light;
}

void LightingScene::Clear() {
    lights_.clear();
    indices_.clear();
}

void LightingScene::SetEnvironment(const LightEnvironment& environment) {
    const double length = glm::length(glm::dvec3(environment.sunDirection));
    if (!Finite(environment.sunDirection) || length <= 0 ||
        !Color(environment.sunColor) || !Color(environment.ambientColor))
        throw std::invalid_argument("Lighting environment requires a nonzero finite sun direction and nonnegative finite colors.");
    environment_ = environment;
    environment_.sunDirection = glm::vec3(glm::dvec3(environment.sunDirection) / length);
}

LightingFrame LightingScene::BuildFrame(const glm::vec3& viewPosition) const {
    if (!Finite(viewPosition)) throw std::invalid_argument("Light selection requires a finite view position.");
    std::vector<const LightEntry*> active;
    for (const auto& entry : lights_) {
        if (entry.light.enabled && entry.light.intensity > 0 &&
            glm::any(glm::greaterThan(entry.light.color, glm::vec3(0))))
            active.push_back(&entry);
    }
    const auto distanceToVolume = [&viewPosition](const LightEntry* entry) {
        return std::max(0.0, glm::length(glm::dvec3(entry->light.position) -
            glm::dvec3(viewPosition)) - entry->light.range);
    };
    std::sort(active.begin(), active.end(), [&](const LightEntry* a, const LightEntry* b) {
        const double da = distanceToVolume(a), db = distanceToVolume(b);
        return da != db ? da < db : a->id < b->id;
    });
    LightingFrame frame;
    frame.environment = environment_;
    frame.viewPosition = viewPosition;
    frame.points.reserve(active.size());
    for (const LightEntry* entry : active) frame.points.push_back(*entry);
    return frame;
}
