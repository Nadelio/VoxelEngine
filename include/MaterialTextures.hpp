#pragma once

#include <array>
#include <memory>
#include <stdexcept>
#include <string>

#include "AtlasTexture.hpp"
#include "Shader.hpp"

struct MaterialTextures {
    std::array<std::string, 3> files;
    std::array<std::shared_ptr<AtlasTexture>, 3> textures;

    void Bind(const Shader& shader, const AtlasTexture& base) const {
        static constexpr const char* samplers[] = {
            "uEmissionTexture", "uMetallicTexture", "uRoughnessTexture"
        };
        static constexpr const char* enabled[] = {
            "uHasEmissionTexture", "uHasMetallicTexture", "uHasRoughnessTexture"
        };
        for (std::size_t i = 0; i < files.size(); ++i) {
            shader.SetInt(samplers[i], static_cast<int>(8 + i));
            shader.SetInt(enabled[i], files[i].empty() ? 0 : 1);
            if (files[i].empty()) continue;
            if (!textures[i]) throw std::logic_error("Material texture was not initialized: " + files[i]);
            AtlasTexture& texture = *textures[i];
            if (texture.Width() == 0 && !texture.LoadMetadata(files[i]))
                throw std::runtime_error("Could not load material texture: " + files[i]);
            if (base.Width() <= 0 || base.Height() <= 0 ||
                texture.Width() != base.Width() || texture.Height() != base.Height())
                throw std::runtime_error("Material texture dimensions must match its color atlas: " + files[i]);
            if (texture.TextureID() == 0 && !texture.LoadFromFile(files[i]))
                throw std::runtime_error("Could not upload material texture: " + files[i]);
            if (texture.Width() != base.Width() || texture.Height() != base.Height())
                throw std::runtime_error("Material texture dimensions changed during loading: " + files[i]);
        }
        for (std::size_t i = 0; i < files.size(); ++i)
            if (!files[i].empty()) textures[i]->Bind(static_cast<GLenum>(GL_TEXTURE8 + i));
        base.Bind(GL_TEXTURE0);
    }

    static void Disable(const Shader& shader) {
        shader.SetInt("uEmissionTexture", 8);
        shader.SetInt("uMetallicTexture", 9);
        shader.SetInt("uRoughnessTexture", 10);
        shader.SetInt("uHasEmissionTexture", 0);
        shader.SetInt("uHasMetallicTexture", 0);
        shader.SetInt("uHasRoughnessTexture", 0);
    }
};
