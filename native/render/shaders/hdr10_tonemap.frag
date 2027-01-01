#version 300 es
precision highp float;

in vec2 vTexCoord;
out vec4 fragColor;

uniform sampler2D uSourceTex;
uniform int uColorSpace;        /* 0=SDR BT.709, 1=HDR10 PQ BT.2020, 2=HLG BT.2020 */
uniform float uMaxDisplayNits;  /* Mastering display or MaxCLL in nits */
uniform float uTargetNits;      /* Target mobile display peak luminance in nits */
uniform int uHasHdr10Plus;      /* 1 when ST 2094-40 dynamic metadata is active */
uniform float uHdr10PlusMaxRgb; /* Dynamic scene peak nits */
uniform float uKneeX;           /* Normalized knee X (0..1) */
uniform float uKneeY;           /* Normalized knee Y (0..1) */

/* SMPTE ST 2084 PQ EOTF: signal [0..1] -> absolute linear nits [0..10000] */
vec3 pq_to_nits(vec3 e) {
    const float m1 = 2610.0 / 16384.0;
    const float m2 = (2523.0 / 4096.0) * 128.0;
    const float c1 = 3424.0 / 4096.0;
    const float c2 = (2413.0 / 4096.0) * 32.0;
    const float c3 = (2392.0 / 4096.0) * 32.0;
    vec3 p = pow(max(e, vec3(0.0)), vec3(1.0 / m2));
    vec3 num = max(p - c1, vec3(0.0));
    vec3 den = max(c2 - c3 * p, vec3(1e-6));
    return pow(num / den, vec3(1.0 / m1)) * 10000.0;
}

/* ARIB STD-B67 HLG OETF inverse (normalized 0..1) -> approximate display nits */
vec3 hlg_to_nits(vec3 e, float peak_nits) {
    const float a = 0.17883277;
    const float b = 1.0 - 4.0 * a;
    const float c = 0.5 - a * log(4.0 * a);
    vec3 lo = (e * e) / 3.0;
    vec3 hi = (exp((e - c) / a) + b) / 12.0;
    vec3 scene = mix(lo, hi, step(vec3(0.5), e));
    float luma = dot(scene, vec3(0.2627, 0.6780, 0.0593));
    float ootf = pow(max(luma, 1e-6), 0.2);
    return scene * ootf * peak_nits;
}

/* Rec.2020 linear -> Rec.709 linear */
const mat3 kBT2020ToBT709 = mat3(
     1.6604910, -0.1245505, -0.0181508,
    -0.5876411,  1.1328999, -0.1005789,
    -0.0728499, -0.0083494,  1.1187297
);

/* BT.2390-inspired Hermite knee roll-off in normalized PQ-like luminance domain */
float bt2390_rolloff(float src_luma, float max_lum, float target_lum, float knee_override) {
    if (src_luma <= 0.0 || max_lum <= target_lum) return src_luma;
    float e = clamp(src_luma / max_lum, 0.0, 1.0);
    float max_t = clamp(target_lum / max_lum, 0.05, 1.0);
    float ks = (knee_override > 0.01 && knee_override < 0.95)
               ? knee_override
               : max(1.5 * max_t - 0.5, 0.15);
    if (e <= ks) {
        return e * max_lum;
    }
    float t = clamp((e - ks) / max(1.0 - ks, 1e-5), 0.0, 1.0);
    float t2 = t * t;
    float t3 = t2 * t;
    float h00 =  2.0 * t3 - 3.0 * t2 + 1.0;
    float h10 =        t3 - 2.0 * t2 + t;
    float h01 = -2.0 * t3 + 3.0 * t2;
    float h11 =        t3 -       t2;
    float mapped = h00 * ks + h10 * (1.0 - ks) + h01 * max_t + h11 * 0.0;
    return mapped * max_lum;
}

vec3 linear_to_srgb(vec3 c) {
    c = clamp(c, 0.0, 1.0);
    vec3 lo = c * 12.92;
    vec3 hi = 1.055 * pow(c, vec3(1.0 / 2.4)) - 0.055;
    return mix(lo, hi, step(vec3(0.0031308), c));
}

void main() {
    vec4 src = texture(uSourceTex, vTexCoord);
    if (uColorSpace == 0) {
        fragColor = src;
        return;
    }

    float max_nits = max(uMaxDisplayNits, 100.0);
    if (uHasHdr10Plus != 0 && uHdr10PlusMaxRgb > 50.0) {
        /* Blend dynamic scene peak smoothly with mastering display peak. */
        max_nits = clamp(uHdr10PlusMaxRgb, uTargetNits, 10000.0);
    }
    float target_nits = clamp(uTargetNits, 100.0, 1000.0);

    vec3 nits;
    if (uColorSpace == 1) {
        nits = pq_to_nits(src.rgb);
    } else {
        nits = hlg_to_nits(src.rgb, max_nits);
    }

    /* Tone map luminance while preserving chroma ratios, then convert BT.2020 -> BT.709. */
    float luma = dot(nits, vec3(0.2627, 0.6780, 0.0593));
    float knee = (uHasHdr10Plus != 0) ? uKneeX : 0.0;
    float mapped_luma = bt2390_rolloff(luma, max_nits, target_nits, knee);
    float gain = (luma > 1e-5) ? (mapped_luma / luma) : 1.0;

    vec3 mapped_2020 = (nits * gain) / target_nits;
    vec3 linear_709 = kBT2020ToBT709 * mapped_2020;

    /* Mild soft-clipping to prevent hard hue shifts on extreme BT.2020 primaries. */
    float peak_c = max(max(linear_709.r, linear_709.g), linear_709.b);
    if (peak_c > 1.0) {
        linear_709 = mix(linear_709 / peak_c, vec3(1.0), 0.12);
    }
    fragColor = vec4(linear_to_srgb(linear_709), 1.0);
}
