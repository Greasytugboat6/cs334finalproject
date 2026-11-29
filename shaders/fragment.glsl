#version 330 core

in vec3 vWorldPosition;
in vec3 vWorldNormal;
in vec3 vColor;
in vec4 vPhong;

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
    float specular = pow(max(dot(viewDirection, reflectedDirection), 0.0), vPhong.w);
    vec3 color = vColor * (vPhong.x + vPhong.y * diffuse) +
                 vec3(vPhong.z * specular);
    fragmentColor = vec4(color, 1.0);
}
