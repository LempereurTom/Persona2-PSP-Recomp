#version 450

layout(location = 0) in vec2 in_uv;

layout(set = 2, binding = 0) uniform sampler2D tex_curr;
layout(set = 2, binding = 1) uniform sampler2D tex_prev;
layout(set = 3, binding = 0) uniform PostConstants {
    vec4 src_info; // xy: 1/w, 1/h, zw: internal w, h
    vec4 out_info; // xy: out w, h, z: shader_preset, w: interp_t
};

layout(location = 0) out vec4 out_target;

float luma(vec3 c) {
    return dot(c, vec3(0.299, 0.587, 0.114));
}

vec3 sample_frame(vec2 uv) {
    vec3 cur = texture(tex_curr, uv).rgb;
    if (out_info.w < 0.999) {
        vec3 prv = texture(tex_prev, uv).rgb;
        return mix(prv, cur, out_info.w);
    }
    return cur;
}

vec3 apply_fxaa(vec2 uv, vec2 rcp) {
    vec3 cM  = sample_frame(uv);
    vec3 cNW = sample_frame(uv + vec2(-rcp.x, -rcp.y));
    vec3 cNE = sample_frame(uv + vec2( rcp.x, -rcp.y));
    vec3 cSW = sample_frame(uv + vec2(-rcp.x,  rcp.y));
    vec3 cSE = sample_frame(uv + vec2( rcp.x,  rcp.y));

    float lNW = luma(cNW), lNE = luma(cNE), lSW = luma(cSW), lSE = luma(cSE), lM = luma(cM);
    float lMin = min(lM, min(min(lNW, lNE), min(lSW, lSE)));
    float lMax = max(lM, max(max(lNW, lNE), max(lSW, lSE)));
    if ((lMax - lMin) < max(0.04, lMax * 0.12)) return cM;

    vec2 dir;
    dir.x = -((lNW + lNE) - (lSW + lSE));
    dir.y =  ((lNW + lSW) - (lNE + lSE));
    float dirReduce = max((lNW + lNE + lSW + lSE) * 0.03125, 1.0 / 128.0);
    float rcpDirMin = 1.0 / (min(abs(dir.x), abs(dir.y)) + dirReduce);
    dir = clamp(dir * rcpDirMin, vec2(-6.0), vec2(6.0)) * rcp;

    vec3 rgbA = 0.5 * (sample_frame(uv + dir * (1.0 / 3.0 - 0.5)) +
                       sample_frame(uv + dir * (2.0 / 3.0 - 0.5)));
    vec3 rgbB = rgbA * 0.5 + 0.25 * (sample_frame(uv + dir * -0.5) + sample_frame(uv + dir * 0.5));
    float lB = luma(rgbB);
    return (lB < lMin || lB > lMax) ? rgbA : rgbB;
}

void main() {
    int preset = int(round(out_info.z));
    vec2 rcp = src_info.xy;

    if (preset == 0) {
        out_target = vec4(sample_frame(in_uv), 1.0);
        return;
    }

    vec3 col = apply_fxaa(in_uv, rcp);

    if (preset == 2) { // Persona Vibrance + FXAA + micro-sharpen
        vec3 blur = 0.25 * (sample_frame(in_uv + vec2(rcp.x, 0.0)) + sample_frame(in_uv - vec2(rcp.x, 0.0)) +
                            sample_frame(in_uv + vec2(0.0, rcp.y)) + sample_frame(in_uv - vec2(0.0, rcp.y)));
        col = clamp(col + (col - blur) * 0.28, 0.0, 1.0);
        float maxC = max(col.r, max(col.g, col.b));
        float minC = min(col.r, min(col.g, col.b));
        float sat = maxC - minC;
        float lm = luma(col);
        col = clamp(mix(vec3(lm), col, 1.0 + (1.0 - sat) * 0.26), 0.0, 1.0);
        col = clamp(col * (col * (col * 0.14 + 0.88) - 0.02) * 1.03, 0.0, 1.0);
    } else if (preset == 3) { // CRT Scanlines
        float scan = sin(in_uv.y * 272.0 * 3.14159265 * 2.0);
        float grille = sin(in_uv.x * out_info.x * 1.15);
        float mask = 0.90 + 0.10 * scan;
        float sub = 0.96 + 0.04 * grille;
        vec3 bloom = 0.25 * (sample_frame(in_uv + vec2(rcp.x * 1.5, 0.0)) +
                             sample_frame(in_uv - vec2(rcp.x * 1.5, 0.0)) +
                             sample_frame(in_uv + vec2(0.0, rcp.y * 1.5)) +
                             sample_frame(in_uv - vec2(0.0, rcp.y * 1.5)));
        col = clamp((col * 1.06 + max(bloom - 0.55, 0.0) * 0.25) * mask * sub, 0.0, 1.0);
    } else if (preset == 4) { // Crisp Bloom + Sharpen
        vec3 b0 = sample_frame(in_uv + vec2( rcp.x * 2.5,  rcp.y * 2.5));
        vec3 b1 = sample_frame(in_uv + vec2(-rcp.x * 2.5,  rcp.y * 2.5));
        vec3 b2 = sample_frame(in_uv + vec2( rcp.x * 2.5, -rcp.y * 2.5));
        vec3 b3 = sample_frame(in_uv + vec2(-rcp.x * 2.5, -rcp.y * 2.5));
        vec3 glow = max((b0 + b1 + b2 + b3) * 0.25 - 0.62, 0.0);
        vec3 lap = 0.25 * (sample_frame(in_uv + vec2(rcp.x, 0.0)) + sample_frame(in_uv - vec2(rcp.x, 0.0)) +
                           sample_frame(in_uv + vec2(0.0, rcp.y)) + sample_frame(in_uv - vec2(0.0, rcp.y)));
        col = clamp(col + (col - lap) * 0.42 + glow * 0.45, 0.0, 1.0);
    } else if (preset == 5) { // Cel Ink Outline
        float n = luma(sample_frame(in_uv + vec2(0.0, -rcp.y)));
        float s = luma(sample_frame(in_uv + vec2(0.0,  rcp.y)));
        float e = luma(sample_frame(in_uv + vec2( rcp.x, 0.0)));
        float w = luma(sample_frame(in_uv + vec2(-rcp.x, 0.0)));
        float edge = clamp((abs(n - s) + abs(e - w)) * 2.2 - 0.16, 0.0, 0.72);
        float lm = luma(col);
        col = clamp(mix(vec3(lm), col, 1.18) * (1.0 - edge * 0.75), 0.0, 1.0);
    } else if (preset == 6) { // PSP Handheld LCD
        float gy = 0.93 + 0.07 * sin(in_uv.y * 272.0 * 6.283185);
        float gx = 0.94 + 0.06 * sin(in_uv.x * 480.0 * 6.283185);
        col = clamp(pow(col, vec3(0.95)) * 1.08 * gx * gy, 0.0, 1.0);
    } else if (preset == 7) { // Warm Retro Film
        vec2 d = in_uv - 0.5;
        float vig = clamp(1.0 - dot(d, d) * 0.45, 0.65, 1.0);
        vec3 warm = vec3(col.r * 1.06 + 0.015, col.g * 1.01, col.b * 0.93);
        col = clamp(warm * vig, 0.0, 1.0);
    } else if (preset == 8) { // CAS Adaptive Sharpen
        vec3 a = sample_frame(in_uv + vec2( rcp.x, 0.0));
        vec3 b = sample_frame(in_uv + vec2(-rcp.x, 0.0));
        vec3 c = sample_frame(in_uv + vec2(0.0,  rcp.y));
        vec3 d = sample_frame(in_uv + vec2(0.0, -rcp.y));
        vec3 mn = min(col, min(min(a, b), min(c, d)));
        vec3 mx = max(col, max(max(a, b), max(c, d)));
        vec3 sharp = col + (col * 4.0 - (a + b + c + d)) * 0.18;
        col = clamp(sharp, mn, mx);
    }

    out_target = vec4(col, 1.0);
}
