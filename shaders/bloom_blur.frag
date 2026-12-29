#version 330 core

in vec2 uv;
out vec4 finalColor;

uniform sampler2D inputTex;
uniform int passType;     // 0 = bright pass, 1 = horizontal blur, 2 = vertical blur
uniform float threshold;

const float weights[5] = float[](0.227027, 0.1945946, 0.1216216, 0.054054, 0.016216);

const float KNEE_WIDTH    = 0.35;  // luminance range around the threshold that fades in smoothly
const float KNEE_STRENGTH = 0.60;  // glow of that soft part (was 0.25)
const float BLUR_SPREAD   = 1.8;   // tap spacing in texels (was 1.0) -> wider glow

void main() {
    if (passType == 0) {
        vec3 c = texture(inputTex, uv).rgb;
        float lum = dot(c, vec3(0.2126, 0.7152, 0.0722));
        float soft = clamp((lum - threshold + KNEE_WIDTH) / (2.0 * KNEE_WIDTH), 0.0, 1.0);
        float contrib = max(lum - threshold, 0.0) + soft * soft * KNEE_STRENGTH;
        vec3 outCol = c * (contrib / max(lum, 0.0001));
        finalColor = vec4(max(outCol, vec3(0.0)), 1.0);
        return;
    }

    vec2 texel = BLUR_SPREAD / vec2(textureSize(inputTex, 0));
    vec2 dir = (passType == 1) ? vec2(texel.x, 0.0) : vec2(0.0, texel.y);

    vec3 result = texture(inputTex, uv).rgb * weights[0];
    for (int i = 1; i < 5; ++i) {
        result += texture(inputTex, uv + dir * float(i)).rgb * weights[i];
        result += texture(inputTex, uv - dir * float(i)).rgb * weights[i];
    }
    finalColor = vec4(result, 1.0);
}