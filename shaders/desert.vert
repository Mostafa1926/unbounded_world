#version 330 core
#include "common.glsl"

layout(location = 0) in vec3 vertexPosition;
layout(location = 1) in vec3 vertexNormal;
layout(location = 2) in vec3 vertexColor;
layout(location = 3) in vec2 vertexUV;
layout(location = 4) in vec4 vertexJoints;
layout(location = 5) in vec4 vertexWeights;

uniform mat4 VP;
uniform mat4 MODEL;
uniform mat4 jointMatrices[16];
uniform int skinned;
uniform int material;      // 1 = ground: the flat grid is lifted onto the dunes here

out vec3 worldPosition;
out vec3 worldNormal;
out vec3 baseColor;
out vec2 uv;

void main() {
	vec4 pos = vec4(vertexPosition, 1.0);
	vec3 nrm = vertexNormal;

	if (skinned == 1) {
		// Linear blend skinning
		mat4 skin =
			vertexWeights.x * jointMatrices[int(vertexJoints.x + 0.5)] +
			vertexWeights.y * jointMatrices[int(vertexJoints.y + 0.5)] +
			vertexWeights.z * jointMatrices[int(vertexJoints.z + 0.5)] +
			vertexWeights.w * jointMatrices[int(vertexJoints.w + 0.5)];
		pos = skin * pos;
		// inverse-transpose, because the dog's stretched spine joint scales non-uniformly
		nrm = transpose(inverse(mat3(skin))) * vertexNormal;
	}

	vec4 world = MODEL * pos;
	if (material == 1) world.y += duneHeight(world.xz);

	worldPosition = world.xyz;
	worldNormal = normalize(mat3(MODEL) * nrm);
	baseColor = vertexColor;
	uv = vertexUV;
	gl_Position = VP * world;
}
