#version 440

//  After editing either shader, regenerate its .qsb (qsb is in Qt Shader Tools):
//      qsb --qsbversion 65 --glsl "100 es,120,150" --hlsl 50 --msl 12 -o VideoFrame.frag.qsb VideoFrame.frag
//  The conversion math and the per-layout sampling below are mirrored in floats by
//  "yuv_to_rgb()" and "shader_fetch()" in VideoFrameRhiUniforms_Tests.cpp. Change both together.

layout(location = 0) in vec2 v_uv;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf{
    mat4 mvp;
    vec4 luma;      //  y_offset, y_mult
    vec4 chroma;    //  cr_r, cb_g, cr_g, cb_b
    vec4 frame;     //  width, height, layout (0 = BGRA, 1 = YUYV, 2 = UYVY, 3 = NV12, 4 = NV21)
};
layout(binding = 1) uniform sampler2D tex;
layout(binding = 2) uniform sampler2D tex_uv;

//  The CPU kernels' conversion. Mirrored by "yuv_to_rgb()" in VideoFrameRhiUniforms_Tests.cpp.
vec3 yuv_to_rgb(float y, float cb, float cr){
    cb -= 128.0 / 255.0;
    cr -= 128.0 / 255.0;
    float l = (y - luma.x) * luma.y;
    return clamp(vec3(
        l + cr * chroma.x,
        l - cb * chroma.y - cr * chroma.z,
        l + cb * chroma.w
    ), 0.0, 1.0);
}

//  "p" is an integer pixel coordinate. Chroma is not interpolated, same as the
//  CPU kernels, so the preview matches what detection sees.
vec3 fetch(vec2 p){
    if (frame.z < 0.5){
        return texture(tex, (p + 0.5) / frame.xy).bgr;
    }
    if (frame.z < 2.5){
        vec4 t = texture(tex, vec2((floor(p.x * 0.5) + 0.5) / (frame.x * 0.5), (p.y + 0.5) / frame.y));
        bool odd = mod(p.x, 2.0) >= 0.5;
        if (frame.z < 1.5){
            return yuv_to_rgb(odd ? t.b : t.r, t.g, t.a);
        }
        return yuv_to_rgb(odd ? t.a : t.g, t.r, t.b);
    }
    float y = texture(tex, (p + 0.5) / frame.xy).r;
    vec2 c = texture(tex_uv, (floor(p * 0.5) + 0.5) / (frame.xy * 0.5)).rg;
    if (frame.z > 3.5){
        c = c.gr;
    }
    return yuv_to_rgb(y, c.r, c.g);
}

//  Filter manually since packed YUV can't be sampled bilinearly.
void main(){
    vec2 p = v_uv * frame.xy - 0.5;
    vec2 i = floor(p);
    vec2 f = p - i;
    vec2 last = frame.xy - 1.0;
    vec3 c00 = fetch(clamp(i,                   vec2(0.0), last));
    vec3 c10 = fetch(clamp(i + vec2(1.0, 0.0),  vec2(0.0), last));
    vec3 c01 = fetch(clamp(i + vec2(0.0, 1.0),  vec2(0.0), last));
    vec3 c11 = fetch(clamp(i + vec2(1.0, 1.0),  vec2(0.0), last));
    fragColor = vec4(mix(mix(c00, c10, f.x), mix(c01, c11, f.x), f.y), 1.0);
}
