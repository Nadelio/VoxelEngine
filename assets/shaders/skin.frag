#version 400 core
in vec2 vUV;
in vec4 vShadowCoord;
in vec3 vWorldPos;
out vec4 FragColor;

uniform sampler2D uSkin;
uniform sampler2D uShadowMap;
uniform mat4 uLightSpaceMatrix;
uniform int uReceiveShadows;
#include "lighting.glsl"
#include "material.glsl"

float SampleShadow(vec3 worldPos, vec3 normal) {
    if(dot(normal, normalize(uSunDirection)) <= 0.0001) return 0.0;
    vec3 qPos = floor(worldPos * SHADOW_TEXELS_PER_UNIT) / SHADOW_TEXELS_PER_UNIT;
    qPos = ProjectToReceiverPlane(qPos, worldPos, normal);

    vec4 shadowCoord = uLightSpaceMatrix * vec4(qPos, 1.0);
    vec3 projCoords = shadowCoord.xyz / max(shadowCoord.w, 0.0001);
    projCoords = projCoords * 0.5 + 0.5;

    if(projCoords.z > 1.0 || projCoords.x < 0.0 || projCoords.x > 1.0 || projCoords.y < 0.0 || projCoords.y > 1.0) {
        return 0.0;
    }

    const float bias = 0.00015;
    vec2 size = vec2(textureSize(uShadowMap, 0));
    vec2 uv = (floor(projCoords.xy * size) + 0.5) / size;
    float closestDepth = texture(uShadowMap, uv).r;
    float receiverDepth = projCoords.z +
        dot(uv - projCoords.xy, ShadowPlaneDepthSlope(uLightSpaceMatrix, normal));
    return (receiverDepth - bias > closestDepth) ? 1.0 : 0.0;
}

void main() {
    ivec2 textureDimensions = textureSize(uSkin, 0);
    vec3 lightPos = TextureTexelPosition(vWorldPos, vUV, textureDimensions);
    vec4 color = texture(uSkin, vUV);
    if (color.a < 0.1) discard;

    vec3 normal = normalize(cross(dFdx(vWorldPos), dFdy(vWorldPos)));

    float shadow = 0.0;
    if(uReceiveShadows != 0) {
        shadow = SampleShadow(lightPos, normal);
    }

    float sunVisibility = mix(1.0, 0.0, shadow);

    vec3 lit = EvaluateLighting(lightPos, normal, sunVisibility, vUV, textureDimensions);
    color.rgb = ApplyMaterial(color.rgb, vUV, lightPos, normal, lit, sunVisibility);
    FragColor = color;
}
