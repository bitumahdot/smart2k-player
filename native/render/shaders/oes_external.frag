#version 300 es
#extension GL_OES_EGL_image_external_essl3 : require
precision highp float;

in vec2 vTexCoord;
out vec4 fragColor;

uniform samplerExternalOES uExternalTex;

void main() {
    fragColor = texture(uExternalTex, vTexCoord);
}
