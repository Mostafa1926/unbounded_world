#version 330 core

in vec2 ndc;
out vec4 finalColor;

uniform mat4 invViewProj;
uniform vec3 cameraPos;
uniform vec3 sunDir;
uniform vec3 sunColor;
uniform vec3 skyHorizon;
uniform vec3 skyZenith;

void main() {
	vec4 farPoint = invViewProj * vec4(ndc, 1.0, 1.0);
	vec3 dir = normalize(farPoint.xyz / farPoint.w - cameraPos);

	float t = pow(clamp(dir.y, 0.0, 1.0), 0.45);
	vec3 col = mix(skyHorizon, skyZenith, t);

	// HDR sun glow and disc (exceeds 1.0 so bloom adds a soft solar halo)
	float s = dot(dir, sunDir);
	col += sunColor * (0.04 * pow(max(s, 0.0), 6.0) + 0.30 * pow(max(s, 0.0), 60.0));
	col += sunColor * 4.0 * smoothstep(0.99955, 0.99975, s);

	finalColor = vec4(col, 1.0);
}