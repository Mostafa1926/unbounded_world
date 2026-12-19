#version 330 core

in vec2 ndc;
out vec4 finalColor;

uniform mat4 invViewProj;
uniform vec3 cameraPos;
uniform vec3 sunDir;        // direction towards the sun
uniform vec3 sunColor;
uniform vec3 skyHorizon;    // colours of the current realm (blended while you walk between realms)
uniform vec3 skyZenith;

vec3 acesFilm(vec3 x) {
	return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0);
}

void main() {
	// View ray through this pixel
	vec4 farPoint = invViewProj * vec4(ndc, 1.0, 1.0);
	vec3 dir = normalize(farPoint.xyz / farPoint.w - cameraPos);

	// Gradient from the horizon colour up to the zenith colour.
	// Below the horizon it stays the horizon colour, which is also the fog colour of the ground.
	float t = pow(clamp(dir.y, 0.0, 1.0), 0.45);
	vec3 col = mix(skyHorizon, skyZenith, t);

	// Sun: soft glow plus a bright disc
	float s = dot(dir, sunDir);
	col += sunColor * (0.04 * pow(max(s, 0.0), 6.0) + 0.30 * pow(max(s, 0.0), 60.0));
	col += sunColor * 4.0 * smoothstep(0.99955, 0.99975, s);

	finalColor = vec4(pow(acesFilm(col), vec3(1.0 / 2.2)), 1.0);
}
