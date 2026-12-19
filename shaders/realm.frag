#version 330 core

in vec3 worldPosition;
in vec3 worldNormal;
in vec3 baseColor;
in vec2 uv;
out vec4 finalColor;

// Materials (must match the C++ side)
#define MAT_VERTEX   0   // characters, candy, trees ...: colour stored in the mesh
#define MAT_GROUND   1   // the floor: textures of the realms, blended
#define MAT_ROCK     2   // rock texture projected from three sides
#define MAT_CACTUS   3   // cactus texture using the mesh UVs
#define MAT_EMISSIVE 4   // lava and fire: glows, no lighting

uniform int shadowPass;    // 1 = draw a flat translucent shadow instead of the object
uniform int material;
uniform vec3 tint;
uniform float time;

// Ground textures, one per realm (same order as the realms)
uniform sampler2D texGround0;   // desert sand
uniform sampler2D texGround1;   // grass
uniform sampler2D texGround2;   // candy frosting
uniform sampler2D texGround3;   // snow
uniform sampler2D texGround4;   // volcanic rock
uniform sampler2D texRock;
uniform sampler2D texCactus;
uniform vec2 realmCenter[5];    // x,z of each realm (same values as in the C++ code)

// Lighting of the realm you are in (blended while you walk from one realm to the next)
uniform vec3 cameraPos;
uniform vec3 sunDir;            // direction towards the sun
uniform vec3 sunColor;
uniform vec3 skyHorizon;
uniform vec3 skyZenith;
uniform vec3 groundBounce;      // light that bounces up from the ground (its colour is the ground's colour)
uniform float fogDensity;

const float REALM_BLEND = 350.0;

vec3 srgbToLinear(vec3 c) { return pow(c, vec3(2.2)); }

vec3 acesFilm(vec3 x) {
	return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0);
}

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

// A ground texture sampled at two scales, so the repetition is hard to notice
vec3 groundTex(sampler2D t, vec2 p) {
	vec3 a = texture(t, p * 0.012).rgb;
	vec3 b = texture(t, p * 0.0043 + vec2(0.57, 0.21)).rgb;
	return mix(a, b, 0.5);
}

void main() {
	// The flat shadows of Finn, the dog and the props
	if (shadowPass == 1) {
		finalColor = vec4(0.02, 0.02, 0.06, 0.42);
		return;
	}

	vec3 N = normalize(worldNormal);
	vec3 albedo;

	if (material == MAT_GROUND) {
		N = vec3(0.0, 1.0, 0.0);
		vec2 p = worldPosition.xz;

		// How much of each realm is here: smooth blend between the closest realms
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
		albedo *= mix(0.85, 1.15, vnoise(p * 0.0023));      // large soft patches
	} else if (material == MAT_ROCK) {
		vec3 w = pow(abs(N), vec3(4.0));
		w /= (w.x + w.y + w.z);
		vec3 cx = texture(texRock, worldPosition.zy * 0.013).rgb;
		vec3 cy = texture(texRock, worldPosition.xz * 0.013).rgb;
		vec3 cz = texture(texRock, worldPosition.xy * 0.013).rgb;
		albedo = (cx * w.x + cy * w.y + cz * w.z) * tint;
	} else if (material == MAT_CACTUS) {
		albedo = texture(texCactus, uv).rgb * tint;
	} else {
		albedo = srgbToLinear(baseColor) * tint;
	}

	vec3 color;
	if (material == MAT_EMISSIVE) {
		// Lava and flames glow by themselves and flicker a little
		float flicker = 0.85 + 0.15 * sin(time * 6.0 + worldPosition.x * 0.07 + worldPosition.z * 0.05);
		color = albedo * 2.2 * flicker;
	} else {
		// Sun: plain diffuse light, nothing shiny
		float NdotL = max(dot(N, sunDir), 0.0);

		// Global illumination, cheap version: the sky lights surfaces that face up and the
		// ground lights surfaces that face down. The ground light has the ground's colour,
		// so Finn is tinted pink in the Candy Kingdom, blue on the ice and red near the fire.
		vec3 skyAvg = mix(skyHorizon, skyZenith, 0.8);
		vec3 ambient = mix(groundBounce, skyAvg, clamp(N.y * 0.5 + 0.5, 0.0, 1.0));

		color = albedo * (sunColor * NdotL + ambient);
	}

	// Haze: distant things fade into the colour of the horizon
	float dist = length(cameraPos - worldPosition);
	float fog = 1.0 - exp(-dist * dist * fogDensity * fogDensity);
	color = mix(color, skyHorizon, fog);

	finalColor = vec4(pow(acesFilm(color), vec3(1.0 / 2.2)), 1.0);
}
