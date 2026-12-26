#version 330 core

in vec3 worldPosition;
in vec3 worldNormal;
in vec3 baseColor;
in vec2 uv;
out vec4 finalColor;

// Materials (must match C++)
#define MAT_VERTEX   0
#define MAT_GROUND   1
#define MAT_ROCK     2
#define MAT_CACTUS   3
#define MAT_EMISSIVE 4
#define MAT_GLTF     5   // glTF/GLB characters with optional embedded albedo texture
#define MAT_ICE      6   // transparent light-refracting ice cones

uniform int shadowPass;
uniform int material;
uniform vec3 tint;
uniform float time;

// Scene & post matrices (used by MAT_ICE to project refracted rays)
uniform mat4 VP;
uniform vec2 screenSize;

// Textures
uniform sampler2D texGround0;   // desert sand
uniform sampler2D texGround1;   // grass
uniform sampler2D texGround2;   // candy frosting
uniform sampler2D texGround3;   // snow
uniform sampler2D texGround4;   // volcanic rock
uniform sampler2D texRock;
uniform sampler2D texCactus;
uniform sampler2D texAlbedo;    // glTF baseColor texture
uniform int hasAlbedoTex;
uniform sampler2D texBg;        // copied HDR opaque scene for refraction

uniform vec2 realmCenter[5];

// Lighting of the current realm
uniform vec3 cameraPos;
uniform vec3 sunDir;
uniform vec3 sunColor;
uniform vec3 skyHorizon;
uniform vec3 skyZenith;
uniform vec3 groundBounce;
uniform float fogDensity;

const float REALM_BLEND = 350.0;

vec3 srgbToLinear(vec3 c) { return pow(max(c, vec3(0.0)), vec3(2.2)); }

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

vec3 groundTex(sampler2D t, vec2 p) {
	vec3 a = texture(t, p * 0.012).rgb;
	vec3 b = texture(t, p * 0.0043 + vec2(0.57, 0.21)).rgb;
	return mix(a, b, 0.5);
}

vec3 sampleEnvRay(vec3 dir) {
	float t = pow(clamp(dir.y, 0.0, 1.0), 0.45);
	vec3 col = mix(skyHorizon, skyZenith, t);
	if (dir.y < 0.0) {
		col = mix(skyHorizon, groundBounce * 1.35, clamp(-dir.y * 2.5, 0.0, 1.0));
	}
	float s = dot(dir, sunDir);
	col += sunColor * (0.20 * pow(max(s, 0.0), 32.0) + 3.2 * smoothstep(0.996, 0.999, s));
	return col;
}

void main() {
	if (shadowPass == 1) {
		finalColor = vec4(0.01, 0.01, 0.03, 0.45);
		return;
	}

	vec3 N = normalize(worldNormal);
	vec3 color;

	if (material == MAT_ICE) {
		// ---- Transparent refractive ice cone (Snell's law, IOR = 1.31) ----
		vec3 I = normalize(worldPosition - cameraPos); // camera -> surface
		vec3 V = -I;
		if (dot(N, V) < 0.0) N = -N;
		float NdotV = max(dot(N, V), 0.001);

		// Subtle crystalline normal perturbation so light bends with icy facets
		vec3 facetPerturb = vec3(
			vnoise(worldPosition.xy * 0.045) - 0.5,
			vnoise(worldPosition.yz * 0.045) - 0.5,
			vnoise(worldPosition.xz * 0.045) - 0.5
		) * 0.08;
		N = normalize(N + facetPerturb);
		NdotV = max(dot(N, V), 0.001);

		// Chromatic dispersion: slightly different IOR per RGB wavelength
		vec3 R_r = refract(I, N, 1.0 / 1.300);
		vec3 R_g = refract(I, N, 1.0 / 1.310);
		vec3 R_b = refract(I, N, 1.0 / 1.324);

		// Estimated optical thickness through the cone
		float thickness = mix(28.0, 130.0, NdotV);

		// Project refracted exit rays into the copied opaque HDR background buffer
		vec4 clipR = VP * vec4(worldPosition + R_r * thickness, 1.0);
		vec4 clipG = VP * vec4(worldPosition + R_g * thickness, 1.0);
		vec4 clipB = VP * vec4(worldPosition + R_b * thickness, 1.0);

		vec2 uvR = (clipR.xy / max(clipR.w, 0.001)) * 0.5 + 0.5;
		vec2 uvG = (clipG.xy / max(clipG.w, 0.001)) * 0.5 + 0.5;
		vec2 uvB = (clipB.xy / max(clipB.w, 0.001)) * 0.5 + 0.5;

		// Smoothly fall back to analytical sky/ground ray if refracted ray leaves screen
		vec2 edgeDist = min(uvG, 1.0 - uvG);
		float inScreen = smoothstep(0.0, 0.05, min(edgeDist.x, edgeDist.y)) * step(0.01, clipG.w);

		vec3 bgSample = vec3(
			texture(texBg, clamp(uvR, vec2(0.002), vec2(0.998))).r,
			texture(texBg, clamp(uvG, vec2(0.002), vec2(0.998))).g,
			texture(texBg, clamp(uvB, vec2(0.002), vec2(0.998))).b
		);
		vec3 refracted = mix(sampleEnvRay(R_g), bgSample, inScreen);

		// Beer-Lambert glacial absorption (thicker ice tints blue-cyan, edges stay clear)
		vec3 absorption = exp(-thickness * 0.0045 * vec3(0.85, 0.25, 0.06));
		refracted *= absorption;

		// Ray-traced environment reflection + Schlick Fresnel
		vec3 R_refl = reflect(I, N);
		vec3 reflected = sampleEnvRay(R_refl);
		float F0 = 0.035;
		float fresnel = F0 + (1.0 - F0) * pow(1.0 - NdotV, 4.0);

		// Sharp sun glint + internal forward scattering (triggers HDR bloom!)
		vec3 H = normalize(V + sunDir);
		float spec = pow(max(dot(N, H), 0.0), 180.0) * 2.2;
		float internalScatter = pow(max(dot(I, sunDir), 0.0), 4.0) * (1.0 - NdotV) * 0.45;
		float rimIce = pow(1.0 - NdotV, 3.0) * 0.28;

		color = mix(refracted, reflected, clamp(fresnel * 0.85 + 0.06, 0.0, 0.92));
		color += sunColor * spec;
		color += vec3(0.45, 0.80, 1.0) * (sunColor * internalScatter + rimIce);
	} else {
		vec3 albedo;
		if (material == MAT_GROUND) {
			N = vec3(0.0, 1.0, 0.0);
			vec2 p = worldPosition.xz;

			float d0 = distance(p, realmCenter[0]);
			float d1 = distance(p, realmCenter[1]);
			float d2 = distance(p, realmCenter[2]);
			float d3 = distance(p, realmCenter[3]);
			float d4 = distance(p, realmCenter[4]);
			float dmin = min(min(min(d0, d1), min(d2, d3)), d4);
			float w0 = exp(-(d0 - dmin) / REALM_BLEND);
			float w1 = exp(-(d1 - dmin) / REALM_BLEND);
			float w2 = exp(-(d2 - dmin) / REALM_BLEND);
			float w3 = exp(-(d3 - dmin) / REALM_BLEND);
			float w4 = exp(-(d4 - dmin) / REALM_BLEND);
			float wsum = w0 + w1 + w2 + w3 + w4;

			albedo = (w0 * groundTex(texGround0, p) + w1 * groundTex(texGround1, p) + w2 * groundTex(texGround2, p) +
					  w3 * groundTex(texGround3, p) + w4 * groundTex(texGround4, p)) / wsum;
			albedo *= mix(0.85, 1.15, vnoise(p * 0.0023));
		} else if (material == MAT_ROCK) {
			vec3 w = pow(abs(N), vec3(4.0));
			w /= (w.x + w.y + w.z);
			vec3 cx = texture(texRock, worldPosition.zy * 0.013).rgb;
			vec3 cy = texture(texRock, worldPosition.xz * 0.013).rgb;
			vec3 cz = texture(texRock, worldPosition.xy * 0.013).rgb;
			albedo = (cx * w.x + cy * w.y + cz * w.z) * tint;
		} else if (material == MAT_CACTUS) {
			albedo = texture(texCactus, uv).rgb * tint;
		} else if (material == MAT_GLTF) {
			albedo = baseColor * tint;
			if (hasAlbedoTex == 1) {
				albedo *= texture(texAlbedo, uv).rgb;
			}
		} else {
			albedo = srgbToLinear(baseColor) * tint;
		}

		if (material == MAT_EMISSIVE) {
			// Emits HDR energy (> 1.0) so lava & fire bloom naturally
			float flicker = 0.85 + 0.15 * sin(time * 6.0 + worldPosition.x * 0.07 + worldPosition.z * 0.05);
			color = albedo * 2.8 * flicker;
		} else {
			float NdotL = max(dot(N, sunDir), 0.0);
			vec3 skyAvg = mix(skyHorizon, skyZenith, 0.8);
			vec3 ambient = mix(groundBounce, skyAvg, clamp(N.y * 0.5 + 0.5, 0.0, 1.0));
			color = albedo * (sunColor * NdotL + ambient);
		}
	}

	// Distance haze (linear HDR — tone mapping happens in post_composite.frag)
	float dist = length(cameraPos - worldPosition);
	float fog = 1.0 - exp(-dist * dist * fogDensity * fogDensity);
	color = mix(color, skyHorizon, fog);

	finalColor = vec4(color, 1.0);
}