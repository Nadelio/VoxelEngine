#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include "BlockModelVertex.hpp"

struct BlockAnimationModel {
    struct Node {
        int parent = -1;
        glm::vec3 translation{0.0f};
        glm::quat rotation{1.0f, 0.0f, 0.0f, 0.0f};
        glm::vec3 scale{1.0f};
        glm::mat4 matrix{1.0f};
        bool usesMatrix = false;
        bool inScene = false;
    };
    struct Skin {
        std::vector<int> joints;
        std::vector<glm::mat4> inverseBind;
    };
    struct Vertex {
        glm::vec3 position{};
        glm::vec3 normal{};
        glm::vec2 uv{};
        int node = -1;
        int skin = -1;
        glm::ivec4 joints{0};
        glm::vec4 weights{0.0f};
    };
    enum class Path { Translation, Rotation, Scale };
    enum class Interpolation { Linear, Step, CubicSpline };
    struct Channel {
        int node = -1;
        Path path = Path::Translation;
        Interpolation interpolation = Interpolation::Linear;
        std::vector<float> times;
        std::vector<glm::vec4> values;
    };
    struct Clip {
        float duration = 0.0f;
        std::vector<Channel> channels;
    };
    std::vector<Node> nodes;
    std::vector<Skin> skins;
    std::vector<Vertex> vertices;
    std::unordered_map<std::string, Clip> clips;
};

struct BlockAnimationSettings {
    struct State {
        std::string clip;
        bool loop = true;
    };
    std::unordered_map<std::string, State> states;
    std::unordered_map<std::string, std::unordered_map<std::string, std::string>> transitions;
};

class BlockAnimationPlayer {
public:
    void Reset(std::shared_ptr<const BlockAnimationModel> model, const BlockAnimationSettings& settings,
               bool startIdle);
    bool SetState(const std::string& state);
    bool Advance(float seconds);
    bool Active() const { return model_ && !clip_.empty(); }
    bool Finished() const;
    bool IsPlayingState(const std::string& state) const;
    const std::string& State() const { return state_; }
    const std::vector<BlockModelVertex>& Vertices() const { return vertices_; }
    glm::mat4 NodeDelta(int node) const;

private:
    void Evaluate();
    void Begin(const std::string& state, bool transition);
    std::shared_ptr<const BlockAnimationModel> model_;
    BlockAnimationSettings settings_;
    std::string state_;
    std::string pending_;
    std::string clip_;
    float time_ = 0.0f;
    bool transition_ = false;
    std::vector<BlockModelVertex> vertices_;
    std::vector<glm::mat4> nodeTransforms_;
    std::vector<glm::mat4> restTransforms_;
};
