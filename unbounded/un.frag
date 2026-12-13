#version 330 core

in vec3 worldPosition;
in vec3 worldNormal; 
in vec2 uv;

out vec3 finalColor;

uniform vec3 lightPosition;
uniform vec3 lightIntensity;

void main()
{
	// UV texture mapping: a generated metal-fabric pattern.
	vec2 grid = fract(uv * vec2(12.0, 7.0));
	float pattern = smoothstep(0.08, 0.18, abs(grid.x - 0.5));
	pattern *= smoothstep(0.08, 0.18, abs(grid.y - 0.5));

	// Lighting
	vec3 lightDir = lightPosition - worldPosition;
	float lightDist = dot(lightDir, lightDir);
	lightDir = normalize(lightDir);
	vec3 albedo = mix(vec3(0.12, 0.18, 0.24), vec3(0.55, 0.68, 0.78), pattern);
	vec3 v = albedo * lightIntensity * clamp(dot(lightDir, worldNormal), 0.0, 1.0) / lightDist;

	// Tone mapping
	v = v / (1.0 + v);

	// Gamma correction
	finalColor = pow(v, vec3(1.0 / 2.2));
}
