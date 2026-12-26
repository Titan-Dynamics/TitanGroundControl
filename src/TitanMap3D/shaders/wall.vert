#version 440

// The fence's walls: positions, each with its colour

layout(location = 0) in vec3 position;
layout(location = 1) in vec4 color;

layout(location = 0) out vec4 vColor;

layout(std140, binding = 0) uniform Uniforms {
    mat4 modelViewProjection;
} ubuf;

void main()
{
    vColor = color;
    gl_Position = ubuf.modelViewProjection * vec4(position, 1.0);
}
