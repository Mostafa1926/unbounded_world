// ---------------------------------------------------------------------------
// common.glsl  -  shared by desert.vert, desert.frag and sky.frag
// (the C++ loader expands  #include "common.glsl"  before compiling)
//
// Everything here is plain functions + constants, no uniforms.
// All colours are in LINEAR space; the final gamma is applied with toSRGB().
// ---------------------------------------------------------------------------

const float PI = 3.14159265;
const float EXPOSURE = 1.0;

const vec3 SKY_HORIZON = vec3(0.60, 0.74, 0.90);
const vec3 SKY_ZENITH  = vec3(0.12, 0.30, 0.66);

// ----- dunes: the SAME formula exists in the C++ code (duneHeight) -----
float duneHeight(vec2 p) {
	vec2 q = vec2(dot(p, vec2(0.90, 0.43)), dot(p, vec2(-0.43, 0.90)));
	float h = 18.0 * sin(q.x * 0.0042 + 0.8 * sin(q.y * 0.0028 + 1.0));
	h += 7.0 * sin(q.x * 0.0105 + q.y * 0.0040 + 2.0);
	h += 2.5 * sin(q.x * 0.0230 - q.y * 0.0170 + 4.1);
	return h;
}

vec3 terrainNormal(vec2 p) {
	const float e = 3.0;
	float hx = duneHeight(p + vec2(e, 0.0)) - duneHeight(p - vec2(e, 0.0));
	float hz = duneHeight(p + vec2(0.0, e)) - duneHeight(p - vec2(0.0, e));
	return normalize(vec3(-hx, 2.0 * e, -hz));
}

// ----- sky -----
// Light coming from the sky dome WITHOUT the sun (used as ambient / GI miss colour)
vec3 skyAmbient(vec3 d) {
	float t = pow(clamp(d.y, 0.0, 1.0), 0.45);
	return mix(SKY_HORIZON, SKY_ZENITH, t);
}

// What the eye sees: gradient + warm forward scattering around the sun.
// Also used as the fog colour so the ground melts into the sky at the horizon.
vec3 skyGradient(vec3 d, vec3 sunDir) {
	vec3 col = skyAmbient(d);
	float s = max(dot(d, sunDir), 0.0);
	float horizonBoost = 1.0 - clamp(d.y * 1.6, 0.0, 1.0);
	col += vec3(1.00, 0.62, 0.30) * (0.22 * pow(s, 5.0) + 0.45 * pow(s, 40.0)) * (0.35 + 0.65 * horizonBoost);
	return col;
}

// ----- tone mapping / gamma -----
vec3 acesFilm(vec3 x) {
	return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0);
}

vec3 toSRGB(vec3 c) {
	return pow(c, vec3(1.0 / 2.2));
}

// ----- small noise toolbox -----
float hash12(vec2 p) {
	vec3 p3 = fract(vec3(p.xyx) * 0.1031);
	p3 += dot(p3, p3.yzx + 33.33);
	return fract((p3.x + p3.y) * p3.z);
}

float vnoise(vec2 p) {
	vec2 i = floor(p);
	vec2 f = fract(p);
	f = f * f * (3.0 - 2.0 * f);
	float a = hash12(i);
	float b = hash12(i + vec2(1.0, 0.0));
	float c = hash12(i + vec2(0.0, 1.0));
	float d = hash12(i + vec2(1.0, 1.0));
	return mix(mix(a, b, f.x), mix(c, d, f.x), f.y);
}

float fbm(vec2 p) {
	float v = 0.0;
	float a = 0.5;
	for (int i = 0; i < 5; ++i) {
		v += a * vnoise(p);
		p = p * 2.03 + vec2(17.1, 9.2);
		a *= 0.5;
	}
	return v;
}
