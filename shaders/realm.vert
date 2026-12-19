#version 330 core

layout(location = 0) in vec3 vertexPosition;
layout(location = 1) in vec3 vertexNormal;
layout(location = 2) in vec3 vertexColor;
layout(location = 3) in vec2 vertexUV;
layout(location = 4) in vec4 vertexJoints;
layout(location = 5) in vec4 vertexWeights;

uniform mat4 VP;
uniform mat4 MODEL;
uniform mat4 jointMatrices[16];
uniform int skinned;       // 1 = Finn and the dog (skeleton), 0 = everything else
uniform int shadowPass;    // 1 = flatten the object onto the ground along the sun's rays
uniform vec3 sunDir;       // direction towards the sun

out vec3 worldPosition;
out vec3 worldNormal;
out vec3 baseColor;
out vec2 uv;

void main() {
	vec4 pos = vec4(vertexPosition, 1.0);
	vec3 nrm = vertexNormal;

	if (skinned == 1) {
		// Linear blend skinning: every vertex follows up to 4 joints, weighted
		mat4 skin =
			vertexWeights.x * jointMatrices[int(vertexJoints.x + 0.5)] +
			vertexWeights.y * jointMatrices[int(vertexJoints.y + 0.5)] +
			vertexWeights.z * jointMatrices[int(vertexJoints.z + 0.5)] +
			vertexWeights.w * jointMatrices[int(vertexJoints.w + 0.5)];
		pos = skin * pos;
		// the dog's stretched spine scales unevenly, so use the inverse transpose for normals
		nrm = transpose(inverse(mat3(skin))) * vertexNormal;
	}

	vec4 world = MODEL * pos;

	if (shadowPass == 1) {
		// Slide every point along the sun's ray until it hits the ground (a tiny bit above it)
		const float planeY = 0.25;
		float t = max(world.y - planeY, 0.0) / max(sunDir.y, 0.05);
		world.xyz -= sunDir * t;
		world.y = planeY;
	}

	worldPosition = world.xyz;
	worldNormal = normalize(mat3(MODEL) * nrm);
	baseColor = vertexColor;
	uv = vertexUV;
	gl_Position = VP * world;
}
