uniform sampler2D uEmissionTexture;
uniform sampler2D uMetallicTexture;
uniform sampler2D uRoughnessTexture;
uniform int uHasEmissionTexture;
uniform int uHasMetallicTexture;
uniform int uHasRoughnessTexture;
uniform int uUnlit;
uniform vec3 uViewPosition;

float MaterialHighlight(vec3 normal, vec3 lightDir, vec3 viewDir, float roughness) {
    float ndotl = max(dot(normal, lightDir), 0.0);
    vec3 halfVector = lightDir + viewDir;
    float lengthSquared = dot(halfVector, halfVector);
    if(ndotl <= 0.0 || lengthSquared < 0.000001) return 0.0;
    float gloss = 1.0 - roughness;
    float exponent = mix(2.0, 128.0, gloss * gloss);
    return ndotl * pow(max(dot(normal, halfVector * inversesqrt(lengthSquared)), 0.0), exponent) *
           mix(0.25, 1.0, gloss);
}

vec3 MaterialSpecular(vec3 worldPos, vec3 normal, vec3 baseColor, float metallic,
                      float roughness, float sunVisibility) {
    vec3 viewOffset = uViewPosition - worldPos;
    float viewLength = length(viewOffset);
    vec3 viewDir = viewLength > 0.0001 ? viewOffset / viewLength : normal;
    vec3 reflectance = mix(vec3(0.04), baseColor, metallic);
    vec3 specular = uSunColor * (SkyVisibility(worldPos, normal) * sunVisibility *
        MaterialHighlight(normal, normalize(uSunDirection), viewDir, roughness));
    int count = uUseChunkLightList != 0 ? uChunkLightCount : uPointLightCount;
    for(int i = 0; i < count; ++i) {
        int index = uUseChunkLightList != 0
            ? int(texelFetch(uChunkLightIndices, uChunkLightOffset + i).r) : i;
        PointLight light = ReadPointLight(index);
        vec3 offset = light.position - worldPos;
        float distance = length(offset);
        if(distance >= light.range) continue;
        vec3 direction = distance > 0.0001 ? offset / distance : normal;
        float falloff = 1.0 - smoothstep(0.0, light.range, distance);
        specular += light.color * (light.intensity * falloff *
            PointVisibility(index, light, worldPos, normal) *
            MaterialHighlight(normal, direction, viewDir, roughness));
    }
    return reflectance * specular;
}

vec3 ApplyMaterial(vec3 baseColor, vec2 uv, vec3 lightPos, vec3 normal,
                   vec3 lit, float sunVisibility) {
    vec3 result;
    if(uUnlit == 0 && (uHasMetallicTexture != 0 || uHasRoughnessTexture != 0)) {
        float metallic = uHasMetallicTexture != 0 ? texture(uMetallicTexture, uv).r : 0.0;
        float roughness = uHasRoughnessTexture != 0 ? texture(uRoughnessTexture, uv).r : 1.0;
        vec3 ambient = uAmbientColor * SkyVisibility(lightPos, normal);
        result = baseColor * (ambient + max(lit - ambient, vec3(0.0)) * (1.0 - metallic));
        result += MaterialSpecular(lightPos, normal, baseColor, metallic, roughness, sunVisibility);
    } else {
        result = baseColor * clamp(lit, 0.0, 2.0);
    }
    if(uHasEmissionTexture != 0)
        result = max(result, baseColor * texture(uEmissionTexture, uv).r);
    return result;
}
