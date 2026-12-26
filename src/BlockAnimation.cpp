#include "BlockAnimation.hpp"
#include "BlockRegistry.hpp"

#include <algorithm>
#include <cmath>
#include <functional>
#include <stdexcept>

#include <glm/gtc/matrix_transform.hpp>

namespace {
glm::vec4 Sample(const BlockAnimationModel::Channel& channel, float time) {
    const auto& times = channel.times;
    const auto& values = channel.values;
    const bool cubic = channel.interpolation == BlockAnimationModel::Interpolation::CubicSpline;
    const auto valueAt = [&](std::size_t index) { return values[cubic ? index * 3 + 1 : index]; };
    if (time <= times.front()) return valueAt(0);
    if (time >= times.back()) return valueAt(times.size() - 1);
    const std::size_t next = static_cast<std::size_t>(
        std::upper_bound(times.begin(), times.end(), time) - times.begin());
    const std::size_t previous = next - 1;
    const float duration = times[next] - times[previous];
    const float t = (time - times[previous]) / duration;
    if (channel.interpolation == BlockAnimationModel::Interpolation::Step) return valueAt(previous);
    if (cubic) {
        const float t2 = t * t, t3 = t2 * t;
        return (2 * t3 - 3 * t2 + 1) * valueAt(previous) +
               (t3 - 2 * t2 + t) * duration * values[previous * 3 + 2] +
               (-2 * t3 + 3 * t2) * valueAt(next) +
               (t3 - t2) * duration * values[next * 3];
    }
    if (channel.path == BlockAnimationModel::Path::Rotation) {
        const glm::vec4 a = valueAt(previous), b = valueAt(next);
        const glm::quat q = glm::normalize(glm::slerp(glm::normalize(glm::quat(a.w, a.x, a.y, a.z)),
                                                     glm::normalize(glm::quat(b.w, b.x, b.y, b.z)), t));
        return {q.x, q.y, q.z, q.w};
    }
    return glm::mix(valueAt(previous), valueAt(next), t);
}
}

void BlockAnimationPlayer::Reset(std::shared_ptr<const BlockAnimationModel> model,
                                const BlockAnimationSettings& settings, bool startIdle) {
    model_ = std::move(model);
    settings_ = settings;
    state_.clear();
    pending_.clear();
    clip_.clear();
    time_ = 0.0f;
    transition_ = false;
    vertices_.clear();
    nodeTransforms_.clear();
    restTransforms_.clear();
    if (model_) {
        Evaluate();
        restTransforms_ = nodeTransforms_;
    }
    if (startIdle && settings_.states.count("idle")) SetState("idle");
}

glm::mat4 BlockAnimationPlayer::NodeDelta(int node) const {
    if (!model_) return glm::mat4(1.0f);
    if (node < 0 || static_cast<std::size_t>(node) >= restTransforms_.size())
        throw std::invalid_argument("Invalid block animation root node.");
    const glm::mat4& rest = restTransforms_[static_cast<std::size_t>(node)];
    const float determinant = glm::determinant(rest);
    if (!std::isfinite(determinant) || std::abs(determinant) < 1e-12f)
        throw std::runtime_error("Block animation root has a non-invertible rest transform.");
    return nodeTransforms_[static_cast<std::size_t>(node)] * glm::inverse(rest);
}

void BlockAnimationPlayer::Begin(const std::string& state, bool transition) {
    transition_ = transition;
    time_ = 0.0f;
    if (transition) {
        clip_ = settings_.transitions.at(state_).at(state);
        pending_ = state;
    } else {
        state_ = state;
        pending_.clear();
        clip_ = settings_.states.at(state).clip;
    }
    Evaluate();
}

bool BlockAnimationPlayer::SetState(const std::string& state) {
    if (!model_ || settings_.states.find(state) == settings_.states.end()) return false;
    if (IsPlayingState(state)) return true;
    const auto from = settings_.transitions.find(state_);
    if (!transition_ && from != settings_.transitions.end() && from->second.count(state)) {
        Begin(state, true);
    } else {
        Begin(state, false);
    }
    return true;
}

bool BlockAnimationPlayer::IsPlayingState(const std::string& state) const {
    return Active() && (transition_ ? pending_ : state_) == state && !Finished();
}

bool BlockAnimationPlayer::Finished() const {
    if (!Active() || transition_) return false;
    const auto& setting = settings_.states.at(state_);
    return !setting.loop && time_ >= model_->clips.at(clip_).duration;
}

bool BlockAnimationPlayer::Advance(float seconds) {
    if (!std::isfinite(seconds) || seconds < 0.0f)
        throw std::invalid_argument("Invalid block animation elapsed time.");
    if (!Active() || seconds == 0.0f || Finished()) return false;
    const auto* clip = &model_->clips.at(clip_);
    time_ += seconds;
    if (transition_ && time_ >= clip->duration) {
        const float remaining = time_ - clip->duration;
        const std::string destination = pending_;
        Begin(destination, false);
        time_ = remaining;
        clip = &model_->clips.at(clip_);
    }
    const bool loop = !transition_ && settings_.states.at(state_).loop;
    if (loop && clip->duration > 0.0f) time_ = std::fmod(time_, clip->duration);
    else time_ = std::min(time_, clip->duration);
    Evaluate();
    return true;
}

void BlockAnimationPlayer::Evaluate() {
    if (!model_) return;
    struct Transform {
        glm::vec3 translation;
        glm::quat rotation;
        glm::vec3 scale;
    };
    std::vector<Transform> transforms;
    transforms.reserve(model_->nodes.size());
    for (const auto& node : model_->nodes)
        transforms.push_back({node.translation, node.rotation, node.scale});
    if (Active()) for (const auto& channel : model_->clips.at(clip_).channels) {
        const glm::vec4 value = Sample(channel, time_);
        auto& transform = transforms[static_cast<std::size_t>(channel.node)];
        switch (channel.path) {
        case BlockAnimationModel::Path::Translation: transform.translation = glm::vec3(value); break;
        case BlockAnimationModel::Path::Scale: transform.scale = glm::vec3(value); break;
        case BlockAnimationModel::Path::Rotation: {
            const glm::quat rotation(value.w, value.x, value.y, value.z);
            const float length = glm::length(rotation);
            if (!std::isfinite(length) || length < 1e-8f)
                throw std::runtime_error("Block animation produced an invalid rotation.");
            transform.rotation = rotation / length;
            break;
        }
        }
    }
    std::vector<glm::mat4> global(model_->nodes.size(), glm::mat4(1.0f));
    std::vector<bool> computed(model_->nodes.size(), false);
    const std::function<void(std::size_t)> build = [&](std::size_t i) {
        if (computed[i]) return;
        const auto& node = model_->nodes[i];
        const auto& transform = transforms[i];
        const glm::mat4 local = node.usesMatrix ? node.matrix :
            glm::translate(glm::mat4(1.0f), transform.translation) * glm::mat4_cast(transform.rotation) *
            glm::scale(glm::mat4(1.0f), transform.scale);
        if (node.parent >= 0) {
            build(static_cast<std::size_t>(node.parent));
            global[i] = global[static_cast<std::size_t>(node.parent)] * local;
        } else {
            global[i] = local;
        }
        computed[i] = true;
    };
    for (std::size_t i = 0; i < model_->nodes.size(); ++i)
        if (model_->nodes[i].inScene) build(i);
    nodeTransforms_ = global;
    vertices_.resize(model_->vertices.size());
    for (std::size_t i = 0; i < model_->vertices.size(); ++i) {
        const auto& source = model_->vertices[i];
        glm::mat4 matrix(1.0f);
        if (source.skin >= 0) {
            matrix = glm::mat4(0.0f);
            const auto& skin = model_->skins[static_cast<std::size_t>(source.skin)];
            for (int j = 0; j < 4; ++j) {
                if (source.weights[j] == 0.0f) continue;
                const std::size_t index = static_cast<std::size_t>(source.joints[j]);
                matrix += source.weights[j] * global[static_cast<std::size_t>(skin.joints[index])] *
                          skin.inverseBind[index];
            }
        } else if (source.node >= 0) {
            matrix = global[static_cast<std::size_t>(source.node)];
        }
        const glm::mat3 linear(matrix);
        const float determinant = glm::determinant(linear);
        const glm::vec3 transformed = (std::abs(determinant) > 1e-12f
            ? glm::transpose(glm::inverse(linear)) : linear) * source.normal;
        const float length = glm::length(transformed);
        vertices_[i] = {glm::vec3(matrix * glm::vec4(source.position, 1.0f)),
                        length > 1e-8f ? transformed / length : source.normal, source.uv};
    }
}
