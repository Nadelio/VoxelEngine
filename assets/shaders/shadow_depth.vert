#version 330 core
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec2 aUV;
layout(location = 2) in vec2 aTileOrigin;
layout(location = 3) in vec3 aNormal;

uniform mat4 uLightMVP;

out vec2 vUV;
out vec2 vTileOrigin;

void main() {
    vUV = aUV;
    vTileOrigin = aTileOrigin;
    vec3 localPos = aPos;
    if(aNormal.z > 1.5) {
        localPos += vec3(aNormal.x, aNormal.y, 0.0);
    }
    gl_Position = uLightMVP * vec4(localPos, 1.0);
}