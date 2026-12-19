#version 330 core
in vec3 worldPosition;
in vec3 worldNormal;
in vec3 baseColor;
out vec4 finalColor;

#define MAX_SPHERES 32
#define MAX_BOXES 24

uniform sampler2D tex;
uniform int useTexture;
uniform float uvScale;
uniform vec3 tint;
uniform vec3 cameraPos;
uniform vec3 fogColor;

uniform vec3 sunDir;      // direction towards the sun
uniform vec3 sunColor;
uniform vec3 rtCenter;    // ray tracing is done around this point (the characters)
uniform int rtQuality;

uniform int numSpheres;
uniform vec4 sphereData[MAX_SPHERES];
uniform vec3 sphereColor[MAX_SPHERES];
uniform int numBoxes;
uniform vec3 boxMin[MAX_BOXES];
uniform vec3 boxMax[MAX_BOXES];
uniform vec3 boxColor[MAX_BOXES];

const vec3 sandAlbedo = vec3(0.78, 0.65, 0.42);
const float sunRadius = 0.05;   // angular size of the sun (bigger = softer shadows)

// ----- sky and ambient light -----
vec3 skyRadiance(vec3 d) {
	float t = pow(clamp(d.y, 0.0, 1.0), 0.6);
	return mix(vec3(0.62, 0.72, 0.85), vec3(0.28, 0.45, 0.80), t);
}

// Cheap hemisphere ambient: blue from above, warm sand bounce from below
vec3 hemisphereAmbient(vec3 n) {
	return mix(vec3(0.45, 0.37, 0.24), vec3(0.50, 0.62, 0.80), clamp(n.y * 0.5 + 0.5, 0.0, 1.0));
}

// ----- ray / primitive intersections -----
float hitSphere(vec3 ro, vec3 rd, vec4 s) {
	vec3 oc = ro - s.xyz;
	float b = dot(oc, rd);
	float c = dot(oc, oc) - s.w * s.w;
	if (c < 0.0) return -1.0;        // origin inside this proxy: ignore it (avoids self-shadowing)
	float h = b * b - c;
	if (h < 0.0) return -1.0;
	float t = -b - sqrt(h);
	return t > 0.0 ? t : -1.0;
}

float hitBox(vec3 ro, vec3 rd, vec3 bmin, vec3 bmax) {
	vec3 r = vec3(abs(rd.x) < 1e-6 ? 1e-6 : rd.x,
				  abs(rd.y) < 1e-6 ? 1e-6 : rd.y,
				  abs(rd.z) < 1e-6 ? 1e-6 : rd.z);
	vec3 inv = 1.0 / r;
	vec3 t0 = (bmin - ro) * inv;
	vec3 t1 = (bmax - ro) * inv;
	vec3 tmin = min(t0, t1);
	vec3 tmax = max(t0, t1);
	float tn = max(max(tmin.x, tmin.y), tmin.z);
	float tf = min(min(tmax.x, tmax.y), tmax.z);
	if (tn > tf || tf < 0.0) return -1.0;
	return tn > 0.0 ? tn : -1.0;
}

vec3 boxNormal(vec3 p, vec3 bmin, vec3 bmax) {
	vec3 c = (bmin + bmax) * 0.5;
	vec3 h = (bmax - bmin) * 0.5;
	vec3 d = (p - c) / h;
	vec3 ad = abs(d);
	if (ad.x > ad.y && ad.x > ad.z) return vec3(sign(d.x), 0.0, 0.0);
	if (ad.y > ad.z) return vec3(0.0, sign(d.y), 0.0);
	return vec3(0.0, 0.0, sign(d.z));
}

// Shadow ray: does anything block the ray?
bool occluded(vec3 ro, vec3 rd) {
	for (int i = 0; i < numSpheres; ++i) {
		if (hitSphere(ro, rd, sphereData[i]) > 0.0) return true;
	}
	for (int i = 0; i < numBoxes; ++i) {
		if (hitBox(ro, rd, boxMin[i], boxMax[i]) > 0.0) return true;
	}
	return false;
}

struct Hit {
	float t;
	vec3 n;
	vec3 albedo;
};

// GI ray: find the nearest thing the ray hits (spheres, boxes, or the ground plane)
bool traceNearest(vec3 ro, vec3 rd, out Hit h) {
	h.t = 1e20;
	h.n = vec3(0.0, 1.0, 0.0);
	h.albedo = vec3(0.0);
	bool found = false;

	for (int i = 0; i < numSpheres; ++i) {
		float t = hitSphere(ro, rd, sphereData[i]);
		if (t > 0.0 && t < h.t) {
			h.t = t;
			h.n = normalize(ro + rd * t - sphereData[i].xyz);
			h.albedo = sphereColor[i];
			found = true;
		}
	}
	for (int i = 0; i < numBoxes; ++i) {
		float t = hitBox(ro, rd, boxMin[i], boxMax[i]);
		if (t > 0.0 && t < h.t) {
			h.t = t;
			h.n = boxNormal(ro + rd * t, boxMin[i], boxMax[i]);
			h.albedo = boxColor[i];
			found = true;
		}
	}
	// The sand: rays heading down from above the ground bounce warm light back up
	if (rd.y < -1e-4 && ro.y > 0.0) {
		float t = -ro.y / rd.y;
		if (t < h.t) {
			h.t = t;
			h.n = vec3(0.0, 1.0, 0.0);
			h.albedo = sandAlbedo;
			found = true;
		}
	}
	return found;
}

void main() {
	vec3 base = baseColor * tint;
	if (useTexture == 1) {
		base = texture(tex, worldPosition.xz * uvScale).rgb * tint;
	}

	vec3 N = normalize(worldNormal);
	float NdotL = max(dot(N, sunDir), 0.0);

	// Plain lighting (used when ray tracing is off or too far from the characters)
	vec3 radiance = sunColor * NdotL + hemisphereAmbient(N);

	float rtWeight = 0.0;
	if (rtQuality > 0) {
		rtWeight = 1.0 - smoothstep(600.0, 900.0, length(worldPosition.xz - rtCenter.xz));
	}

	if (rtWeight > 0.0) {
		vec3 ro = worldPosition + N * 1.0;

		// Per-pixel rotation of the sample pattern (interleaved gradient noise)
		float ign = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));

		// ---- Direct light: soft shadows by tracing rays through the sun's disc ----
		vec3 direct = vec3(0.0);
		if (NdotL > 0.0) {
			int nS = (rtQuality == 1) ? 3 : ((rtQuality == 2) ? 6 : 12);
			vec3 T = normalize(abs(sunDir.y) < 0.99 ? cross(sunDir, vec3(0.0, 1.0, 0.0)) : cross(sunDir, vec3(1.0, 0.0, 0.0)));
			vec3 B = cross(sunDir, T);
			float vis = 0.0;
			for (int i = 0; i < nS; ++i) {
				float a = float(i) * 2.399963 + ign * 6.2831853;
				float r = sqrt((float(i) + 0.5) / float(nS)) * sunRadius;
				vec3 d = normalize(sunDir + (T * cos(a) + B * sin(a)) * r);
				if (!occluded(ro, d)) vis += 1.0;
			}
			vis /= float(nS);
			direct = sunColor * NdotL * vis;
		}

		// ---- Indirect light: cosine-weighted rays over the hemisphere (one bounce) ----
		int nG = (rtQuality == 1) ? 4 : ((rtQuality == 2) ? 8 : 16);
		vec3 TN = normalize(abs(N.y) < 0.99 ? cross(N, vec3(0.0, 1.0, 0.0)) : cross(N, vec3(1.0, 0.0, 0.0)));
		vec3 BN = cross(N, TN);
		vec3 gi = vec3(0.0);
		for (int i = 0; i < nG; ++i) {
			float u = (float(i) + 0.5) / float(nG);
			float a = float(i) * 2.399963 + ign * 6.2831853;
			float r = sqrt(u);
			vec3 d = normalize(TN * (r * cos(a)) + BN * (r * sin(a)) + N * sqrt(1.0 - u));

			Hit h;
			if (traceNearest(ro, d, h)) {
				// Light leaving the surface we hit: sun + ambient, tinted by its colour (colour bleeding)
				vec3 hitLight = sunColor * max(dot(h.n, sunDir), 0.0) * 0.8 + hemisphereAmbient(h.n);
				gi += h.albedo * hitLight;
			} else {
				gi += skyRadiance(d);
			}
		}
		gi /= float(nG);

		radiance = mix(radiance, direct + gi, rtWeight);
	}

	vec3 color = base * radiance;

	// Soft tone mapping so bright surfaces don't clip
	color = vec3(1.0) - exp(-1.3 * color);

	// Distance fog
	float dist = length(cameraPos - worldPosition);
	float fog = smoothstep(500.0, 1600.0, dist);
	color = mix(color, fogColor, fog);

	finalColor = vec4(color, 1.0);
}