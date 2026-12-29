#version 330 core

in vec2 uv;
out float blurredAO;

uniform sampler2D ssaoTex;
uniform sampler2D depthTex;
uniform mat4 invProj;

float getViewZ(vec2 tc) {
	float z = texture(depthTex, tc).r;
	vec4 clip = vec4(tc * 2.0 - 1.0, z * 2.0 - 1.0, 1.0);
	vec4 view = invProj * clip;
	return view.z / view.w;
}

void main() {
	vec2 texel = 1.0 / vec2(textureSize(ssaoTex, 0));
	float centerZ = getViewZ(uv);

	float sum = 0.0;
	float wSum = 0.0;
	for (int x = -2; x <= 2; ++x) {
		for (int y = -2; y <= 2; ++y) {
			vec2 off = vec2(float(x), float(y)) * texel;
			vec2 tc = clamp(uv + off, vec2(0.001), vec2(0.999));
			float tapAO = texture(ssaoTex, tc).r;
			float tapZ = getViewZ(tc);

			// Preserve silhouettes by down-weighting taps across depth discontinuities
			float depthW = exp(-abs(centerZ - tapZ) * 0.05);
			float spatialW = exp(-float(x * x + y * y) * 0.18);
			float w = depthW * spatialW;

			sum += tapAO * w;
			wSum += w;
		}
	}
	blurredAO = sum / max(wSum, 0.0001);
}