float CompareShadow(vec3 projCoords, vec2 uv, float bias, vec2 depthSlope) {
    float depth = texture(uShadowMap, uv).r;
    float receiverDepth = projCoords.z + dot(uv - projCoords.xy, depthSlope);
    return (receiverDepth - bias > depth) ? 1.0 : 0.0;
}

float SampleShadow(vec3 worldPos, vec3 normal) {
    vec2 shadowTexSize = vec2(textureSize(uShadowMap, 0));

    vec3 sunDir = normalize(uSunDirection);
    float nDotL = max(dot(normal, sunDir), 0.0);
    if(nDotL <= 0.0001) return 0.0;
    float faceScale = mix(0.62, 1.0, abs(normal.y));
    float bias = max(0.00010, faceScale * 0.00040 * (1.0 - nDotL));
    vec2 depthSlope = ShadowPlaneDepthSlope(uLightSpaceMatrix, normal);

    vec3 samplePosA = worldPos - normal * (0.20 / SHADOW_TEXELS_PER_UNIT);
    vec3 qPosA = QuantizeInsideFace(samplePosA, normal);
    qPosA = ProjectToReceiverPlane(qPosA, worldPos, normal);
    vec4 shadowCoordA = uLightSpaceMatrix * vec4(qPosA, 1.0);
    vec3 projA = shadowCoordA.xyz / max(shadowCoordA.w, 0.0001);
    projA = projA * 0.5 + 0.5;

    if(projA.z > 1.0 || projA.x < 0.0 || projA.x > 1.0 || projA.y < 0.0 || projA.y > 1.0) {
        return 0.0;
    }

    vec2 snappedUVA = (floor(projA.xy * shadowTexSize) + 0.5) / shadowTexSize;
    float shadowA = CompareShadow(projA, snappedUVA, bias, depthSlope);

    if(abs(normal.y) < 0.5) {
        vec3 samplePosB = worldPos - normal * (0.70 / SHADOW_TEXELS_PER_UNIT);
        vec3 qPosB = QuantizeInsideFace(samplePosB, normal);
        qPosB = ProjectToReceiverPlane(qPosB, worldPos, normal);
        vec4 shadowCoordB = uLightSpaceMatrix * vec4(qPosB, 1.0);
        vec3 projB = shadowCoordB.xyz / max(shadowCoordB.w, 0.0001);
        projB = projB * 0.5 + 0.5;

        if(projB.z <= 1.0 && projB.x >= 0.0 && projB.x <= 1.0 && projB.y >= 0.0 && projB.y <= 1.0) {
            vec2 snappedUVB = (floor(projB.xy * shadowTexSize) + 0.5) / shadowTexSize;
            float shadowB = CompareShadow(projB, snappedUVB, bias, depthSlope);

            vec2 texel = 1.0 / shadowTexSize;
            shadowA = max(shadowA, CompareShadow(projA, snappedUVA + vec2(texel.x, 0.0), bias, depthSlope));
            shadowA = max(shadowA, CompareShadow(projA, snappedUVA - vec2(texel.x, 0.0), bias, depthSlope));
            shadowA = max(shadowA, CompareShadow(projA, snappedUVA + vec2(0.0, texel.y), bias, depthSlope));
            shadowA = max(shadowA, CompareShadow(projA, snappedUVA - vec2(0.0, texel.y), bias, depthSlope));

            shadowB = max(shadowB, CompareShadow(projB, snappedUVB + vec2(texel.x, 0.0), bias, depthSlope));
            shadowB = max(shadowB, CompareShadow(projB, snappedUVB - vec2(texel.x, 0.0), bias, depthSlope));
            shadowB = max(shadowB, CompareShadow(projB, snappedUVB + vec2(0.0, texel.y), bias, depthSlope));
            shadowB = max(shadowB, CompareShadow(projB, snappedUVB - vec2(0.0, texel.y), bias, depthSlope));

            return max(shadowA, shadowB);
        }
    }

    return shadowA;
}
