#version 330 core

// Input
layout(location = 0) in vec3 vertexPosition;
layout(location = 1) in vec3 vertexNormal;
layout(location = 2) in vec2 vertexUV;
layout(location = 3) in vec4 vertexJoints;
layout(location = 4) in vec4 vertexWeights;

// Output data, to be interpolated for each fragment
out vec3 worldPosition;
out vec3 worldNormal;
out vec2 uv;

uniform mat4 MVP;
uniform mat4 jointMatrices[25];
void main() {

    mat4 skinningMatrix = vertexWeights.x * jointMatrices[int(vertexJoints.x)] +
                         vertexWeights.y * jointMatrices[int(vertexJoints.y)] +
                         vertexWeights.z * jointMatrices[int(vertexJoints.z)] +
                         vertexWeights.w * jointMatrices[int(vertexJoints.w)];
    // Transform vertex

    gl_Position = MVP * skinningMatrix * vec4(vertexPosition, 1.0);

    // World-space geometry 
    worldPosition = vec3(skinningMatrix * vec4(vertexPosition, 1.0));
    worldNormal = normalize(vec3(skinningMatrix * vec4(vertexNormal, 0.0)));
    uv = vertexUV;
}
