#version 330 core

layout(location = 0) in vec3 vertexPosition;
layout(location = 1) in vec3 vertexNormal;
layout(location = 2) in vec3 vertexColor;
layout(location = 3) in vec2 vertexUV;
layout(location = 4) in vec4 vertexJoints;
layout(location = 5) in vec4 vertexWeights;

uniform mat4 VP;
uniform mat4 MODEL;
uniform mat4 jointMatrices[128];
uniform int skinned;       // 1 = skeletal mesh (.glb), 0 = rigid mesh
uniform int shadowPass;    // 1 = project onto ground plane along sunDir
uniform vec3 sunDir;       // direction towards the sun

out vec3 worldPosition;
out vec3 worldNormal;
out vec3 baseColor;
out vec2 uv;

void main() {
	vec4 pos = vec4(vertexPosition, 1.0);
	vec3 nrm = vertexNormal;

	if (skinned == 1) {
		int j0 = clamp(int(vertexJoints.x + 0.5), 0, 127);
		int j1 = clamp(int(vertexJoints.y + 0.5), 0, 127);
		int j2 = clamp(int(vertexJoints.z + 0.5), 0, 127);
		int j3 = clamp(int(vertexJoints.w + 0.5), 0, 127);

		mat4 skin =
			vertexWeights.x * jointMatrices[j0] +
			vertexWeights.y * jointMatrices[j1] +
			vertexWeights.z * jointMatrices[j2] +
			vertexWeights.w * jointMatrices[j3];

		pos = skin * pos;
		mat3 skin3 = mat3(skin);
		if (abs(determinant(skin3)) > 1e-6) {
			nrm = transpose(inverse(skin3)) * vertexNormal;
		} else {
			nrm = skin3 * vertexNormal;
		}
	}

	vec4 world = MODEL * pos;

	if (shadowPass == 1) {
		const float planeY = 0.25;
		float t = max(world.y - planeY, 0.0) / max(sunDir.y, 0.05);
		world.xyz -= sunDir * t;
		world.y = planeY;
	}

	worldPosition = world.xyz;
	mat3 m3 = mat3(MODEL);
	vec3 wn = abs(determinant(m3)) > 1e-6 ? (transpose(inverse(m3)) * nrm) : (m3 * nrm);
	worldNormal = length(wn) > 1e-6 ? normalize(wn) : vec3(0.0, 1.0, 0.0);
	baseColor = vertexColor;
	uv = vertexUV;
	gl_Position = VP * world;
}