#version 330 core

in vec2 vUV;
in vec2 vTileOrigin;
uniform sampler2D uAtlas;
uniform vec2 uTileSize;
uniform bool uUseAtlas;

void main() {
    if (uUseAtlas && texture(uAtlas, mod(vUV - vTileOrigin, uTileSize) + vTileOrigin).a < 0.1)
        discard;
}