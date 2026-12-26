#version 330 core

in vec2 uv;
out vec4 finalColor;

uniform sampler2D sceneTex;
uniform sampler2D bloomTex;
uniform int bloomEnabled;
uniform float bloomStrength;

vec3 acesFilm(vec3 x) {
	return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0);
}

void main() {
	vec3 hdr = texture(sceneTex, uv).rgb;
	if (bloomEnabled == 1) {
		hdr += texture(bloomTex, uv).rgb * bloomStrength;
	}
	vec3 mapped = acesFilm(hdr);
	finalColor = vec4(pow(mapped, vec3(1.0 / 2.2)), 1.0);
}