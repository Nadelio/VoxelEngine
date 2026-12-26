#version 400 core
in vec2 vUV;
in vec2 vTileOrigin;
in vec4 vShadowCoord;
in vec3 vWorldPos;
in vec3 vNormal;
out vec4 FragColor;

uniform sampler2D uAtlas;
uniform sampler2D uShadowMap;
uniform mat4 uLightSpaceMatrix;
uniform vec2 uTileSize;
uniform int uNativeUV;
#include "lighting.glsl"
#include "sun_shadow.glsl"
#include "material.glsl"

void main() {
    ivec2 textureDimensions = textureSize(uAtlas, 0);
    vec3 lightPos = TextureTexelPosition(vWorldPos, vUV, textureDimensions);
    vec2 tileUV = uNativeUV != 0 ? vUV : mod(vUV - vTileOrigin, uTileSize) + vTileOrigin;
    vec4 color = texture(uAtlas, tileUV);
    if(color.a < 0.1) {
        discard;
    }

    vec3 normal = normalize(vNormal);
    float shadow = SampleShadow(lightPos, normal);
    float sunVisibility = mix(1.0, 0.0, shadow);
    vec3 lit = EvaluateLighting(lightPos, normal, sunVisibility, vUV, textureDimensions);
    color.rgb = ApplyMaterial(color.rgb, tileUV, lightPos, normal, lit, sunVisibility);
    FragColor = color;
}
