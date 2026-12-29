#version 330 core

layout(location = 0) in vec3 vertexPosition;
layout(location = 1) in vec3 vertexNormal;
layout(location = 2) in vec3 vertexColor;
layout(location = 3) in vec2 vertexUV;
layout(location = 4) in vec4 vertexJoints;
layout(location = 5) in vec4 vertexWeights;

out vec3 worldPosition;
out vec3 worldNormal;
out vec3 baseColor;
out vec2 uv;

uniform mat4 VP;
uniform mat4 MODEL;
uniform mat4 jointMatrices[128];
uniform int skinned;
uniform int shadowPass;
uniform vec3 sunDir;

void main() {
	vec4 localPos = vec4(vertexPosition, 1.0);
	vec3 localNrm = vertexNormal;

	if (skinned == 1) {
		ivec4 j = clamp(ivec4(vertexJoints + 0.5), ivec4(0), ivec4(127));
		vec4 w = vertexWeights;
		float wsum = w.x + w.y + w.z + w.w;
		if (wsum > 1e-5) {
			w /= wsum;
			mat4 skinMat = w.x * jointMatrices[j.x]
						 + w.y * jointMatrices[j.y]
						 + w.z * jointMatrices[j.z]
						 + w.w * jointMatrices[j.w];
			localPos = skinMat * localPos;
			localNrm = mat3(skinMat) * localNrm;
		}
	}

	// Transform to world space FIRST so Finn, Jake, and all props share identical shadow math
	vec4 wp = MODEL * localPos;
	vec3 wpos = wp.xyz / (abs(wp.w) > 1e-5 ? wp.w : 1.0);

	if (shadowPass == 1) {
		float h = max(wpos.y, 0.0);
		float t = h / max(sunDir.y, 0.08);
		wpos.x -= sunDir.x * t;
		wpos.z -= sunDir.z * t;
		wpos.y = 0.25;
	}

	worldPosition = wpos;
	worldNormal = normalize(transpose(inverse(mat3(MODEL))) * localNrm);
	baseColor = vertexColor;
	uv = vertexUV;
	gl_Position = VP * vec4(wpos, 1.0);
}