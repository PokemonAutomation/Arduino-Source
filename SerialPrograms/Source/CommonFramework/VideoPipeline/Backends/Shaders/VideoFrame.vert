#version 440

//  After editing either shader, regenerate its .qsb (qsb is in Qt Shader Tools):
//      qsb --qsbversion 65 --glsl "100 es,120,150" --hlsl 50 --msl 12 -o VideoFrame.vert.qsb VideoFrame.vert

layout(location = 0) in vec4 position;
layout(location = 0) out vec2 v_uv;

layout(std140, binding = 0) uniform buf{
    mat4 mvp;
    vec4 luma;
    vec4 chroma;
    vec4 frame;
};

void main(){
    v_uv = position.zw;
    gl_Position = mvp * vec4(position.xy, 0.0, 1.0);
}
