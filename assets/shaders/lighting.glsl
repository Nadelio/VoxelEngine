struct PointLight {
    vec3 position;
    vec3 color;
    float range;
    float intensity;
    float shadowNear;
    float shadowFar;
    int shadowEnabled;
    int dynamicShadowEnabled;
    int shadowSlot;
};
uniform vec3 uSunDirection;
uniform vec3 uSunColor;
uniform vec3 uAmbientColor;
uniform int uPointLightCount;
uniform samplerBuffer uPointLightData;
uniform usamplerBuffer uChunkLightIndices;
uniform int uUseChunkLightList;
uniform int uChunkLightOffset;
uniform int uChunkLightCount;
uniform samplerCubeArray uPointShadowMaps;
uniform samplerCubeArray uDynamicPointShadowMaps;
uniform int uHasDynamicPointShadows;
uniform isamplerBuffer uSkyPages;
uniform usamplerBuffer uSkyValues;
uniform int uSkyEnabled;

const float SHADOW_TEXELS_PER_UNIT = 32.0;

vec3 TextureTexelPosition(vec3 worldPos, vec2 uv, ivec2 textureDimensions) {
    vec2 uvDx = dFdx(uv);
    vec2 uvDy = dFdy(uv);
    vec3 positionDx = dFdx(worldPos);
    vec3 positionDy = dFdy(worldPos);
    float determinant = uvDx.x * uvDy.y - uvDx.y * uvDy.x;
    if(abs(determinant) < 1e-12 || any(lessThanEqual(textureDimensions, ivec2(0))))
        return worldPos;
    vec2 size = vec2(textureDimensions);
    vec2 delta = (floor(uv * size) + 0.5) / size - uv;
    vec2 screenDelta = vec2(delta.x * uvDy.y - delta.y * uvDy.x,
                            uvDx.x * delta.y - uvDx.y * delta.x) / determinant;
    return worldPos + positionDx * screenDelta.x + positionDy * screenDelta.y;
}

vec3 QuantizeInsideFace(vec3 position, vec3 normal) {
    vec3 scaled = position * SHADOW_TEXELS_PER_UNIT;
    vec3 q = floor(scaled);
    if(normal.x < -0.5) q.x = ceil(scaled.x);
    if(normal.y < -0.5) q.y = ceil(scaled.y);
    if(normal.z < -0.5) q.z = ceil(scaled.z);
    return q / SHADOW_TEXELS_PER_UNIT;
}

vec3 ProjectToReceiverPlane(vec3 position, vec3 worldPos, vec3 normal) {
    return position + normal * dot(worldPos - position, normal);
}

vec2 ShadowPlaneDepthSlope(mat4 lightMatrix, vec3 normal) {
    vec3 lightNormal = transpose(inverse(mat3(lightMatrix))) * normal;
    return -lightNormal.xy / lightNormal.z;
}

PointLight ReadPointLight(int index) {
    vec4 positionRange = texelFetch(uPointLightData, index * 3);
    vec4 colorIntensity = texelFetch(uPointLightData, index * 3 + 1);
    vec4 shadow = texelFetch(uPointLightData, index * 3 + 2);
    return PointLight(positionRange.xyz, colorIntensity.xyz, positionRange.w,
                      colorIntensity.w, min(0.05, shadow.x * 0.01), shadow.x,
                      int(shadow.y), int(shadow.z), int(shadow.w));
}

vec3 PointShadowTexelDirection(vec3 direction) {
    vec3 a = abs(direction);
    vec2 face;
    int axis;
    if(a.x >= a.y && a.x >= a.z) {
        axis = 0;
        face = vec2(direction.x > 0.0 ? -direction.z : direction.z, -direction.y) / a.x;
    } else if(a.y >= a.z) {
        axis = 1;
        face = vec2(direction.x, direction.y > 0.0 ? direction.z : -direction.z) / a.y;
    } else {
        axis = 2;
        face = vec2(direction.z > 0.0 ? direction.x : -direction.x, -direction.y) / a.z;
    }
    float size = float(textureSize(uPointShadowMaps, 0).x);
    vec2 texel = clamp(floor((face * 0.5 + 0.5) * size), vec2(0.0), vec2(size - 1.0));
    face = (texel + 0.5) * (2.0 / size) - 1.0;
    if(axis == 0) return direction.x > 0.0 ? vec3(1.0, -face.y, -face.x) : vec3(-1.0, -face.y, face.x);
    if(axis == 1) return direction.y > 0.0 ? vec3(face.x, 1.0, face.y) : vec3(face.x, -1.0, -face.y);
    return direction.z > 0.0 ? vec3(face.x, -face.y, 1.0) : vec3(-face.x, -face.y, -1.0);
}

float PointVisibilityAt(int index, PointLight light, vec3 samplePos, vec3 worldPos, vec3 normal) {
    // Keep the snapped sample on the receiver plane to avoid self-shadowing
    // from moving the comparison point behind the surface.
    samplePos = ProjectToReceiverPlane(samplePos, worldPos, normal);
    vec3 fromLight = samplePos - light.position;
    float faceDistance = max(max(abs(fromLight.x), abs(fromLight.y)), abs(fromLight.z));
    if(faceDistance <= light.shadowNear) return 1.0;
    float ndotl = max(dot(normal, normalize(-fromLight)), 0.0);
    float bias = max(0.005, 0.025 * (1.0 - ndotl));
    // The map stores depth at the texel center, not at the requested ray.
    // Intersect that ray with the receiver plane before comparing depths.
    vec3 texelRay = PointShadowTexelDirection(fromLight);
    float denominator = dot(normal, texelRay);
    if(abs(denominator) < 0.00001) return 1.0;
    float receiverDistance = dot(normal, worldPos - light.position) / denominator;
    if(receiverDistance <= light.shadowNear) return 1.0;
    float distance = max(receiverDistance - bias, light.shadowNear);
    // The six standard depth passes store perspective depth, not radial depth.
    float projectedDepth = light.shadowFar / (light.shadowFar - light.shadowNear) -
        light.shadowFar * light.shadowNear / ((light.shadowFar - light.shadowNear) * distance);
    vec4 shadowCoord = vec4(fromLight, float(light.shadowSlot));
    float depth = texture(uPointShadowMaps, shadowCoord).r;
    if(uHasDynamicPointShadows != 0 && light.dynamicShadowEnabled != 0)
        depth = min(depth, texture(uDynamicPointShadowMaps, shadowCoord).r);
    return projectedDepth <= depth ? 1.0 : 0.0;
}

float PointVisibility(int index, PointLight light, vec3 worldPos, vec3 normal) {
    if(light.shadowEnabled == 0) return 1.0;
    vec3 samplePos = worldPos - normal * (0.20 / SHADOW_TEXELS_PER_UNIT);
    float visibility = PointVisibilityAt(index, light, QuantizeInsideFace(samplePos, normal), worldPos, normal);
    if(abs(normal.y) < 0.5) {
        samplePos = worldPos - normal * (0.70 / SHADOW_TEXELS_PER_UNIT);
        visibility = min(visibility, PointVisibilityAt(index, light,
            QuantizeInsideFace(samplePos, normal), worldPos, normal));
    }
    return visibility;
}

float LightDitherThreshold(vec2 uv, ivec2 textureDimensions) {
    ivec2 cell = ivec2(mod(floor(uv * vec2(textureDimensions)), 4.0));
    ivec2 low = cell & 1;
    ivec2 high = cell >> 1;
    int rank = 4 * (2 * (low.x ^ low.y) + low.y) +
               2 * (high.x ^ high.y) + high.y;
    return (float(rank) + 0.5) / 16.0;
}

float SkyVisibility(vec3 worldPos, vec3 normal) {
    if(uSkyEnabled == 0) return 1.0;
    ivec3 cell = ivec3(floor(worldPos + normal * 0.02 + 0.5));
    ivec3 page = ivec3(floor(vec3(cell) / 16.0));
    ivec3 local = cell - page * 16;
    uint hash = uint(page.x) * 73856093u ^ uint(page.y) * 19349663u ^
                uint(page.z) * 83492791u;
    int mask = textureSize(uSkyPages) - 1;
    int slot = int(hash & uint(mask));
    for(int probe = 0; probe <= mask; ++probe) {
        ivec4 entry = texelFetch(uSkyPages, slot);
        if(entry.w == 0) return 1.0;
        if(all(equal(entry.xyz, page))) {
            int index = (entry.w - 1) * 4096 + local.x + 16 * (local.z + 16 * local.y);
            uint level = texelFetch(uSkyValues, index).r;
            return (level == 0u || level == 255u) ? 0.0 : pow(0.8, float(15u - level));
        }
        slot = (slot + 1) & mask;
    }
    return 1.0;
}

vec3 EvaluateLighting(vec3 worldPos, vec3 normal, float sunVisibility,
                      vec2 uv, ivec2 textureDimensions) {
    float sky = SkyVisibility(worldPos, normal);
    vec3 lighting = sky * (uAmbientColor +
        uSunColor * (max(dot(normal, normalize(uSunDirection)), 0.0) * sunVisibility));
    vec3 pointLighting = vec3(0.0);
    int count = uUseChunkLightList != 0 ? uChunkLightCount : uPointLightCount;
    for(int i = 0; i < count; ++i) {
        int lightIndex = uUseChunkLightList != 0
            ? int(texelFetch(uChunkLightIndices, uChunkLightOffset + i).r) : i;
        PointLight light = ReadPointLight(lightIndex);
        vec3 toLight = light.position - worldPos;
        float distance = length(toLight);
        if(distance >= light.range) continue;
        vec3 direction = distance > 0.0001 ? toLight / distance : normal;
        float falloff = 1.0 - smoothstep(0.0, light.range, distance);
        pointLighting += light.color * (light.intensity * falloff *
            max(dot(normal, direction), 0.0) * PointVisibility(lightIndex, light, worldPos, normal));
    }
    float brightness = max(pointLighting.r, max(pointLighting.g, pointLighting.b));
    if(brightness > 0.0 && brightness < 2.0) {
        const float levels = 8.0;
        float stepped = floor(brightness * levels + LightDitherThreshold(uv, textureDimensions)) / levels;
        pointLighting *= stepped / brightness;
    }
    lighting += pointLighting;
    return lighting;
}
