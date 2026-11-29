#version 330 core

in vec3 vWorldPosition;
in vec3 vWorldNormal;
in vec3 vColor;
in vec4 vPhong;
in vec4 vShadowPosition;

uniform vec3 uLightDirection;
uniform vec3 uViewPosition;
uniform int uUsePolygonColors;
uniform sampler2D uShadowMap;
uniform sampler2D uSceneDepth;
uniform vec2 uViewportSize;
uniform float uNearPlane;
uniform float uFarPlane;
uniform float uAmbientOcclusionStrength;

out vec4 fragmentColor;

float linearizeDepth(float depth)
{
    float z = depth * 2.0 - 1.0;
    return (2.0 * uNearPlane * uFarPlane) /
           (uFarPlane + uNearPlane - z * (uFarPlane - uNearPlane));
}

float calculateAmbientOcclusion()
{
    vec2 uv = gl_FragCoord.xy / uViewportSize;
    float centerDepth = linearizeDepth(texture(uSceneDepth, uv).r);
    const vec2 offsets[12] = vec2[](
        vec2(1.0, 0.0), vec2(-1.0, 0.0), vec2(0.0, 1.0), vec2(0.0, -1.0),
        vec2(0.707, 0.707), vec2(-0.707, 0.707),
        vec2(0.707, -0.707), vec2(-0.707, -0.707),
        vec2(2.0, 0.0), vec2(-2.0, 0.0), vec2(0.0, 2.0), vec2(0.0, -2.0)
    );
    float occlusion = 0.0;
    for (int i = 0; i < 12; ++i) {
        vec2 sampleUv = uv + offsets[i] * 2.0 / uViewportSize;
        if (sampleUv.x < 0.0 || sampleUv.x > 1.0 ||
            sampleUv.y < 0.0 || sampleUv.y > 1.0) {
            continue;
        }
        float sampleDepth = texture(uSceneDepth, sampleUv).r;
        if (sampleDepth >= 0.999999) {
            continue;
        }
        float difference = centerDepth - linearizeDepth(sampleDepth);
        occlusion += smoothstep(0.015, 0.12, difference) *
                     (1.0 - smoothstep(0.12, 0.65, difference));
    }
    return occlusion / 12.0;
}

float sampleShadowVisibility(vec2 uv, float receiverDepth)
{
    ivec2 size = textureSize(uShadowMap, 0);
    vec2 texelPosition = uv * vec2(size) - 0.5;
    ivec2 baseTexel = ivec2(floor(texelPosition));
    vec2 blend = fract(texelPosition);
    ivec2 maximumTexel = size - ivec2(1);

    float depth00 = texelFetch(
        uShadowMap, clamp(baseTexel, ivec2(0), maximumTexel), 0).r;
    float depth10 = texelFetch(
        uShadowMap, clamp(baseTexel + ivec2(1, 0), ivec2(0), maximumTexel), 0).r;
    float depth01 = texelFetch(
        uShadowMap, clamp(baseTexel + ivec2(0, 1), ivec2(0), maximumTexel), 0).r;
    float depth11 = texelFetch(
        uShadowMap, clamp(baseTexel + ivec2(1, 1), ivec2(0), maximumTexel), 0).r;

    float visibility00 = receiverDepth <= depth00 ? 1.0 : 0.0;
    float visibility10 = receiverDepth <= depth10 ? 1.0 : 0.0;
    float visibility01 = receiverDepth <= depth01 ? 1.0 : 0.0;
    float visibility11 = receiverDepth <= depth11 ? 1.0 : 0.0;
    return mix(mix(visibility00, visibility10, blend.x),
               mix(visibility01, visibility11, blend.x), blend.y);
}

float calculateShadow(vec3 normal, vec3 lightDirection)
{
    vec3 projected = vShadowPosition.xyz / vShadowPosition.w;
    projected = projected * 0.5 + 0.5;
    if (projected.z < 0.0 || projected.z > 1.0 ||
        projected.x < 0.0 || projected.x > 1.0 ||
        projected.y < 0.0 || projected.y > 1.0) {
        return 1.0;
    }

    float bias = max(0.0015 * (1.0 - dot(normal, lightDirection)), 0.0004);
    vec2 texelSize = 1.0 / vec2(textureSize(uShadowMap, 0));
    const float weights[3] = float[](1.0, 2.0, 1.0);
    float visibility = 0.0;
    float totalWeight = 0.0;
    for (int x = -1; x <= 1; ++x) {
        for (int y = -1; y <= 1; ++y) {
            vec2 sampleUv = projected.xy + vec2(x, y) * texelSize * 2.0;
            if (sampleUv.x < 0.0 || sampleUv.x > 1.0 ||
                sampleUv.y < 0.0 || sampleUv.y > 1.0) {
                continue;
            }
            float weight = weights[x + 1] * weights[y + 1];
            visibility += sampleShadowVisibility(
                sampleUv, projected.z - bias) * weight;
            totalWeight += weight;
        }
    }
    return visibility / totalWeight;
}

void main()
{
    if (uUsePolygonColors != 0) {
        fragmentColor = vec4(vColor, 1.0);
        return;
    }

    vec3 normal = normalize(vWorldNormal);
    vec3 faceNormal = normalize(cross(dFdx(vWorldPosition), dFdy(vWorldPosition)));
    vec3 lightDirection = normalize(-uLightDirection);
    vec3 viewDirection = normalize(uViewPosition - vWorldPosition);
    vec3 reflectedDirection = reflect(-lightDirection, normal);

    float diffuse = max(dot(faceNormal, lightDirection), 0.0);
    float specular = pow(max(dot(viewDirection, reflectedDirection), 0.0), vPhong.w);
    float shadow = calculateShadow(faceNormal, lightDirection);
    float ambientOcclusion = calculateAmbientOcclusion();
    vec3 color = vColor * (vPhong.x * (1.0 - ambientOcclusion * uAmbientOcclusionStrength) +
                           vPhong.y * diffuse * shadow) +
                 vec3(vPhong.z * specular * shadow);
    fragmentColor = vec4(color, 1.0);
}
