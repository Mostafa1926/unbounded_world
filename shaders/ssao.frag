#version 330 core

in vec2 uv;
out float occlusionOut;

uniform sampler2D depthTex;
uniform sampler2D normalTex;
uniform sampler2D noiseTex;

uniform vec3 samples[32];
uniform mat4 proj;
uniform mat4 invProj;
uniform vec2 noiseScale;
uniform float radius;
uniform float bias;

vec3 getViewPos(vec2 tc) {
	float z = texture(depthTex, tc).r;
	vec4 clip = vec4(tc * 2.0 - 1.0, z * 2.0 - 1.0, 1.0);
	vec4 view = invProj * clip;
	return view.xyz / view.w;
}

void main() {
	vec4 nData = texture(normalTex, uv);
	if (nData.a < 0.5) {
		occlusionOut = 1.0; // Skip sky, emissives, and transparent ice
		return;
	}

	vec3 fragPos = getViewPos(uv);
	vec3 normal = normalize(nData.xyz);
	vec3 randomVec = normalize(texture(noiseTex, uv * noiseScale).xyz);

	// Construct tangent-space basis oriented along view-space normal
	vec3 tangent = normalize(randomVec - normal * dot(randomVec, normal));
	vec3 bitangent = cross(normal, tangent);
	mat3 TBN = mat3(tangent, bitangent, normal);

	float occlusion = 0.0;
	for (int i = 0; i < 32; ++i) {
		vec3 samplePos = fragPos + (TBN * samples[i]) * radius;
		vec4 offset = proj * vec4(samplePos, 1.0);
		offset.xy = (offset.xy / offset.w) * 0.5 + 0.5;

		if (offset.x < 0.0 || offset.x > 1.0 || offset.y < 0.0 || offset.y > 1.0) continue;

		float sampleDepth = getViewPos(offset.xy).z;
		float rangeCheck = smoothstep(0.0, 1.0, radius / max(abs(fragPos.z - sampleDepth), 0.001));
		if (sampleDepth >= samplePos.z + bias) {
			occlusion += rangeCheck;
		}
	}

	occlusionOut = 1.0 - (occlusion / 32.0);
}