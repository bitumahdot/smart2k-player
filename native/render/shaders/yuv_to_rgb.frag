#version 300 es
precision highp float;

in vec2 vTexCoord;
out vec4 fragColor;

/* 0 = RGBA8, 1 = NV12, 2 = YUV420P, 3 = P010 (normalized 16-bit/packed) */
uniform int uPixelFormat;
uniform int uColorSpace;    /* 0 = BT.709, 1/2 = BT.2020 */
uniform int uFullRange;     /* 0 = limited, 1 = full */

uniform sampler2D uTex0;    /* RGBA or Y plane */
uniform sampler2D uTex1;    /* UV plane (NV12/P010) or U plane (YUV420P) */
uniform sampler2D uTex2;    /* V plane (YUV420P) */

vec3 yuv_to_rgb(float y, float u, float v) {
    if (uFullRange == 0) {
        y = (y - 16.0 / 255.0) * (255.0 / 219.0);
        u = (u - 128.0 / 255.0) * (255.0 / 224.0);
        v = (v - 128.0 / 255.0) * (255.0 / 224.0);
    } else {
        u = u - 0.5;
        v = v - 0.5;
    }

    vec3 rgb;
    if (uColorSpace == 0) {
        /* BT.709 */
        rgb.r = y + 1.5748 * v;
        rgb.g = y - 0.187324 * u - 0.468124 * v;
        rgb.b = y + 1.8556 * u;
    } else {
        /* BT.2020 */
        rgb.r = y + 1.4746 * v;
        rgb.g = y - 0.164553 * u - 0.571353 * v;
        rgb.b = y + 1.8814 * u;
    }
    return clamp(rgb, 0.0, 1.0);
}

void main() {
    if (uPixelFormat == 0) {
        fragColor = texture(uTex0, vTexCoord);
        return;
    }

    float y = texture(uTex0, vTexCoord).r;
    float u = 0.5;
    float v = 0.5;

    if (uPixelFormat == 1 || uPixelFormat == 3) {
        vec2 uv = texture(uTex1, vTexCoord).rg;
        u = uv.x;
        v = uv.y;
    } else {
        u = texture(uTex1, vTexCoord).r;
        v = texture(uTex2, vTexCoord).r;
    }

    fragColor = vec4(yuv_to_rgb(y, u, v), 1.0);
}
