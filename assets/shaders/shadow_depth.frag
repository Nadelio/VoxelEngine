#version 330 core

in vec2 vUV;
in vec2 vTileOrigin;
uniform sampler2D uAtlas;
uniform vec2 uTileSize;
uniform bool uUseAtlas;
uniform int uNativeUV;

void main() {
    vec2 uv = uNativeUV != 0 ? vUV : mod(vUV - vTileOrigin, uTileSize) + vTileOrigin;
    if (uUseAtlas && texture(uAtlas, uv).a < 0.1)
        discard;
}