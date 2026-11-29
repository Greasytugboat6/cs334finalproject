#version 330 core

in vec3 vDirection;

uniform samplerCube uBackground;

out vec4 fragmentColor;

void main()
{
    fragmentColor = texture(uBackground, normalize(vDirection));
}
