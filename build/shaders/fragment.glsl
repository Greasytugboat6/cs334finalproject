#version 330 core

in vec3 vWorldPosition;
in vec3 vWorldNormal;
in vec3 vColor;

uniform vec3 uLightDirection;
uniform vec3 uViewPosition;
uniform int uUsePolygonColors;

out vec4 fragmentColor;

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
    float specular = pow(max(dot(viewDirection, reflectedDirection), 0.0), 32.0);
    vec3 albedo = vec3(0.72, 0.48, 0.28);
    vec3 color = albedo * (0.16 + 0.78 * diffuse) + vec3(0.35) * specular;
    fragmentColor = vec4(color, 1.0);
}
