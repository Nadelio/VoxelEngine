#pragma once

#include <cstdint>
#include <unordered_map>
#include <vector>

#include <glm/glm.hpp>

using LightId = std::uint64_t;

struct PointLight {
    glm::vec3 position{0.0f};
    glm::vec3 color{1.0f};
    float intensity = 1.0f;
    float range = 12.0f;
    float shadowRange = 0.0f;
    bool enabled = true;
    bool castsShadows = true;
};

struct LightEnvironment {
    glm::vec3 sunDirection{glm::normalize(glm::vec3(0.45f, 1.0f, 0.30f))};
    glm::vec3 sunColor{0.95f, 0.93f, 0.90f};
    glm::vec3 ambientColor{0.36f, 0.39f, 0.44f};
};

struct LightEntry {
    LightId id;
    PointLight light;
};

struct LightingFrame {
    LightEnvironment environment;
    std::vector<LightEntry> points;
    glm::vec3 viewPosition{0.0f};
};

class LightingScene {
public:
    LightId Add(const PointLight& light);
    void Update(LightId id, const PointLight& light);
    void Remove(LightId id);
    const PointLight& Get(LightId id) const;
    const std::vector<LightEntry>& Lights() const { return lights_; }
    void Clear();

    void SetEnvironment(const LightEnvironment& environment);
    const LightEnvironment& Environment() const { return environment_; }
    LightingFrame BuildFrame(const glm::vec3& viewPosition) const;

private:
    std::vector<LightEntry> lights_;
    std::unordered_map<LightId, std::size_t> indices_;
    LightEnvironment environment_;
    LightId nextId_ = 1;
};
