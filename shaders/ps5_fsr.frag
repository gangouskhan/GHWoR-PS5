#version 450
#extension GL_GOOGLE_include_directive : require
// The presenter's vertex rectangle occupies the first 16 push constant bytes.
layout(push_constant) uniform Output {
  layout(offset=16) ivec2 origin;
  vec2 reciprocal;
} outputRect;
layout(set=0, binding=0) uniform texture2D picture;
layout(set=0, binding=1) uniform sampler linearClamp;
layout(location=0) out vec4 colour;
#define SOURCE sampler2D(picture, linearClamp)
#define A_GPU 1
#define A_GLSL 1
#include "ffx_a.h"
#ifdef EASU
#define FSR_EASU_F 1
vec4 FsrEasuRF(vec2 p) { return textureGather(SOURCE, p, 0); }
vec4 FsrEasuGF(vec2 p) { return textureGather(SOURCE, p, 1); }
vec4 FsrEasuBF(vec2 p) { return textureGather(SOURCE, p, 2); }
#else
#define FSR_RCAS_F 1
#define FSR_RCAS_DENOISE 1
vec4 FsrRcasLoadF(ivec2 p) {
  return texelFetch(SOURCE, clamp(p, ivec2(0), textureSize(SOURCE, 0) - 1), 0);
}
void FsrRcasInputF(inout float r, inout float g, inout float b) {}
#endif
#include "ffx_fsr1.h"
void main() {
  uvec2 pixel = uvec2(ivec2(gl_FragCoord.xy) - outputRect.origin);
  vec3 rgb;
#ifdef EASU
  vec2 src = vec2(textureSize(SOURCE, 0));
  vec2 dst = round(1.0 / outputRect.reciprocal);
  uvec4 a, b, c, d;
  FsrEasuCon(a, b, c, d, src.x, src.y, src.x, src.y, dst.x, dst.y);
  FsrEasuF(rgb, pixel, a, b, c, d);
#else
  // 1 stop below maximum keeps contrast on the highway without hard halos.
  uvec4 sharpness;
  FsrRcasCon(sharpness, 1.0);
  FsrRcasF(rgb.r, rgb.g, rgb.b, pixel, sharpness);
#endif
  colour = vec4(clamp(rgb, 0.0, 1.0), 1.0);
}
