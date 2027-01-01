#version 300 es
precision highp float;

const vec2 kPositions[4] = vec2[4](
    vec2(-1.0, -1.0),
    vec2( 1.0, -1.0),
    vec2(-1.0,  1.0),
    vec2( 1.0,  1.0)
);

const vec2 kTexCoords[4] = vec2[4](
    vec2(0.0, 0.0),
    vec2(1.0, 0.0),
    vec2(0.0, 1.0),
    vec2(1.0, 1.0)
);

uniform mat4 uTexMatrix;
out vec2 vTexCoord;

void main() {
    vec2 pos = kPositions[gl_VertexID];
    vec4 tc = uTexMatrix * vec4(kTexCoords[gl_VertexID], 0.0, 1.0);
    vTexCoord = tc.xy;
    gl_Position = vec4(pos, 0.0, 1.0);
}
