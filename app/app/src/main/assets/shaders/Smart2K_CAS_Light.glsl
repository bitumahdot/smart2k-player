// AMD FidelityFX Contrast Adaptive Sharpening (CAS) — mpv GLSL hook shader (Light)
// Adapted faithfully from GPUOpen-Effects/FidelityFX-CAS (ffx-cas/ffx_cas.h)
// Upstream commit: 9fabcc9a2c45f958aff55ddfda337e74ef894b7f
// Copyright (c) 2020 Advanced Micro Devices, Inc. MIT License.

//!DESC Smart2K-AMD-FidelityFX-CAS-Light
//!HOOK MAIN
//!BIND HOOKED

#define SHARPNESS 0.40

vec3 cas_min3(vec3 a, vec3 b, vec3 c) { return min(a, min(b, c)); }
vec3 cas_max3(vec3 a, vec3 b, vec3 c) { return max(a, max(b, c)); }

vec4 hook() {
    vec4 center = HOOKED_texOff(vec2(0.0, 0.0));
    vec3 b = HOOKED_texOff(vec2( 0.0, -1.0)).rgb;
    vec3 d = HOOKED_texOff(vec2(-1.0,  0.0)).rgb;
    vec3 e = center.rgb;
    vec3 f = HOOKED_texOff(vec2( 1.0,  0.0)).rgb;
    vec3 h = HOOKED_texOff(vec2( 0.0,  1.0)).rgb;

    vec3 a = HOOKED_texOff(vec2(-1.0, -1.0)).rgb;
    vec3 c = HOOKED_texOff(vec2( 1.0, -1.0)).rgb;
    vec3 g = HOOKED_texOff(vec2(-1.0,  1.0)).rgb;
    vec3 i = HOOKED_texOff(vec2( 1.0,  1.0)).rgb;

    // Soft min and max (3x3 box + 5-tap cross, CAS_BETTER_DIAGONALS)
    vec3 mn = cas_min3(cas_min3(d, e, f), b, h);
    vec3 mn2 = cas_min3(cas_min3(mn, a, c), g, i);
    mn += mn2;

    vec3 mx = cas_max3(cas_max3(d, e, f), b, h);
    vec3 mx2 = cas_max3(cas_max3(mx, a, c), g, i);
    mx += mx2;

    vec3 rcpM = 1.0 / max(mx, vec3(1e-5));
    vec3 amp = sqrt(clamp(min(mn, 2.0 - mx) * rcpM, 0.0, 1.0));

    float peak = -1.0 / mix(8.0, 5.0, SHARPNESS);
    vec3 w = amp * peak;
    float wG = w.g;
    float rcpW = 1.0 / (1.0 + 4.0 * wG);

    vec3 out_rgb = clamp((b * wG + d * wG + f * wG + h * wG + e) * rcpW, 0.0, 1.0);
    return vec4(out_rgb, center.a);
}
