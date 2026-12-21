#version 330 core
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec2 aUV;
layout(location = 2) in vec2 aTileOrigin;
layout(location = 3) in vec3 aNormal;

uniform mat4 uMVP;
uniform mat4 uModel;
uniform mat4 uLightSpaceMatrix;
uniform vec3 uCameraRight;
uniform vec3 uCameraUp;
uniform vec3 uCameraForward;
out vec2 vUV;
out vec2 vTileOrigin;
out vec4 vShadowCoord;
out vec3 vWorldPos;
out vec3 vNormal;

void main() {
    vec3 localPos = aPos;
    vec3 localNormal = aNormal;
    if(aNormal.z > 1.5) {
        localPos += uCameraRight * aNormal.x + uCameraUp * aNormal.y;
        localNormal = -uCameraForward;
    }
    vec4 worldPos = uModel * vec4(localPos, 1.0);
    gl_Position = uMVP * vec4(localPos, 1.0);
    vUV = aUV;
    vTileOrigin = aTileOrigin;
    vShadowCoord = uLightSpaceMatrix * worldPos;
    vWorldPos = worldPos.xyz;
    vNormal = normalize(mat3(uModel) * localNormal);
}
