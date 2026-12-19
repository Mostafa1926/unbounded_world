#version 330 core
#include "common.glsl"

in vec3 worldPosition;
in vec3 worldNormal;
in vec3 baseColor;
in vec2 uv;
out vec4 finalColor;

// Must match the C++ side
#define MAX_CAPSULES 64

#define MAT_VERTEX 0     // characters: vertex colours
#define MAT_GROUND 1     // dunes: sand texture + normal map
#define MAT_ROCK   2     // triplanar rock texture
#define MAT_CACTUS 3     // cactus skin texture (uses the mesh UVs)

uniform int material;
uniform vec3 tint;

uniform sampler2D texSand;          // sRGB albedo
uniform sampler2D texSandNormal;    // tangent-space normal map
uniform sampler2D texRock;          // sRGB albedo
uniform sampler2D texCactus;        // sRGB albedo

uniform vec3 cameraPos;
uniform vec3 sunDir;        // direction towards the sun
uniform vec3 sunColor;
uniform vec3 rtCenter;      // ray tracing is done around this point (the characters)
uniform int rtQuality;      // 0 = off, 1 = low, 2 = medium, 3 = high

// Simplified scene for the ray tracer: everything is a capsule (a sphere is a capsule with A == B)
uniform int numCaps;
uniform vec4 capA[MAX_CAPSULES];      // xyz = end point A, w = radius
uniform vec4 capB[MAX_CAPSULES];      // xyz = end point B
uniform vec3 capColor[MAX_CAPSULES];  // albedo (sRGB values), used for colour bleeding

const vec3  sandAlbedo = vec3(0.58, 0.38, 0.14);   // linear
const float sunRadius  = 0.035;                     // angular radius of the sun (bigger = softer shadows)
const float fogDensity = 0.00085;

// ---------------------------------------------------------------------------
// Ambient light helpers
// ---------------------------------------------------------------------------
vec3 srgbToLinear(vec3 c) { return pow(c, vec3(2.2)); }

// Warm light bouncing back up from sunlit sand
vec3 groundRadiance() {
	vec3 skyAvg = mix(SKY_HORIZON, SKY_ZENITH, 0.8);
	return sandAlbedo * (sunColor * max(sunDir.y, 0.0) * 0.8 + skyAvg) * 0.75;
}

// Cheap hemisphere ambient (used far from the characters, and as the "hit surface" lighting in GI)
vec3 hemisphereAmbient(vec3 n) {
	vec3 skyAvg = mix(SKY_HORIZON, SKY_ZENITH, 0.8);
	return mix(groundRadiance(), skyAvg, clamp(n.y * 0.5 + 0.5, 0.0, 1.0));
}

// ---------------------------------------------------------------------------
// Capsule soft shadow.
//
// Instead of firing many noisy rays through the sun disc, one ray is shot towards the
// sun centre and we measure how close it passes to the capsule axis. The sun has a
// finite size, so the transition from lit to dark spreads out with distance:
// thin limbs give sharp shadows near the ground and faint ones far above it,
// and every limb is a smooth, continuous stripe (no more "balls").
// Returns 0 = fully in shadow, 1 = fully lit.
// ---------------------------------------------------------------------------
float capsuleVisibility(vec3 ro, vec3 rd, vec4 A, vec4 B) {
	vec3 pa = A.xyz;
	vec3 ba = B.xyz - pa;
	float ra = A.w;
	vec3 oa = ro - pa;
	float baba = dot(ba, ba);

	// Ray origin inside this capsule: ignore it (avoids self shadowing)
	float h0 = baba > 1e-6 ? clamp(dot(oa, ba) / baba, 0.0, 1.0) : 0.0;
	vec3 d0 = oa - ba * h0;
	if (dot(d0, d0) < ra * ra) return 1.0;

	// Closest point on the segment to the ray, then on the ray to that point (one refinement)
	float bard = dot(ba, rd);
	float baoa = dot(ba, oa);
	float rdoa = dot(rd, oa);
	float den = baba - bard * bard;
	float s = (den > 1e-4 * baba) ? clamp((baoa - bard * rdoa) / den, 0.0, 1.0) : h0;
	vec3 q = pa + ba * s;
	float t = max(dot(q - ro, rd), 0.0);
	vec3 pr = ro + rd * t;
	float s2 = baba > 1e-6 ? clamp(dot(pr - pa, ba) / baba, 0.0, 1.0) : 0.0;
	q = pa + ba * s2;
	t = max(dot(q - ro, rd), 0.0);

	float dist = length(ro + rd * t - q);
	float w = sunRadius * max(t, 6.0);
	return smoothstep(-w, w, dist - ra);
}

// ---------------------------------------------------------------------------
// Ray / capsule intersection (for the GI rays). Returns the hit distance or -1.
// ---------------------------------------------------------------------------
float hitCapsule(vec3 ro, vec3 rd, vec4 A, vec4 B) {
	vec3 pa = A.xyz;
	vec3 ba = B.xyz - pa;
	float ra = A.w;
	vec3 oa = ro - pa;
	float baba = dot(ba, ba);

	// origin inside this proxy: ignore it
	float h0 = baba > 1e-6 ? clamp(dot(oa, ba) / baba, 0.0, 1.0) : 0.0;
	vec3 d0 = oa - ba * h0;
	if (dot(d0, d0) < ra * ra) return -1.0;

	float best = 1e20;

	// cylinder body
	float bard = dot(ba, rd);
	float baoa = dot(ba, oa);
	float a = baba - bard * bard;
	if (a > 1e-6 * baba) {
		float rdoa = dot(rd, oa);
		float b = baba * rdoa - baoa * bard;
		float c = baba * dot(oa, oa) - baoa * baoa - ra * ra * baba;
		float h = b * b - a * c;
		if (h >= 0.0) {
			float t = (-b - sqrt(h)) / a;
			float y = baoa + t * bard;
			if (t > 0.0 && y > 0.0 && y < baba) best = t;
		}
	}

	// the two spherical end caps
	for (int k = 0; k < 2; ++k) {
		vec3 oc = (k == 0) ? oa : (ro - B.xyz);
		float b = dot(oc, rd);
		float c = dot(oc, oc) - ra * ra;
		float h = b * b - c;
		if (h >= 0.0) {
			float t = -b - sqrt(h);
			if (t > 0.0 && t < best) best = t;
		}
	}
	return best < 1e19 ? best : -1.0;
}

struct Hit {
	float t;
	vec3 n;
	vec3 albedo;
};

bool traceNearest(vec3 ro, vec3 rd, out Hit h) {
	h.t = 1e20;
	h.n = vec3(0.0, 1.0, 0.0);
	h.albedo = vec3(0.0);
	bool found = false;
	for (int i = 0; i < numCaps; ++i) {
		float t = hitCapsule(ro, rd, capA[i], capB[i]);
		if (t > 0.0 && t < h.t) {
			vec3 p = ro + rd * t;
			vec3 pa = capA[i].xyz;
			vec3 ba = capB[i].xyz - pa;
			float baba = dot(ba, ba);
			float k = baba > 1e-6 ? clamp(dot(p - pa, ba) / baba, 0.0, 1.0) : 0.0;
			h.t = t;
			h.n = normalize(p - (pa + ba * k));
			h.albedo = srgbToLinear(capColor[i]);
			found = true;
		}
	}
	return found;
}

// ---------------------------------------------------------------------------
void main() {
	vec3 Ngeo = normalize(worldNormal);     // geometric normal (used to offset / orient rays)
	vec3 N = Ngeo;                          // shading normal (may get a normal map)
	vec3 albedo;
	float specAmount = 0.06;
	float shininess = 40.0;
	float rimAmount = 0.0;

	if (material == MAT_GROUND) {
		vec2 p = worldPosition.xz;
		Ngeo = terrainNormal(p);
		vec3 T = normalize(vec3(1.0, 0.0, 0.0) - Ngeo * Ngeo.x);
		vec3 B = cross(Ngeo, T);
		vec2 n1 = texture(texSandNormal, p * 0.050).xy * 2.0 - 1.0;                 // fine grain / ripples
		vec2 n2 = texture(texSandNormal, p * 0.012 + vec2(0.31, 0.73)).xy * 2.0 - 1.0;   // larger ripples
		vec2 nxy = n1 * 0.45 + n2 * 0.9;
		N = normalize(Ngeo + (T * nxy.x + B * nxy.y) * 0.85);

		vec3 c1 = texture(texSand, p * 0.012).rgb;
		vec3 c2 = texture(texSand, p * 0.0043 + vec2(0.57, 0.21)).rgb;
		float patches = fbm(p * 0.0019);
		albedo = mix(c1, c2, 0.5) * mix(0.80, 1.20, patches);   // breaks up the visible tiling
		specAmount = 0.03; shininess = 16.0;
	} else if (material == MAT_ROCK) {
		vec3 w = pow(abs(Ngeo), vec3(4.0));
		w /= (w.x + w.y + w.z);
		vec3 cx = texture(texRock, worldPosition.zy * 0.013).rgb;
		vec3 cy = texture(texRock, worldPosition.xz * 0.013).rgb;
		vec3 cz = texture(texRock, worldPosition.xy * 0.013).rgb;
		albedo = (cx * w.x + cy * w.y + cz * w.z) * tint;
		specAmount = 0.05; shininess = 24.0;
	} else if (material == MAT_CACTUS) {
		albedo = texture(texCactus, uv).rgb * tint;
		specAmount = 0.10; shininess = 28.0;
		rimAmount = 0.15;
	} else {
		albedo = srgbToLinear(baseColor) * tint;
		specAmount = 0.12; shininess = 48.0;
		rimAmount = 0.30;
	}

	vec3 V = normalize(cameraPos - worldPosition);
	float NdotL = max(dot(N, sunDir), 0.0);

	// ----- plain lighting (ray tracing off, or too far from the characters) -----
	float sunVis = 1.0;
	vec3 indirect = hemisphereAmbient(N);

	float rtWeight = 0.0;
	if (rtQuality > 0) {
		rtWeight = 1.0 - smoothstep(700.0, 1100.0, length(worldPosition.xz - rtCenter.xz));
	}

	if (rtWeight > 0.0) {
		vec3 ro = worldPosition + Ngeo * 1.0;

		// Per-pixel rotation of the sample pattern (interleaved gradient noise)
		float ign = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));

		// ---- Direct light: analytic soft shadow of every capsule, the darkest one wins ----
		float vis = 1.0;
		if (NdotL > 0.0) {
			for (int i = 0; i < numCaps; ++i) {
				vis = min(vis, capsuleVisibility(ro, sunDir, capA[i], capB[i]));
				if (vis <= 0.001) break;
			}
		}
		sunVis = mix(1.0, vis, rtWeight);

		// ---- Indirect light: cosine-weighted rays over the hemisphere (one bounce) ----
		int nG = (rtQuality == 1) ? 4 : ((rtQuality == 2) ? 8 : 16);
		vec3 TN = normalize(abs(Ngeo.y) < 0.99 ? cross(Ngeo, vec3(0.0, 1.0, 0.0)) : cross(Ngeo, vec3(1.0, 0.0, 0.0)));
		vec3 BN = cross(Ngeo, TN);
		vec3 gi = vec3(0.0);
		for (int i = 0; i < nG; ++i) {
			float u = (float(i) + 0.5) / float(nG);
			float a = float(i) * 2.399963 + ign * 6.2831853;
			float r = sqrt(u);
			vec3 d = normalize(TN * (r * cos(a)) + BN * (r * sin(a)) + Ngeo * sqrt(1.0 - u));

			Hit h;
			if (traceNearest(ro, d, h)) {
				// Light leaving the surface we hit (colour bleeding)
				vec3 hitLight = sunColor * max(dot(h.n, sunDir), 0.0) * 0.8 + hemisphereAmbient(h.n);
				gi += h.albedo * hitLight;
			} else if (d.y < 0.0) {
				gi += groundRadiance();          // nothing in the way: it hits the sand
			} else {
				gi += skyAmbient(d);             // nothing in the way: it sees the sky
			}
		}
		gi /= float(nG);
		indirect = mix(indirect, gi, rtWeight);
	}

	vec3 color = albedo * (sunColor * NdotL * sunVis + indirect);

	// Sun highlight (Blinn-Phong) and a faint sky rim light
	vec3 H = normalize(V + sunDir);
	float spec = pow(max(dot(N, H), 0.0), shininess) * specAmount * sunVis * step(0.0001, NdotL);
	color += sunColor * spec;
	float rim = pow(1.0 - max(dot(N, V), 0.0), 3.0);
	color += skyAmbient(N) * albedo * rim * rimAmount;

	// Atmospheric haze: fades into the same colour as the horizon of the sky
	vec3 viewDir = normalize(worldPosition - cameraPos);
	float dist = length(cameraPos - worldPosition);
	float fog = 1.0 - exp(-dist * dist * fogDensity * fogDensity);
	vec3 fogColor = skyGradient(normalize(vec3(viewDir.x, max(viewDir.y, 0.0), viewDir.z)), sunDir);
	color = mix(color, fogColor, fog);

	finalColor = vec4(toSRGB(acesFilm(color * EXPOSURE)), 1.0);
}
