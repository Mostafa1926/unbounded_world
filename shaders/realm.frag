#version 330 core

in vec3 worldPosition;
in vec3 worldNormal;
in vec3 baseColor;
in vec2 uv;

layout(location = 0) out vec4 finalColor;       // HDR scene colour (linear)
layout(location = 1) out vec4 viewNormalOut;    // view-space normal (xyz) + SSAO mask (w)

// ---------------------------------------------------------------------------
// Must match the C++ side
// ---------------------------------------------------------------------------
#define MAX_CAPSULES 48

#define MAT_VERTEX   0
#define MAT_GROUND   1
#define MAT_ROCK     2
#define MAT_CACTUS   3
#define MAT_EMISSIVE 4
#define MAT_GLTF     5
#define MAT_ICE      6

#define KIND_OPAQUE   0
#define KIND_EMISSIVE 1
#define KIND_ICE      2

uniform int shadowPass;
uniform int material;
uniform vec3 tint;
uniform float time;

uniform mat4 VIEW;
uniform mat4 VP;
uniform vec2 screenSize;

uniform sampler2D texGround0;
uniform sampler2D texGround1;
uniform sampler2D texGround2;
uniform sampler2D texGround3;
uniform sampler2D texGround4;
uniform sampler2D texRock;
uniform sampler2D texCactus;
uniform sampler2D texAlbedo;
uniform int hasAlbedoTex;
uniform sampler2D texBg;           // copy of the scene taken before the ice is drawn

// ---------------------------------------------------------------------------
// Two-Level Triangle BVH (GL_TEXTURE_BUFFER / GL_RGBA32F, OpenGL 3.3 Core)
//   texBlasNodes : 2 vec4s/node -> [aabbMin.xyz, leftOrFirstTri], [aabbMax.xyz, triCount]
//   texBlasTris  : 3 vec4s/tri  -> [v0.xyz, 0], [e1.xyz, 0], [e2.xyz, 0]
//   texTlasNodes : 2 vec4s/node -> [aabbMin.xyz, leftOrFirstInst], [aabbMax.xyz, instCount]
//   texInstances : 4 vec4s/inst -> invModel rows 0..2, [blasRootNode, kind, ownerId, 0]
// ---------------------------------------------------------------------------
uniform samplerBuffer texBlasNodes;
uniform samplerBuffer texBlasTris;
uniform samplerBuffer texTlasNodes;
uniform samplerBuffer texInstances;
uniform int tlasNodeCount;

uniform vec2 realmCenter[5];
uniform vec3 realmGroundColor[5];

uniform vec3 cameraPos;
uniform vec3 sunDir;
uniform vec3 sunColor;
uniform vec3 skyHorizon;
uniform vec3 skyZenith;
uniform vec3 groundBounce;
uniform float fogDensity;

// ---------------------------------------------------------------------------
// Round-cone proxies (used for noise-free cone-traced diffuse GI, emissive
// light sources, and two-interface ice refraction)
// ---------------------------------------------------------------------------
uniform vec3 rtCenter;
uniform int rtQuality;       // 0 off, 1 low, 2 medium, 3 high
uniform int drawOwnerId;
uniform int numCaps;
uniform vec4 capA[MAX_CAPSULES];
uniform vec4 capB[MAX_CAPSULES];
uniform vec4 capColor[MAX_CAPSULES];

const float REALM_BLEND  = 350.0;
const float SUN_RADIUS   = 0.022;    // angular radius of the sun disk for soft shadows
const float SKY_GI_GAIN  = 0.40;     // strength of the sky light
const float BOUNCE_GAIN  = 0.65;     // strength of light bounced off other surfaces
const float GI_MAX_DIST  = 420.0;    // diffuse bounces only look this far
const vec3  ICE_IOR      = vec3(1.295, 1.310, 1.330);   // red, green, blue (dispersion)

int capKind(int i)  { return int(capColor[i].a * 0.01 + 0.001); }
int capOwner(int i) { return int(capColor[i].a + 0.5) - 100 * capKind(i); }

vec3 srgbToLinear(vec3 c) { return pow(max(c, vec3(0.0)), vec3(2.2)); }

float hash12(vec2 p) {
	vec3 p3 = fract(vec3(p.xyx) * 0.1031);
	p3 += dot(p3, p3.yzx + 33.33);
	return fract((p3.x + p3.y) * p3.z);
}

// Interleaved Gradient Noise: low-discrepancy per-pixel rotation for Vogel-disk sun sampling
float ign(vec2 p) {
	return fract(52.9829189 * fract(dot(p, vec2(0.06711056, 0.00583715))));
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

// ---------------------------------------------------------------------------
// Realm blending (ground colour / texture)
// ---------------------------------------------------------------------------
vec3 groundTex(sampler2D t, vec2 p) {
	vec3 a = texture(t, p * 0.014).rgb;
	vec3 b = texture(t, p * 0.0047 + vec2(0.57, 0.21)).rgb;
	return mix(a, b, 0.45);
}

void realmWeights(vec2 p, out float w[5]) {
	float d[5];
	float dmin = 1e30;
	for (int i = 0; i < 5; ++i) {
		d[i] = distance(p, realmCenter[i]);
		dmin = min(dmin, d[i]);
	}
	float sum = 0.0;
	for (int i = 0; i < 5; ++i) { w[i] = exp(-(d[i] - dmin) / REALM_BLEND); sum += w[i]; }
	for (int i = 0; i < 5; ++i) w[i] /= sum;
}

vec3 evalGroundColor(vec2 p) {
	float w[5];
	realmWeights(p, w);
	vec3 c = vec3(0.0);
	for (int i = 0; i < 5; ++i) c += w[i] * realmGroundColor[i];
	return c;
}

// ---------------------------------------------------------------------------
// Sky / environment (same colours as sky.frag, so reflections and fog match the sky)
// ---------------------------------------------------------------------------
vec3 skyGradient(vec3 d) {
	float t = pow(clamp(d.y, 0.0, 1.0), 0.45);
	return mix(skyHorizon, skyZenith, t);
}

vec3 sunGlow(vec3 d) {
	float s = max(dot(d, sunDir), 0.0);
	return sunColor * (0.04 * pow(s, 6.0) + 0.30 * pow(s, 60.0));
}

vec3 hemisphereAmbient(vec3 n) {
	vec3 skyAvg = mix(skyHorizon, skyZenith, 0.70) * SKY_GI_GAIN;
	return mix(groundBounce, skyAvg, clamp(n.y * 0.5 + 0.5, 0.0, 1.0));
}

vec3 groundLit(vec3 albedo) {
	return albedo * (sunColor * max(sunDir.y, 0.0) * 0.85 + hemisphereAmbient(vec3(0.0, 1.0, 0.0))) * BOUNCE_GAIN;
}

vec3 environment(vec3 d, vec3 groundAlbedo) {
	vec3 sky = skyGradient(d) + sunGlow(d);
	float s = dot(d, sunDir);
	sky += sunColor * 4.0 * smoothstep(0.99955, 0.99975, s);
	float k = smoothstep(0.02, -0.12, d.y);
	return mix(sky, groundLit(groundAlbedo), k);
}

// ---------------------------------------------------------------------------
// Real Triangle BVH Ray Tracing (Two-Level TLAS + BLAS)
// ---------------------------------------------------------------------------
vec3 safeInvDir(vec3 d) {
	return vec3(
		abs(d.x) > 1e-8 ? 1.0 / d.x : (d.x >= 0.0 ? 1e8 : -1e8),
		abs(d.y) > 1e-8 ? 1.0 / d.y : (d.y >= 0.0 ? 1e8 : -1e8),
		abs(d.z) > 1e-8 ? 1.0 / d.z : (d.z >= 0.0 ? 1e8 : -1e8)
	);
}

float hitAABB(vec3 ro, vec3 invRd, vec3 bmin, vec3 bmax, float tMax) {
	vec3 t0 = (bmin - ro) * invRd;
	vec3 t1 = (bmax - ro) * invRd;
	vec3 tmin = min(t0, t1);
	vec3 tmax = max(t0, t1);
	float tNear = max(max(tmin.x, tmin.y), max(tmin.z, 0.0));
	float tFar  = min(min(tmax.x, tmax.y), min(tmax.z, tMax));
	return (tFar >= tNear) ? tNear : 1e30;
}

bool hitTriangle(vec3 ro, vec3 rd, vec3 v0, vec3 e1, vec3 e2, float tMin, float tMax) {
	vec3 pvec = cross(rd, e2);
	float det = dot(e1, pvec);
	if (abs(det) < 1e-7) return false;
	float invDet = 1.0 / det;
	vec3 tvec = ro - v0;
	float u = dot(tvec, pvec) * invDet;
	if (u < 0.0 || u > 1.0) return false;
	vec3 qvec = cross(tvec, e1);
	float v = dot(rd, qvec) * invDet;
	if (v < 0.0 || u + v > 1.0) return false;
	float t = dot(e2, qvec) * invDet;
	return (t > tMin && t < tMax);
}

// Returns 0.0 on any triangle hit inside this BLAS, 1.0 if clear
float bvhTraceBlas(vec3 ro, vec3 rd, int rootNode, float maxDist) {
	vec3 invRd = safeInvDir(rd);

	vec4 rn0 = texelFetch(texBlasNodes, rootNode * 2);
	vec4 rn1 = texelFetch(texBlasNodes, rootNode * 2 + 1);
	if (hitAABB(ro, invRd, rn0.xyz, rn1.xyz, maxDist) > 1e29) return 1.0;

	int stack[32];
	int sp = 0;
	stack[sp++] = rootNode;

	while (sp > 0) {
		int idx = stack[--sp];
		vec4 n0 = texelFetch(texBlasNodes, idx * 2);
		vec4 n1 = texelFetch(texBlasNodes, idx * 2 + 1);
		int count = int(n1.w + 0.5);
		int leftOrFirst = int(n0.w + 0.5);

		if (count > 0) {
			for (int i = 0; i < count; ++i) {
				int tb = (leftOrFirst + i) * 3;
				vec3 v0 = texelFetch(texBlasTris, tb).xyz;
				vec3 e1 = texelFetch(texBlasTris, tb + 1).xyz;
				vec3 e2 = texelFetch(texBlasTris, tb + 2).xyz;
				if (hitTriangle(ro, rd, v0, e1, e2, 0.05, maxDist)) {
					return 0.0;
				}
			}
		} else {
			int left  = leftOrFirst;
			int right = leftOrFirst + 1;
			vec4 l0 = texelFetch(texBlasNodes, left * 2);
			vec4 l1 = texelFetch(texBlasNodes, left * 2 + 1);
			vec4 r0 = texelFetch(texBlasNodes, right * 2);
			vec4 r1 = texelFetch(texBlasNodes, right * 2 + 1);
			float dL = hitAABB(ro, invRd, l0.xyz, l1.xyz, maxDist);
			float dR = hitAABB(ro, invRd, r0.xyz, r1.xyz, maxDist);

			// Visit nearer child first so shadow rays terminate early
			if (dL < dR) {
				if (dR < 1e29 && sp < 31) stack[sp++] = right;
				if (dL < 1e29 && sp < 31) stack[sp++] = left;
			} else {
				if (dL < 1e29 && sp < 31) stack[sp++] = left;
				if (dR < 1e29 && sp < 31) stack[sp++] = right;
			}
		}
	}
	return 1.0;
}

// Trace a single shadow ray against the entire world TLAS (props + animated characters)
float bvhTraceShadow(vec3 ro, vec3 rd, float maxDist) {
	if (tlasNodeCount <= 0) return 1.0;
	vec3 invRd = safeInvDir(rd);

	vec4 rn0 = texelFetch(texTlasNodes, 0);
	vec4 rn1 = texelFetch(texTlasNodes, 1);
	if (hitAABB(ro, invRd, rn0.xyz, rn1.xyz, maxDist) > 1e29) return 1.0;

	float vis = 1.0;
	int stack[32];
	int sp = 0;
	stack[sp++] = 0;

	while (sp > 0) {
		int idx = stack[--sp];
		vec4 n0 = texelFetch(texTlasNodes, idx * 2);
		vec4 n1 = texelFetch(texTlasNodes, idx * 2 + 1);
		int count = int(n1.w + 0.5);
		int leftOrFirst = int(n0.w + 0.5);

		if (count > 0) {
			for (int i = 0; i < count; ++i) {
				int ib = (leftOrFirst + i) * 4;
				vec4 meta = texelFetch(texInstances, ib + 3);
				int kind = int(meta.y + 0.5);
				if (kind == KIND_EMISSIVE) continue;
				if (kind == KIND_ICE && vis <= 0.501) continue;

				vec4 r0 = texelFetch(texInstances, ib);
				vec4 r1 = texelFetch(texInstances, ib + 1);
				vec4 r2 = texelFetch(texInstances, ib + 2);
				vec3 oRo = vec3(dot(r0, vec4(ro, 1.0)), dot(r1, vec4(ro, 1.0)), dot(r2, vec4(ro, 1.0)));
				vec3 oRd = vec3(dot(r0.xyz, rd),        dot(r1.xyz, rd),        dot(r2.xyz, rd));
				int blasRoot = int(meta.x + 0.5);

				if (bvhTraceBlas(oRo, oRd, blasRoot, maxDist) < 0.5) {
					if (kind == KIND_ICE) {
						vis = min(vis, 0.50);
					} else {
						return 0.0;
					}
				}
			}
		} else {
			int left  = leftOrFirst;
			int right = leftOrFirst + 1;
			vec4 l0 = texelFetch(texTlasNodes, left * 2);
			vec4 l1 = texelFetch(texTlasNodes, left * 2 + 1);
			vec4 r0 = texelFetch(texTlasNodes, right * 2);
			vec4 r1 = texelFetch(texTlasNodes, right * 2 + 1);
			float dL = hitAABB(ro, invRd, l0.xyz, l1.xyz, maxDist);
			float dR = hitAABB(ro, invRd, r0.xyz, r1.xyz, maxDist);

			if (dL < dR) {
				if (dR < 1e29 && sp < 31) stack[sp++] = right;
				if (dL < 1e29 && sp < 31) stack[sp++] = left;
			} else {
				if (dL < 1e29 && sp < 31) stack[sp++] = left;
				if (dR < 1e29 && sp < 31) stack[sp++] = right;
			}
		}
	}
	return vis;
}

// Soft area-sun shadows via Vogel-disk jittered triangle rays
float bvhSunShadow(vec3 ro, int quality) {
	if (quality <= 1) {
		return bvhTraceShadow(ro, sunDir, 2200.0);
	}
	int nSamples = (quality == 2) ? 4 : 8;
	vec3 sunT = normalize(abs(sunDir.y) < 0.99 ? cross(sunDir, vec3(0.0, 1.0, 0.0)) : cross(sunDir, vec3(1.0, 0.0, 0.0)));
	vec3 sunB = cross(sunDir, sunT);
	float jitter = ign(gl_FragCoord.xy) * 6.2831853;

	float acc = 0.0;
	for (int s = 0; s < nSamples; ++s) {
		float r = sqrt((float(s) + 0.5) / float(nSamples)) * SUN_RADIUS;
		float phi = float(s) * 2.3999632 + jitter;
		vec3 dir = normalize(sunDir + (sunT * cos(phi) + sunB * sin(phi)) * r);
		acc += bvhTraceShadow(ro, dir, 2200.0);
	}
	return acc / float(nSamples);
}

// ---------------------------------------------------------------------------
// Ray / round-cone intersection (used for GI, ice refraction, and fallback)
// ---------------------------------------------------------------------------
bool intersectRoundCone(vec3 ro, vec3 rd, vec4 A, vec4 B,
						out float tNear, out float tFar, out vec3 nNear, out vec3 nFar) {
	vec3 pa = A.xyz;
	float ra = A.w;
	float rb = B.w;
	vec3 ba = B.xyz - pa;
	float L = length(ba);
	vec3 w = ro - pa;

	tNear = 1e20; tFar = -1e20;
	nNear = vec3(0.0, 1.0, 0.0); nFar = nNear;

	vec3 mid = pa + 0.5 * ba;
	float R = 0.5 * L + max(ra, rb);
	vec3 m = ro - mid;
	float bq = dot(m, rd);
	float cq = dot(m, m) - R * R;
	if (cq > 0.0 && bq > 0.0) return false;
	if (bq * bq - cq < 0.0) return false;

	if (L > 1e-3) {
		vec3 u = ba / L;
		float s = clamp((ra - rb) / L, -0.95, 0.95);
		float c2 = 1.0 - s * s;
		float cphi = sqrt(c2);
		float u0 = dot(w, u), ud = dot(rd, u), wd = dot(w, rd), ww = dot(w, w);

		float qa = c2 - ud * ud;
		float qb = c2 * (wd - u0 * ud) + s * ud * (ra - s * u0);
		float qc = c2 * (ww - u0 * u0) - (ra - s * u0) * (ra - s * u0);
		float uMin = ra * s;
		float uMax = L + rb * s;

		float roots[2];
		int nRoots = 0;
		if (abs(qa) > 1e-6) {
			float disc = qb * qb - qa * qc;
			if (disc >= 0.0) {
				float sq = sqrt(disc);
				roots[0] = (-qb - sq) / qa;
				roots[1] = (-qb + sq) / qa;
				nRoots = 2;
			}
		} else if (abs(qb) > 1e-9) {
			roots[0] = -qc / (2.0 * qb);
			nRoots = 1;
		}
		for (int k = 0; k < nRoots; ++k) {
			float t = roots[k];
			float ut = u0 + t * ud;
			if (ut >= uMin && ut <= uMax) {
				vec3 p = ro + rd * t - pa;
				vec3 radial = p - u * dot(p, u);
				float rl = length(radial);
				radial = rl > 1e-5 ? radial / rl : vec3(0.0, 1.0, 0.0);
				vec3 n = radial * cphi + u * s;
				if (t < tNear) { tNear = t; nNear = n; }
				if (t > tFar)  { tFar = t;  nFar = n; }
			}
		}

		for (int side = 0; side < 2; ++side) {
			vec3 c = (side == 0) ? pa : B.xyz;
			float r = (side == 0) ? ra : rb;
			vec3 oc = ro - c;
			float b = dot(oc, rd);
			float cc = dot(oc, oc) - r * r;
			float h = b * b - cc;
			if (h >= 0.0) {
				float sq = sqrt(h);
				for (int k = 0; k < 2; ++k) {
					float t = (k == 0) ? (-b - sq) : (-b + sq);
					vec3 p = ro + rd * t;
					float ax = dot(p - pa, u);
					if ((side == 0 && ax <= uMin + 1e-4) || (side == 1 && ax >= uMax - 1e-4)) {
						vec3 n = (p - c) / r;
						if (t < tNear) { tNear = t; nNear = n; }
						if (t > tFar)  { tFar = t;  nFar = n; }
					}
				}
			}
		}
	} else {
		vec3 oc = ro - pa;
		float b = dot(oc, rd);
		float cc = dot(oc, oc) - ra * ra;
		float h = b * b - cc;
		if (h >= 0.0) {
			float sq = sqrt(h);
			tNear = -b - sq; tFar = -b + sq;
			nNear = (ro + rd * tNear - pa) / ra;
			nFar  = (ro + rd * tFar  - pa) / ra;
		}
	}
	return tNear <= tFar;
}

float rayConeGap(vec3 ro, vec3 rd, vec4 A, vec4 B,
				 out float tHit, out float tRaw, out vec3 nrm, out bool inside) {
	vec3 pa = A.xyz;
	vec3 ba = B.xyz - pa;
	float baba = dot(ba, ba);
	vec3 oa = ro - pa;

	float h0 = baba > 1e-6 ? clamp(dot(oa, ba) / baba, 0.0, 1.0) : 0.0;
	inside = length(oa - ba * h0) < mix(A.w, B.w, h0);

	float bard = dot(ba, rd);
	float baoa = dot(ba, oa);
	float rdoa = dot(rd, oa);
	float den = baba - bard * bard;
	float s = (den > 1e-4 * baba) ? clamp((baoa - bard * rdoa) / den, 0.0, 1.0) : h0;
	float t = max(dot(pa + ba * s - ro, rd), 0.0);
	s = baba > 1e-6 ? clamp(dot(ro + rd * t - pa, ba) / baba, 0.0, 1.0) : 0.0;
	vec3 q = pa + ba * s;
	tRaw = dot(q - ro, rd);
	t = max(tRaw, 0.0);
	vec3 dv = ro + rd * t - q;
	float dist = length(dv);
	tHit = t;
	nrm = dist > 1e-4 ? dv / dist : vec3(0.0, 1.0, 0.0);
	return dist - mix(A.w, B.w, s);
}

float shapeVisibility(vec3 ro, vec3 rd, vec4 A, vec4 B) {
	float t, tRaw; vec3 n; bool inside;
	float gap = rayConeGap(ro, rd, A, B, t, tRaw, n, inside);
	if (inside) return 0.0;
	if (tRaw <= 0.0) return 1.0;
	float w = SUN_RADIUS * max(t, 2.5);
	return smoothstep(-w, w, gap);
}

// ---------------------------------------------------------------------------
// Hit shading + nearest hit (used for mirror reflections and refracted rays)
// ---------------------------------------------------------------------------
struct Hit {
	float t;
	vec3 n;
	vec3 albedo;
	int kind;
	bool ground;
};

vec3 shadeHit(Hit h) {
	if (h.kind == KIND_EMISSIVE) {
		float flick = 0.90 + 0.10 * sin(time * 5.0 + h.t * 0.05);
		return h.albedo * 3.0 * flick;
	}
	vec3 direct = sunColor * max(dot(h.n, sunDir), 0.0) * 0.85;
	vec3 col = h.albedo * (direct + hemisphereAmbient(h.n));
	if (h.kind == KIND_ICE) col = mix(col, vec3(0.55, 0.82, 0.98), 0.35);
	return col;
}

bool firstHit(vec3 ro, vec3 rd, int skipOwner, out Hit h) {
	h.t = 1e20;
	h.n = vec3(0.0, 1.0, 0.0);
	h.albedo = vec3(0.0);
	h.kind = KIND_OPAQUE;
	h.ground = false;
	bool found = false;

	for (int i = 0; i < numCaps; ++i) {
		if (skipOwner > 0 && capOwner(i) == skipOwner) continue;
		float t0, t1; vec3 n0, n1;
		if (!intersectRoundCone(ro, rd, capA[i], capB[i], t0, t1, n0, n1)) continue;
		if (t0 > 1e-3 && t0 < h.t) {
			h.t = t0; h.n = n0; h.albedo = capColor[i].rgb; h.kind = capKind(i);
			found = true;
		}
	}
	if (rd.y < -1e-4 && ro.y > 0.2) {
		float tg = -ro.y / rd.y;
		if (tg > 0.0 && tg < h.t) {
			h.t = tg; h.n = vec3(0.0, 1.0, 0.0);
			h.albedo = evalGroundColor((ro + rd * tg).xz);
			h.kind = KIND_OPAQUE; h.ground = true;
			found = true;
		}
	}
	return found;
}

vec3 radianceAlong(vec3 ro, vec3 rd, int skipOwner, vec3 groundAlbedo, out bool hitProxy) {
	Hit h;
	if (firstHit(ro, rd, skipOwner, h)) {
		hitProxy = !h.ground;
		return shadeHit(h);
	}
	hitProxy = false;
	return environment(rd, groundAlbedo);
}

// ---------------------------------------------------------------------------
// Diffuse interreflection by cone tracing
// ---------------------------------------------------------------------------
vec3 giSample(vec3 ro, vec3 d, float tanHalf, int owner, vec3 groundAlbedo) {
	vec3 sky = skyGradient(d) * SKY_GI_GAIN;
	vec3 env = mix(sky, groundLit(groundAlbedo), smoothstep(0.10, -0.10, d.y));

	float bestCov = 0.0;
	int bestI = -1;
	vec3 bestN = vec3(0.0, 1.0, 0.0);
	for (int i = 0; i < numCaps; ++i) {
		if (owner > 0 && capOwner(i) == owner) continue;
		if (capKind(i) == KIND_EMISSIVE) continue;
		float t, tRaw; vec3 n; bool inside;
		float gap = rayConeGap(ro, d, capA[i], capB[i], t, tRaw, n, inside);
		if (inside || tRaw <= 0.0 || t > GI_MAX_DIST) continue;
		float w = tanHalf * max(t, 3.0);
		float cov = 1.0 - smoothstep(-w, w, gap);
		if (cov > bestCov) { bestCov = cov; bestI = i; bestN = n; }
	}
	if (bestI >= 0) {
		Hit h;
		h.t = 0.0; h.n = bestN; h.albedo = capColor[bestI].rgb; h.kind = capKind(bestI); h.ground = false;
		env = mix(env, shadeHit(h) * BOUNCE_GAIN, bestCov);
	}
	return env;
}

// Light from lava / fire objects with real triangle BVH shadows
vec3 emissiveLight(vec3 ro, vec3 N, int owner) {
	vec3 sum = vec3(0.0);
	for (int i = 0; i < numCaps; ++i) {
		if (capKind(i) != KIND_EMISSIVE) continue;
		vec3 pa = capA[i].xyz;
		vec3 ba = capB[i].xyz - pa;
		float baba = dot(ba, ba);
		float k = baba > 1e-6 ? clamp(dot(ro - pa, ba) / baba, 0.0, 1.0) : 0.0;
		vec3 lp = pa + ba * k + vec3(0.0, mix(capA[i].w, capB[i].w, k) * 0.35, 0.0);
		vec3 toL = lp - ro;
		float distL = length(toL);
		if (distL > 420.0) continue;
		vec3 lDir = toL / max(distL, 0.001);
		float lam = max(dot(N, lDir), 0.0);
		if (lam <= 0.0) continue;

		float vis = 1.0;
		if (tlasNodeCount > 0) {
			vis = bvhTraceShadow(ro, lDir, distL);
		} else {
			for (int j = 0; j < numCaps; ++j) {
				if (j == i || capKind(j) == KIND_EMISSIVE) continue;
				if (owner > 0 && capOwner(j) == owner) continue;
				float t, tRaw; vec3 n; bool inside;
				float gap = rayConeGap(ro, lDir, capA[j], capB[j], t, tRaw, n, inside);
				if (tRaw <= 0.0 || t >= distL) continue;
				vis = min(vis, smoothstep(-0.06 * t, 0.06 * t, gap));
			}
		}

		float atten = 1.0 / (1.0 + (distL * distL) / 9500.0);
		float fade = 1.0 - smoothstep(260.0, 420.0, distL);
		float flick = 0.90 + 0.10 * sin(time * 6.0 + pa.x * 0.05);
		sum += capColor[i].rgb * (2.4 * lam * atten * fade * flick * vis);
	}
	return sum;
}

// ---------------------------------------------------------------------------
// Two-interface dispersive ice refraction
// ---------------------------------------------------------------------------
bool iceExit(vec3 p, vec3 dir, int owner, float ior,
			 out vec3 pOut, out vec3 dOut, out float pathLen, out bool hitGround) {
	pathLen = 0.0;
	hitGround = false;
	pOut = p; dOut = dir;
	vec3 pos = p + dir * 1.0;
	vec3 d = dir;

	for (int bounce = 0; bounce < 3; ++bounce) {
		float tExit = 0.0;
		vec3 nExit = vec3(0.0, 1.0, 0.0);
		bool found = false;
		for (int pass = 0; pass < 3; ++pass) {
			bool extended = false;
			for (int i = 0; i < numCaps; ++i) {
				if (capKind(i) != KIND_ICE || capOwner(i) != owner) continue;
				float t0, t1; vec3 n0, n1;
				if (intersectRoundCone(pos, d, capA[i], capB[i], t0, t1, n0, n1)) {
					if (t0 <= tExit + 1.5 && t1 > tExit + 0.05) { tExit = t1; nExit = n1; extended = true; found = true; }
				}
			}
			if (!extended) break;
		}
		if (!found) return bounce > 0;

		if (d.y < -1e-4) {
			float tg = -pos.y / d.y;
			if (tg > 0.0 && tg < tExit) {
				pOut = pos + d * tg; dOut = d; pathLen += tg; hitGround = true;
				return true;
			}
		}

		pos += d * tExit;
		pathLen += tExit;
		vec3 nIn = -nExit;
		vec3 r = refract(d, nIn, ior);
		if (dot(r, r) > 1e-6) {
			pOut = pos + nExit * 0.6;
			dOut = normalize(r);
			return true;
		}
		d = reflect(d, nIn);
		pos += nIn * 0.6;
	}
	pOut = pos; dOut = d;
	return true;
}

vec3 iceColor(vec3 P, vec3 N, vec3 V, float rtWeight, vec3 groundAlbedo) {
	if (dot(N, V) < 0.0) N = -N;

	vec3 facet = vec3(vnoise(P.xy * 0.05), vnoise(P.yz * 0.05), vnoise(P.xz * 0.05)) - 0.5;
	N = normalize(N + facet * 0.065);
	float NdotV = max(dot(N, V), 0.001);
	vec3 I = -V;
	int owner = drawOwnerId;

	const vec3 sigma = vec3(0.95, 0.30, 0.06) * 0.0042;

	vec3 refracted = vec3(0.0);
	float pathG = 0.0;
	for (int ch = 0; ch < 3; ++ch) {
		float ior = ICE_IOR[ch];
		vec3 Rin = refract(I, N, 1.0 / ior);

		float len = mix(45.0, 190.0, NdotV);
		vec3 dOut = Rin;
		vec3 target = P + Rin * len;
		vec3 rtCol = environment(Rin, groundAlbedo);
		float bgWeight = 0.78;

		if (rtWeight > 0.0) {
			vec3 pe, de; float pl; bool gin;
			if (iceExit(P, Rin, owner, ior, pe, de, pl, gin)) {
				len = pl; dOut = de;
				if (gin) {
					target = pe;
					rtCol = groundLit(evalGroundColor(pe.xz));
					bgWeight = 0.9;
				} else {
					bool hitProxy;
					rtCol = radianceAlong(pe + de * 0.5, de, owner, groundAlbedo, hitProxy);
					target = pe + de * 260.0;
					bgWeight = hitProxy ? 0.45 : 0.85;
				}
			}
		}

		vec4 clip = VP * vec4(target, 1.0);
		vec2 suv = (clip.xy / max(clip.w, 0.001)) * 0.5 + 0.5;
		vec2 edge = min(suv, 1.0 - suv);
		float inScreen = smoothstep(0.0, 0.04, min(edge.x, edge.y)) * step(0.01, clip.w);
		vec3 bg = texture(texBg, clamp(suv, vec2(0.002), vec2(0.998))).rgb;

		vec3 c = mix(rtCol, bg, inScreen * bgWeight);
		refracted[ch] = c[ch] * exp(-len * sigma[ch]);
		if (ch == 1) pathG = len;
	}

	refracted += mix(vec3(0.55, 0.82, 1.0), skyHorizon, 0.35) * (1.0 - exp(-pathG * 0.010)) * 0.28;

	vec3 Rrefl = reflect(I, N);
	vec3 reflected = environment(Rrefl, groundAlbedo);
	if (rtWeight > 0.0) {
		bool hp;
		vec3 traced = radianceAlong(P + N * 1.5, Rrefl, owner, groundAlbedo, hp);
		reflected = mix(reflected, traced, rtWeight);
	}

	float fresnel = 0.03 + 0.97 * pow(1.0 - NdotV, 4.5);
	vec3 H = normalize(V + sunDir);
	float spec = pow(max(dot(N, H), 0.0), 180.0) * 3.8;
	float rim = pow(1.0 - NdotV, 3.0) * 0.48;

	vec3 col = mix(refracted, reflected, clamp(fresnel * 0.85 + 0.05, 0.0, 0.90));
	col += sunColor * spec + vec3(0.45, 0.86, 1.0) * rim;
	return col;
}

// ---------------------------------------------------------------------------
void main() {
	if (shadowPass == 1) {
		finalColor = vec4(0.01, 0.01, 0.03, 0.45);
		viewNormalOut = vec4(0.0);
		return;
	}

	vec3 N = normalize(worldNormal);
	if (!gl_FrontFacing && material != MAT_GROUND && material != MAT_ICE) N = -N;

	vec3 V = normalize(cameraPos - worldPosition);
	vec3 color;
	float aoMask = 1.0;

	float rtWeight = 0.0;
	if (rtQuality > 0) {
		rtWeight = 1.0 - smoothstep(950.0, 1500.0, length(worldPosition.xz - rtCenter.xz));
	}
	vec3 groundHere = evalGroundColor(worldPosition.xz);

	if (material == MAT_ICE) {
		aoMask = 0.0;
		if (dot(N, V) < 0.0) N = -N;
		color = iceColor(worldPosition, N, V, rtWeight, groundHere);
	} else {
		vec3 albedo;
		float specPower = 24.0;
		float specStrength = 0.10;

		if (material == MAT_GROUND) {
			N = vec3(0.0, 1.0, 0.0);
			vec2 p = worldPosition.xz;
			float w[5];
			realmWeights(p, w);
			albedo = vec3(0.0);
			if (w[0] > 0.003) albedo += w[0] * groundTex(texGround0, p);
			if (w[1] > 0.003) albedo += w[1] * groundTex(texGround1, p);
			if (w[2] > 0.003) albedo += w[2] * groundTex(texGround2, p);
			if (w[3] > 0.003) albedo += w[3] * groundTex(texGround3, p);
			if (w[4] > 0.003) albedo += w[4] * groundTex(texGround4, p);
			albedo *= mix(0.86, 1.12, vnoise(p * 0.0028));
			specStrength = 0.04;
		} else if (material == MAT_ROCK) {
			vec3 wt = pow(abs(N), vec3(4.0));
			wt /= (wt.x + wt.y + wt.z);
			vec3 cx = texture(texRock, worldPosition.zy * 0.013).rgb;
			vec3 cy = texture(texRock, worldPosition.xz * 0.013).rgb;
			vec3 cz = texture(texRock, worldPosition.xy * 0.013).rgb;
			albedo = (cx * wt.x + cy * wt.y + cz * wt.z) * tint;
			specStrength = 0.08;
		} else if (material == MAT_CACTUS) {
			albedo = texture(texCactus, uv).rgb * tint;
			specStrength = 0.12;
		} else if (material == MAT_GLTF) {
			albedo = baseColor * tint;
			if (hasAlbedoTex == 1) albedo *= texture(texAlbedo, uv).rgb;
			specPower = 32.0;
			specStrength = 0.28;
		} else {
			albedo = srgbToLinear(baseColor) * tint;
			specPower = 40.0;
			specStrength = 0.30;
		}

		if (material == MAT_EMISSIVE) {
			aoMask = 0.0;
			float flicker = 0.88 + 0.12 * sin(time * 6.0 + worldPosition.x * 0.07 + worldPosition.z * 0.05);
			color = albedo * 4.8 * flicker;
		} else {
			float NdotL = max(dot(N, sunDir), 0.0);
			float sunVis = 1.0;
			vec3 indirect = hemisphereAmbient(N);
			vec3 emissiveGI = vec3(0.0);

			if (rtWeight > 0.0 && (tlasNodeCount > 0 || numCaps > 0)) {
				// 1. Real triangle BVH soft sun shadows (with fallback to proxies if BVH empty)
				if (NdotL > 0.0) {
					float vis = 1.0;
					if (tlasNodeCount > 0) {
						float bias = (material == MAT_GROUND) ? 0.35 : 0.85;
						vec3 roShadow = worldPosition + N * bias + sunDir * 0.25;
						vis = bvhSunShadow(roShadow, rtQuality);
					} else {
						vec3 roCap = worldPosition + N * 1.2;
						for (int i = 0; i < numCaps; ++i) {
							if (drawOwnerId > 0 && capOwner(i) == drawOwnerId) continue;
							int kind = capKind(i);
							if (kind == KIND_EMISSIVE) continue;
							float cv = shapeVisibility(roCap, sunDir, capA[i], capB[i]);
							if (kind == KIND_ICE) cv = mix(0.50, 1.0, cv);
							vis = min(vis, cv);
							if (vis <= 0.005) break;
						}
					}
					sunVis = mix(1.0, vis, rtWeight);
				}

				// 2. One-bounce diffuse GI + shadowed emissive lights
				if (numCaps > 0) {
					vec3 roGI = worldPosition + N * 1.2;
					int nG = (rtQuality == 1) ? 4 : ((rtQuality == 2) ? 8 : 14);
					float cosCone = 1.0 - 1.0 / float(nG);
					float tanHalf = sqrt(1.0 - cosCone * cosCone) / cosCone;
					vec3 TN = normalize(abs(N.y) < 0.99 ? cross(N, vec3(0.0, 1.0, 0.0)) : cross(N, vec3(1.0, 0.0, 0.0)));
					vec3 BN = cross(N, TN);
					vec3 gi = vec3(0.0);
					for (int i = 0; i < nG; ++i) {
						float u = (float(i) + 0.5) / float(nG);
						float a = float(i) * 2.3999632;
						float r = sqrt(u);
						vec3 d = normalize(TN * (r * cos(a)) + BN * (r * sin(a)) + N * sqrt(1.0 - u));
						gi += giSample(roGI, d, tanHalf, drawOwnerId, groundHere);
					}
					gi /= float(nG);
					indirect = mix(indirect, gi, rtWeight);

					emissiveGI = emissiveLight(roGI, N, drawOwnerId) * rtWeight;
				}
			}

			vec3 H = normalize(V + sunDir);
			float spec = pow(max(dot(N, H), 0.0), specPower) * specStrength * sunVis * step(0.0, NdotL);
			float rim = (material == MAT_GROUND) ? 0.0 : pow(1.0 - max(dot(N, V), 0.0), 3.2) * 0.14;

			color = albedo * (sunColor * NdotL * sunVis + indirect + emissiveGI)
				  + sunColor * spec
				  + skyHorizon * rim;
		}
	}

	// Atmospheric haze matching the sky horizon
	vec3 viewDir = normalize(worldPosition - cameraPos);
	float dist = length(cameraPos - worldPosition);
	float fd = max(dist - 650.0, 0.0);
	float fog = clamp(1.0 - exp(-fd * fd * fogDensity * fogDensity), 0.0, 0.95);
	float edge = max(abs(worldPosition.x - rtCenter.x), abs(worldPosition.z - rtCenter.z));
	fog = max(fog, smoothstep(2000.0, 2900.0, edge));
	vec3 hd = normalize(vec3(viewDir.x, 0.0, viewDir.z) + vec3(1e-5));
	vec3 fogColor = skyHorizon + sunGlow(hd);
	color = mix(color, fogColor, fog);

	if (any(isnan(color)) || any(isinf(color))) color = vec3(0.0);
	color = min(color, vec3(40.0));

	finalColor = vec4(color, 1.0);
	vec3 viewN = normalize(mat3(VIEW) * N);
	viewNormalOut = vec4(viewN, aoMask);
}