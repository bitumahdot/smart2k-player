#version 300 es
// AMD FidelityFX Contrast Adaptive Sharpening (CAS) — GLSL ES 3.00 Port
// Adapted faithfully from GPUOpen-Effects/FidelityFX-CAS (ffx-cas/ffx_cas.h)
// Upstream commit: 9fabcc9a2c45f958aff55ddfda337e74ef894b7f
//
// Copyright (c) 2020 Advanced Micro Devices, Inc. All rights reserved.
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
// The above copyright notice and this permission notice shall be included in
// all copies or substantial portions of the Software.
// See LICENSE_AMD_CAS.txt for full MIT license text.

precision highp float;

in vec2 vTexCoord;
out vec4 fragColor;

uniform sampler2D uSourceTex;
uniform vec2 uInputSize;
uniform vec2 uOutputSize;
uniform float uSharpness;   /* 0.0 (gentle, lower ringing) .. 1.0 (maximum) */
uniform int uNoScaling;     /* 1 = sharpen only (3x3/5-tap), 0 = adaptive scale (4x4) */

float min3(float x, float y, float z) { return min(x, min(y, z)); }
float max3(float x, float y, float z) { return max(x, max(y, z)); }

vec3 cas_load(ivec2 sp, ivec2 max_coord) {
    ivec2 c = clamp(sp, ivec2(0), max_coord);
    vec2 uv = (vec2(c) + 0.5) / max(uInputSize, vec2(1.0));
    return texture(uSourceTex, uv).rgb;
}

void main() {
    ivec2 max_coord = ivec2(max(uInputSize - vec2(1.0), vec2(0.0)));
    float peak = -1.0 / mix(8.0, 5.0, clamp(uSharpness, 0.0, 1.0));

    if (uNoScaling != 0) {
        /* Official AMD CAS no-scaling 5-tap cross path (CAS_BETTER_DIAGONALS off for mobile perf). */
        ivec2 ip = ivec2(vTexCoord * uInputSize);
        vec3 b = cas_load(ip + ivec2( 0, -1), max_coord);
        vec3 d = cas_load(ip + ivec2(-1,  0), max_coord);
        vec3 e = cas_load(ip,                 max_coord);
        vec3 f = cas_load(ip + ivec2( 1,  0), max_coord);
        vec3 h = cas_load(ip + ivec2( 0,  1), max_coord);

        float mnG = min3(min3(d.g, e.g, f.g), b.g, h.g);
        float mxG = max(max3(max3(d.g, e.g, f.g), b.g, h.g), 1e-6);

        float ampG = sqrt(clamp(min(mnG, 1.0 - mxG) / mxG, 0.0, 1.0));
        float wG = ampG * peak;

        float rcpW = 1.0 / (1.0 + 4.0 * wG);
        vec3 out_rgb = clamp(vec3(
            (b.r * wG + d.r * wG + f.r * wG + h.r * wG + e.r) * rcpW,
            (b.g * wG + d.g * wG + f.g * wG + h.g * wG + e.g) * rcpW,
            (b.b * wG + d.b * wG + f.b * wG + h.b * wG + e.b) * rcpW
        ), 0.0, 1.0);
        fragColor = vec4(out_rgb, 1.0);
        return;
    }

    /* Official AMD CAS adaptive scaling path (4x4 neighborhood interpolating {f, g, j, k}). */
    vec2 out_pos = vTexCoord * uOutputSize;
    vec2 scale = uInputSize / max(uOutputSize, vec2(1.0));
    vec2 offset = 0.5 * scale - 0.5;
    vec2 pp = out_pos * scale + offset;
    vec2 fp = floor(pp);
    pp -= fp;
    ivec2 sp = ivec2(fp);

    vec3 b = cas_load(sp + ivec2( 0, -1), max_coord);
    vec3 c = cas_load(sp + ivec2( 1, -1), max_coord);
    vec3 e = cas_load(sp + ivec2(-1,  0), max_coord);
    vec3 f = cas_load(sp + ivec2( 0,  0), max_coord);
    vec3 g = cas_load(sp + ivec2( 1,  0), max_coord);
    vec3 h = cas_load(sp + ivec2( 2,  0), max_coord);
    vec3 i = cas_load(sp + ivec2(-1,  1), max_coord);
    vec3 j = cas_load(sp + ivec2( 0,  1), max_coord);
    vec3 k = cas_load(sp + ivec2( 1,  1), max_coord);
    vec3 l = cas_load(sp + ivec2( 2,  1), max_coord);
    vec3 n = cas_load(sp + ivec2( 0,  2), max_coord);
    vec3 o = cas_load(sp + ivec2( 1,  2), max_coord);

    /* Green-channel adaptive weights (fast path matching non-CAS_SLOW in ffx_cas.h). */
    float mnfG = min3(min3(b.g, e.g, f.g), g.g, j.g);
    float mxfG = max(max3(max3(b.g, e.g, f.g), g.g, j.g), 1e-6);
    float mngG = min3(min3(c.g, f.g, g.g), h.g, k.g);
    float mxgG = max(max3(max3(c.g, f.g, g.g), h.g, k.g), 1e-6);
    float mnjG = min3(min3(f.g, i.g, j.g), k.g, n.g);
    float mxjG = max(max3(max3(f.g, i.g, j.g), k.g, n.g), 1e-6);
    float mnkG = min3(min3(g.g, j.g, k.g), l.g, o.g);
    float mxkG = max(max3(max3(g.g, j.g, k.g), l.g, o.g), 1e-6);

    float ampfG = sqrt(clamp(min(mnfG, 1.0 - mxfG) / mxfG, 0.0, 1.0));
    float ampgG = sqrt(clamp(min(mngG, 1.0 - mxgG) / mxgG, 0.0, 1.0));
    float ampjG = sqrt(clamp(min(mnjG, 1.0 - mxjG) / mxjG, 0.0, 1.0));
    float ampkG = sqrt(clamp(min(mnkG, 1.0 - mxkG) / mxkG, 0.0, 1.0));

    float wfG = ampfG * peak;
    float wgG = ampgG * peak;
    float wjG = ampjG * peak;
    float wkG = ampkG * peak;

    float thinB = 1.0 / 32.0;
    float s = ((1.0 - pp.x) * (1.0 - pp.y)) / (thinB + (mxfG - mnfG));
    float t = (       pp.x  * (1.0 - pp.y)) / (thinB + (mxgG - mngG));
    float u = ((1.0 - pp.x) *        pp.y ) / (thinB + (mxjG - mnjG));
    float v = (       pp.x  *        pp.y ) / (thinB + (mxkG - mnkG));

    float qbeG = wfG * s;
    float qchG = wgG * t;
    float qfG  = wgG * t + wjG * u + s;
    float qgG  = wfG * s + wkG * v + t;
    float qjG  = wfG * s + wkG * v + u;
    float qkG  = wgG * t + wjG * u + v;
    float qinG = wjG * u;
    float qloG = wkG * v;

    float rcpWG = 1.0 / (2.0 * (qbeG + qchG + qinG + qloG) + qfG + qgG + qjG + qkG);
    vec3 out_rgb = clamp(
        ((b + e) * qbeG + (c + h) * qchG + (i + n) * qinG + (l + o) * qloG +
         f * qfG + g * qgG + j * qjG + k * qkG) * rcpWG,
        0.0, 1.0
    );
    fragColor = vec4(out_rgb, 1.0);
}
