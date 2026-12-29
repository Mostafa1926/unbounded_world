#version 330 core

in vec2 ndc;
layout(location = 0) out vec4 finalColor;
layout(location = 1) out vec4 viewNormalOut;

uniform mat4 invViewProj;
uniform vec3 cameraPos;
uniform vec3 sunDir;
uniform vec3 sunColor;
uniform vec3 skyHorizon;
uniform vec3 skyZenith;

void main() {
	vec4 farPoint = invViewProj * vec4(ndc, 1.0, 1.0);
	vec3 dir = normalize(farPoint.xyz / farPoint.w - cameraPos);

	float t = pow(clamp(dir.y, 0.0, 1.0), 0.50);
	vec3 col = mix(skyHorizon, skyZenith, t);

	// Keep sky haze below bloom threshold; push only the sun disc above 2.2 so it blooms cleanly
	float s = dot(dir, sunDir);
	col += sunColor * (0.03 * pow(max(s, 0.0), 8.0) + 0.18 * pow(max(s, 0.0), 80.0));
	col += sunColor * 3.8 * smoothstep(0.99945, 0.99975, s);

	finalColor = vec4(col, 1.0);
	viewNormalOut = vec4(0.0, 0.0, 0.0, 0.0); // alpha = 0 skips SSAO
}