#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include <SDL3/SDL.h>
#include <SDL3/SDL_opengl.h>

class AtlasTexture {
public:
    AtlasTexture() = default;
    ~AtlasTexture();

    AtlasTexture(const AtlasTexture&) = delete;
    AtlasTexture& operator=(const AtlasTexture&) = delete;

    bool LoadFromFile(const std::string& atlasPath);
    bool LoadMetadata(const std::string& atlasPath);
    void Bind(GLenum textureUnit = GL_TEXTURE0) const;

    int    Width()     const { return width_;   }
    int    Height()    const { return height_;  }
    GLuint TextureID() const { return texture_; }
    std::uint64_t Revision() const { return revision_; }

    // Returns UVs in order: bl, br, tr, tl.
    std::array<float, 8> TileUV32(int tileX, int tileY) const;
    bool TileHasTransparency(int tileX, int tileY) const;
    bool TileHasPartialAlpha(int tileX, int tileY) const;
    bool HasTransparency() const { return (imageAlpha_ & 1) != 0; }
    bool HasPartialAlpha() const { return (imageAlpha_ & 2) != 0; }

private:
    void ReadMetadata(const unsigned char* pixels);
    GLuint texture_ = 0;
    int width_ = 0;
    int height_ = 0;
    std::uint64_t revision_ = 0;
    std::vector<unsigned char> tileAlpha_;
    unsigned char imageAlpha_ = 0;
};
