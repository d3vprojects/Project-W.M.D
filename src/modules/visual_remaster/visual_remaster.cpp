#include "modules/visual_remaster/visual_remaster.h"

#include "core/addresses.h"
#include "core/mod_registry.h"
#include "modules/camera_shake/camera_shake.h"
#include "modules/hitstop/hitstop.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <GL/gl.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <string>

namespace projectwmd {
namespace visual_remaster {

namespace {

// ============================================================================
// Minimal OpenGL 2.0 / 3.0 / 3.3 Constants & Dynamic Function Pointers
// (Avoids MinGW glext.h version mismatches and links only -lopengl32)
// ============================================================================

#ifndef GL_CLAMP_TO_EDGE
#define GL_CLAMP_TO_EDGE 0x812F
#endif
#ifndef GL_TEXTURE0
#define GL_TEXTURE0 0x84C0
#endif
#ifndef GL_TEXTURE1
#define GL_TEXTURE1 0x84C1
#endif
#ifndef GL_ACTIVE_TEXTURE
#define GL_ACTIVE_TEXTURE 0x84E0
#endif
#ifndef GL_FRAGMENT_SHADER
#define GL_FRAGMENT_SHADER 0x8B30
#endif
#ifndef GL_VERTEX_SHADER
#define GL_VERTEX_SHADER 0x8B31
#endif
#ifndef GL_COMPILE_STATUS
#define GL_COMPILE_STATUS 0x8B81
#endif
#ifndef GL_LINK_STATUS
#define GL_LINK_STATUS 0x8B82
#endif
#ifndef GL_CURRENT_PROGRAM
#define GL_CURRENT_PROGRAM 0x8B8D
#endif
#ifndef GL_FRAMEBUFFER
#define GL_FRAMEBUFFER 0x8D40
#endif
#ifndef GL_READ_FRAMEBUFFER
#define GL_READ_FRAMEBUFFER 0x8CA8
#endif
#ifndef GL_DRAW_FRAMEBUFFER
#define GL_DRAW_FRAMEBUFFER 0x8CA9
#endif
#ifndef GL_DRAW_FRAMEBUFFER_BINDING
#define GL_DRAW_FRAMEBUFFER_BINDING 0x8CA6
#endif
#ifndef GL_READ_FRAMEBUFFER_BINDING
#define GL_READ_FRAMEBUFFER_BINDING 0x8CAA
#endif
#ifndef GL_COLOR_ATTACHMENT0
#define GL_COLOR_ATTACHMENT0 0x8CE0
#endif
#ifndef GL_FRAMEBUFFER_COMPLETE
#define GL_FRAMEBUFFER_COMPLETE 0x8CD5
#endif
#ifndef GL_RGBA16F
#define GL_RGBA16F 0x881A
#endif
#ifndef GL_HALF_FLOAT
#define GL_HALF_FLOAT 0x140B
#endif
#ifndef GL_VERTEX_ARRAY_BINDING
#define GL_VERTEX_ARRAY_BINDING 0x85B5
#endif
#ifndef GL_FRAMEBUFFER_SRGB
#define GL_FRAMEBUFFER_SRGB 0x8DB9
#endif

using PFNGLACTIVETEXTUREPROC            = void (APIENTRY*)(GLenum texture);
using PFNGLGENFRAMEBUFFERSPROC          = void (APIENTRY*)(GLsizei n, GLuint* framebuffers);
using PFNGLDELETEFRAMEBUFFERSPROC       = void (APIENTRY*)(GLsizei n, const GLuint* framebuffers);
using PFNGLBINDFRAMEBUFFERPROC          = void (APIENTRY*)(GLenum target, GLuint framebuffer);
using PFNGLFRAMEBUFFERTEXTURE2DPROC     = void (APIENTRY*)(GLenum target, GLenum attachment, GLenum textarget, GLuint texture, GLint level);
using PFNGLCHECKFRAMEBUFFERSTATUSPROC   = GLenum (APIENTRY*)(GLenum target);
using PFNGLBLITFRAMEBUFFERPROC          = void (APIENTRY*)(GLint srcX0, GLint srcY0, GLint srcX1, GLint srcY1, GLint dstX0, GLint dstY0, GLint dstX1, GLint dstY1, GLbitfield mask, GLenum filter);
using PFNGLCREATESHADERPROC             = GLuint (APIENTRY*)(GLenum type);
using PFNGLSHADERSOURCEPROC             = void (APIENTRY*)(GLuint shader, GLsizei count, const char* const* string, const GLint* length);
using PFNGLCOMPILESHADERPROC            = void (APIENTRY*)(GLuint shader);
using PFNGLGETSHADERIVPROC              = void (APIENTRY*)(GLuint shader, GLenum pname, GLint* params);
using PFNGLGETSHADERINFOLOGPROC         = void (APIENTRY*)(GLuint shader, GLsizei bufSize, GLsizei* length, char* infoLog);
using PFNGLDELETESHADERPROC             = void (APIENTRY*)(GLuint shader);
using PFNGLCREATEPROGRAMPROC            = GLuint (APIENTRY*)();
using PFNGLATTACHSHADERPROC             = void (APIENTRY*)(GLuint program, GLuint shader);
using PFNGLLINKPROGRAMPROC              = void (APIENTRY*)(GLuint program);
using PFNGLGETPROGRAMIVPROC             = void (APIENTRY*)(GLuint program, GLenum pname, GLint* params);
using PFNGLGETPROGRAMINFOLOGPROC        = void (APIENTRY*)(GLuint program, GLsizei bufSize, GLsizei* length, char* infoLog);
using PFNGLDELETEPROGRAMPROC            = void (APIENTRY*)(GLuint program);
using PFNGLUSEPROGRAMPROC               = void (APIENTRY*)(GLuint program);
using PFNGLGETUNIFORMLOCATIONPROC       = GLint (APIENTRY*)(GLuint program, const char* name);
using PFNGLUNIFORM1IPROC                = void (APIENTRY*)(GLint location, GLint v0);
using PFNGLUNIFORM1FPROC                = void (APIENTRY*)(GLint location, GLfloat v0);
using PFNGLUNIFORM2FPROC                = void (APIENTRY*)(GLint location, GLfloat v0, GLfloat v1);
using PFNGLUNIFORM4FVPROC               = void (APIENTRY*)(GLint location, GLsizei count, const GLfloat* value);
using PFNGLGENVERTEXARRAYSPROC          = void (APIENTRY*)(GLsizei n, GLuint* arrays);
using PFNGLDELETEVERTEXARRAYSPROC       = void (APIENTRY*)(GLsizei n, const GLuint* arrays);
using PFNGLBINDVERTEXARRAYPROC          = void (APIENTRY*)(GLuint array);

struct GlProcs {
    bool loaded = false;
    bool valid  = false;
    PFNGLACTIVETEXTUREPROC          ActiveTexture          = nullptr;
    PFNGLGENFRAMEBUFFERSPROC        GenFramebuffers        = nullptr;
    PFNGLDELETEFRAMEBUFFERSPROC     DeleteFramebuffers     = nullptr;
    PFNGLBINDFRAMEBUFFERPROC        BindFramebuffer        = nullptr;
    PFNGLFRAMEBUFFERTEXTURE2DPROC   FramebufferTexture2D   = nullptr;
    PFNGLCHECKFRAMEBUFFERSTATUSPROC CheckFramebufferStatus = nullptr;
    PFNGLBLITFRAMEBUFFERPROC        BlitFramebuffer        = nullptr;
    PFNGLCREATESHADERPROC           CreateShader           = nullptr;
    PFNGLSHADERSOURCEPROC           ShaderSource           = nullptr;
    PFNGLCOMPILESHADERPROC          CompileShader          = nullptr;
    PFNGLGETSHADERIVPROC            GetShaderiv            = nullptr;
    PFNGLGETSHADERINFOLOGPROC       GetShaderInfoLog       = nullptr;
    PFNGLDELETESHADERPROC           DeleteShader           = nullptr;
    PFNGLCREATEPROGRAMPROC          CreateProgram          = nullptr;
    PFNGLATTACHSHADERPROC           AttachShader           = nullptr;
    PFNGLLINKPROGRAMPROC            LinkProgram            = nullptr;
    PFNGLGETPROGRAMIVPROC           GetProgramiv           = nullptr;
    PFNGLGETPROGRAMINFOLOGPROC      GetProgramInfoLog      = nullptr;
    PFNGLDELETEPROGRAMPROC          DeleteProgram          = nullptr;
    PFNGLUSEPROGRAMPROC             UseProgram             = nullptr;
    PFNGLGETUNIFORMLOCATIONPROC     GetUniformLocation     = nullptr;
    PFNGLUNIFORM1IPROC              Uniform1i              = nullptr;
    PFNGLUNIFORM1FPROC              Uniform1f              = nullptr;
    PFNGLUNIFORM2FPROC              Uniform2f              = nullptr;
    PFNGLUNIFORM4FVPROC             Uniform4fv             = nullptr;
    PFNGLGENVERTEXARRAYSPROC        GenVertexArrays        = nullptr;
    PFNGLDELETEVERTEXARRAYSPROC     DeleteVertexArrays     = nullptr;
    PFNGLBINDVERTEXARRAYPROC        BindVertexArray        = nullptr;
};

// ============================================================================
// GLSL 330 Shaders (Fullscreen Triangle + Dual-Kawase Bloom + Modern Composite)
// ============================================================================

static const char* kVertFullscreen = R"GLSL(
#version 330 core
out vec2 vUV;
void main() {
    vec2 pos = vec2((gl_VertexID == 1) ? 3.0 : -1.0,
                    (gl_VertexID == 2) ? 3.0 : -1.0);
    vUV = pos * 0.5 + 0.5;
    gl_Position = vec4(pos, 0.0, 1.0);
}
)GLSL";

// Prefilter + Kawase Downsample: isolates bright fiery/emissive pixels while leaving white UI text calm
static const char* kFragBloomPrefilter = R"GLSL(
#version 330 core
in vec2 vUV;
out vec4 FragColor;

uniform sampler2D uSrcTex;
uniform vec2 uTexelSize;

vec3 PrefilterSample(vec2 uv) {
    vec3 c = texture(uSrcTex, uv).rgb;
    float maxC = max(c.r, max(c.g, c.b));
    float minC = min(c.r, min(c.g, c.b));
    float sat  = (maxC > 0.001) ? ((maxC - minC) / maxC) : 0.0;

    // Emphasize warm/saturated glowing sources (explosions, fire, lasers, plasma)
    // while keeping pure unsaturated white UI text subdued.
    float lum = dot(c, vec3(0.299, 0.587, 0.114));
    float glowMetric = mix(lum, maxC, 0.55) * (0.78 + 0.42 * sat);

    float threshold = 0.72;
    float knee = 0.28;
    float soft = clamp(glowMetric - threshold + knee, 0.0, 2.0 * knee);
    soft = (soft * soft) / (4.0 * knee + 0.0001);
    float contrib = max(glowMetric - threshold, soft) / max(glowMetric, 0.0001);
    return c * clamp(contrib, 0.0, 1.5);
}

void main() {
    vec2 d = uTexelSize * 1.25;
    vec3 sum = PrefilterSample(vUV) * 4.0;
    sum += PrefilterSample(vUV + vec2(-d.x, -d.y));
    sum += PrefilterSample(vUV + vec2( d.x, -d.y));
    sum += PrefilterSample(vUV + vec2(-d.x,  d.y));
    sum += PrefilterSample(vUV + vec2( d.x,  d.y));
    FragColor = vec4(sum / 8.0, 1.0);
}
)GLSL";

static const char* kFragKawaseDown = R"GLSL(
#version 330 core
in vec2 vUV;
out vec4 FragColor;

uniform sampler2D uSrcTex;
uniform vec2 uTexelSize;
uniform float uOffset;

void main() {
    vec2 d = uTexelSize * uOffset;
    vec3 sum = texture(uSrcTex, vUV).rgb * 4.0;
    sum += texture(uSrcTex, vUV + vec2(-d.x, -d.y)).rgb;
    sum += texture(uSrcTex, vUV + vec2( d.x, -d.y)).rgb;
    sum += texture(uSrcTex, vUV + vec2(-d.x,  d.y)).rgb;
    sum += texture(uSrcTex, vUV + vec2( d.x,  d.y)).rgb;
    FragColor = vec4(sum / 8.0, 1.0);
}
)GLSL";

static const char* kFragKawaseUp = R"GLSL(
#version 330 core
in vec2 vUV;
out vec4 FragColor;

uniform sampler2D uSrcTex;
uniform vec2 uTexelSize;
uniform float uOffset;

void main() {
    vec2 d = uTexelSize * uOffset;
    vec3 sum = vec3(0.0);
    sum += texture(uSrcTex, vUV + vec2(-d.x * 2.0, 0.0)).rgb;
    sum += texture(uSrcTex, vUV + vec2( d.x * 2.0, 0.0)).rgb;
    sum += texture(uSrcTex, vUV + vec2(0.0, -d.y * 2.0)).rgb;
    sum += texture(uSrcTex, vUV + vec2(0.0,  d.y * 2.0)).rgb;
    sum += texture(uSrcTex, vUV + vec2(-d.x, -d.y)).rgb * 2.0;
    sum += texture(uSrcTex, vUV + vec2( d.x, -d.y)).rgb * 2.0;
    sum += texture(uSrcTex, vUV + vec2(-d.x,  d.y)).rgb * 2.0;
    sum += texture(uSrcTex, vUV + vec2( d.x,  d.y)).rgb * 2.0;
    FragColor = vec4(sum / 12.0, 1.0);
}
)GLSL";

static const char* kFragSparks = R"GLSL(
#version 330 core
in vec2 vUV;
out vec4 FragColor;

uniform float uAspect;
uniform float uSparksMult;
uniform int   uSparkCount;
uniform vec4  uSparkSeg[48];   // (tailU, tailV, headU, headV)
uniform vec4  uSparkMeta[48];  // (radiusUV, intensity, temp, isEmber)

void main() {
    vec3 accum = vec3(0.0);
    vec2 p = vec2(vUV.x * uAspect, vUV.y);

    for (int i = 0; i < uSparkCount; ++i) {
        vec4 seg  = uSparkSeg[i];
        vec4 meta = uSparkMeta[i];
        float r     = max(meta.x, 0.0008);
        float inten = meta.y;
        float temp  = meta.z;

        vec2 a = vec2(seg.x * uAspect, seg.y);
        vec2 b = vec2(seg.z * uAspect, seg.w);
        vec2 ab = b - a;
        float ab2 = dot(ab, ab);
        float t = (ab2 > 1e-8) ? clamp(dot(p - a, ab) / ab2, 0.0, 1.0) : 1.0;
        vec2 closest = a + ab * t;
        vec2 diff = p - closest;
        float d2 = dot(diff, diff);

        float maxR = r * 6.0;
        if (d2 > maxR * maxR) continue;

        float r2 = r * r;
        float core = exp(-d2 / (r2 * 0.42));
        float halo = exp(-d2 / (r2 * 4.0)) * 0.38;

        // Tail fades slightly toward tail end for directional streak
        float streakFade = mix(0.45, 1.0, t);

        // Blackbody temperature ramp: deep red-orange -> fiery orange -> white-gold
        vec3 col = mix(vec3(1.0, 0.25, 0.04), vec3(1.0, 0.72, 0.22), clamp(temp * 1.45, 0.0, 1.0));
        col = mix(col, vec3(1.0, 0.97, 0.86), smoothstep(0.62, 1.0, temp));

        accum += col * ((core * streakFade + halo) * inten * uSparksMult);
    }

    FragColor = vec4(accum, 1.0);
}
)GLSL";

static const char* kFragDust = R"GLSL(
#version 330 core
in vec2 vUV;
out vec4 FragColor;

uniform float uAspect;
uniform float uTime;
uniform float uSparksMult;
uniform int   uDustCount;
uniform vec4  uDustPosRad[28];  // (u, v, radiusUV, alpha)
uniform vec4  uDustMeta[28];    // (warmth, seed, age, unused)

void main() {
    vec3  outCol   = vec3(0.0);
    float outAlpha = 0.0;
    vec2  p        = vec2(vUV.x * uAspect, vUV.y);

    for (int i = 0; i < uDustCount; ++i) {
        vec4 pr   = uDustPosRad[i];
        vec4 meta = uDustMeta[i];
        float r   = max(pr.z, 0.004);
        float a   = pr.w;
        float warm = meta.x;
        float seed = meta.y;
        float age  = meta.z;

        vec2 c = vec2(pr.x * uAspect, pr.y);
        vec2 d = p - c;
        float dist2 = dot(d, d);
        if (dist2 > r * r * 1.44) continue;

        float dist = sqrt(dist2) / r;
        // Subtle organic billow using cheap trig domain perturbation
        float w1 = sin(d.x / r * 4.2 + seed + uTime * 0.7) * cos(d.y / r * 3.8 - seed * 0.7 + age * 0.5);
        float billow = clamp(dist + w1 * 0.16, 0.0, 1.2);
        float soft = 1.0 - smoothstep(0.10, 1.12, billow);
        float puffAlpha = soft * soft * a * uSparksMult;

        vec3 coolSmoke = vec3(0.18, 0.17, 0.16);
        vec3 col = coolSmoke;

        // Premultiply-friendly alpha accumulation
        outCol   += col * puffAlpha * (1.0 - outAlpha);
        outAlpha += puffAlpha * (1.0 - outAlpha);
    }

    if (outAlpha < 0.002) discard;
    FragColor = vec4(outCol / max(outAlpha, 0.001), clamp(outAlpha, 0.0, 0.55));
}
)GLSL";

// Main Modern Composite Shader:
// 1) Screen-space explosion shockwave refraction + crater heat-haze
// 2) Trauma-coupled chromatic aberration & radial impact blur
// 3) AMD FidelityFX CAS (Contrast Adaptive Sharpening)
// 4) Dynamic 2D radial explosion point-lighting & impact flash
// 5) Dual-Kawase HDR Bloom blend
// 6) ACES Filmic Tone Mapping + Color Grading + Subtle Vignette
static const char* kFragComposite = R"GLSL(
#version 330 core
in vec2 vUV;
out vec4 FragColor;

uniform sampler2D uSceneTex;
uniform sampler2D uBloomTex;
uniform vec2  uTexelSize;
uniform float uAspect;
uniform float uTime;

uniform int   uColorMode;       // 0=Off, 1=Crisp Remaster, 2=Cinematic Warm, 3=Vivid Arcade
uniform float uCasStrength;     // 0.0 .. 1.0
uniform float uBloomStrength;   // 0.0 .. 1.0
uniform float uVignette;        // 0.0 .. 0.5
uniform float uTrauma;          // 0.0 .. 1.2 (camera shake + hitstop)
uniform float uImpactCaEnable;  // 0.0 or 1.0
uniform float uSparksMult;      // 0.0 .. 1.55 (crater ember glow & impact flare)

uniform int   uShockCount;
uniform vec4  uShockPosRad[8];  // (uvX, uvY, ringRadius, ringStrength)
uniform vec4  uShockMeta[8];    // (ringWidth, hazeStrength, craterRadius, age)

uniform int   uLightCount;
uniform vec4  uLightPosRad[8];  // (uvX, uvY, lightRadius, intensity)
uniform vec4  uLightColor[8];   // (r, g, b, flashCore)

vec3 ACESFilm(vec3 x) {
    float a = 2.51;
    float b = 0.03;
    float c = 2.43;
    float d = 0.59;
    float e = 0.14;
    return clamp((x * (a * x + b)) / (x * (c * x + d) + e), 0.0, 1.0);
}

vec3 SampleCAS(vec2 uv, float strength) {
    vec3 e = texture(uSceneTex, uv).rgb;
    if (strength <= 0.001) return e;

    vec3 b = texture(uSceneTex, uv + vec2( 0.0, -uTexelSize.y)).rgb;
    vec3 d = texture(uSceneTex, uv + vec2(-uTexelSize.x,  0.0)).rgb;
    vec3 f = texture(uSceneTex, uv + vec2( uTexelSize.x,  0.0)).rgb;
    vec3 h = texture(uSceneTex, uv + vec2( 0.0,  uTexelSize.y)).rgb;

    vec3 mnRGB = min(min(min(d, e), min(f, b)), h);
    vec3 mxRGB = max(max(max(d, e), max(f, b)), h);

    vec3 rcpMx = 1.0 / max(mxRGB, vec3(0.0001));
    vec3 amp   = clamp(min(mnRGB, 1.0 - mxRGB) * rcpMx, 0.0, 1.0);
    amp = sqrt(amp);

    float peak = -1.0 / mix(8.0, 5.0, clamp(strength, 0.0, 1.0));
    vec3 w = amp * peak;
    vec3 rcpW = 1.0 / (1.0 + 4.0 * w);
    vec3 sharpened = clamp(((b + d + f + h) * w + e) * rcpW, 0.0, 1.0);
    return mix(e, sharpened, clamp(strength, 0.0, 1.0));
}

void main() {
    vec2 uv = vUV;
    vec2 shockDisp = vec2(0.0);
    vec2 shockChroma = vec2(0.0);
    float ringHighlight = 0.0;
    float distortionAmt = 0.0;
    vec3 emberGlow = vec3(0.0);

    // 1. Screen-space explosion shockwaves + crater heat-haze
    for (int i = 0; i < uShockCount; ++i) {
        vec2 center = uShockPosRad[i].xy;
        float ringRad = uShockPosRad[i].z;
        float ringStr = uShockPosRad[i].w;
        float ringW   = uShockMeta[i].x;
        float hazeStr = uShockMeta[i].y;
        float craterR = uShockMeta[i].z;
        float age     = uShockMeta[i].w;

        vec2 delta = uv - center;
        vec2 deltaAspect = vec2(delta.x * uAspect, delta.y);
        float dist = length(deltaAspect);
        vec2 dir = (dist > 0.0001) ? (delta / dist) : vec2(0.0);

        // Expanding refraction wavefront ring
        if (ringStr > 0.0005 && ringW > 0.0005) {
            float diff = (dist - ringRad) / ringW;
            if (abs(diff) < 2.2) {
                float env = exp(-diff * diff * 2.2);
                float wave = sin(diff * 2.8) * env;
                shockDisp += dir * (wave * ringStr);
                shockChroma += dir * (env * ringStr * 0.42);
                ringHighlight += env * ringStr * 3.8;
                distortionAmt += env * ringStr * 25.0;
            }
        }

        // Lingering crater heat-haze shimmer + hot ember bed glow
        if (hazeStr > 0.0005 && dist < craterR * 1.45) {
            float mask = 1.0 - smoothstep(craterR * 0.25, craterR * 1.45, dist);
            float n1 = sin(uv.y * 130.0 - uTime * 11.0 + age * 4.0) * cos(uv.x * 95.0 + uTime * 7.5);
            float n2 = cos(uv.y * 85.0  - uTime * 8.5  - uv.x * 60.0);
            vec2 shimmer = vec2(n1, n2 * 0.7) * (hazeStr * mask);
            shockDisp += shimmer;
            distortionAmt += hazeStr * mask * 20.0;

            if (uSparksMult > 0.001 && age < 1.85 && dist < craterR * 1.05) {
                float emberFade = clamp(1.0 - age / 1.85, 0.0, 1.0);
                float emberMask = (1.0 - smoothstep(craterR * 0.08, craterR * 1.05, dist)) * emberFade * emberFade;
                float flicker = 0.68 + 0.32 * sin(uTime * 19.0 + uv.x * 140.0) * cos(uTime * 13.0 + uv.y * 120.0);
                emberGlow += vec3(1.0, 0.36, 0.07) * (emberMask * flicker * 0.26 * uSparksMult);
            }
        }
    }

    vec2 sampleUV = clamp(uv + shockDisp, vec2(0.001), vec2(0.999));

    // 2. CAS Sharpening (attenuated slightly under heavy shockwave distortion)
    float casEff = uCasStrength * clamp(1.0 - distortionAmt * 0.8, 0.0, 1.0);
    vec3 col = SampleCAS(sampleUV, casEff);

    // 3. Shockwave chromatic fringe + Trauma-coupled Chromatic Aberration & subtle radial blur
    vec2 totalCA = shockChroma;
    if (uImpactCaEnable > 0.5 && uTrauma > 0.015) {
        vec2 fromCenter = uv - vec2(0.5);
        float edgeMask = dot(fromCenter, fromCenter) * 2.4;
        float caMag = uTrauma * 0.0042 * (0.35 + edgeMask);
        totalCA += fromCenter * caMag;

        // Subtle 2-tap radial kinetic blur on heavy impacts
        if (uTrauma > 0.18) {
            float blurAmt = (uTrauma - 0.18) * 0.0065;
            vec3 rb1 = texture(uSceneTex, clamp(sampleUV - fromCenter * blurAmt, vec2(0.001), vec2(0.999))).rgb;
            vec3 rb2 = texture(uSceneTex, clamp(sampleUV - fromCenter * blurAmt * 2.0, vec2(0.001), vec2(0.999))).rgb;
            col = mix(col, (col + rb1 + rb2) / 3.0, clamp((uTrauma - 0.18) * 0.55, 0.0, 0.35));
        }
    }

    if (dot(totalCA, totalCA) > 1e-9) {
        float r = texture(uSceneTex, clamp(sampleUV + totalCA, vec2(0.001), vec2(0.999))).r;
        float b = texture(uSceneTex, clamp(sampleUV - totalCA, vec2(0.001), vec2(0.999))).b;
        col.r = mix(col.r, r, 0.85);
        col.b = mix(col.b, b, 0.85);
    }

    // Subtle specular air-compression sheen on the shockwave ring crest
    if (ringHighlight > 0.001) {
        col += vec3(1.0, 0.92, 0.78) * min(ringHighlight, 0.18);
    }

    // 4. Dynamic 2D Radial Explosion Point-Lighting & Core Flash
    for (int i = 0; i < uLightCount; ++i) {
        vec2 center = uLightPosRad[i].xy;
        float rad   = max(uLightPosRad[i].z, 0.01);
        float inten = uLightPosRad[i].w;
        vec3 lCol   = uLightColor[i].rgb;
        float core  = uLightColor[i].a;

        vec2 d = (uv - center);
        d.x *= uAspect;
        float dist = length(d);
        float normD = dist / rad;
        if (normD < 2.2) {
            float atten = 1.0 / (1.0 + normD * normD * 3.8);
            atten *= smoothstep(2.2, 0.25, normD);
            // Soft screen-like illumination so terrain/worms catch warm light without ugly clipping
            vec3 lightAdd = lCol * (atten * inten);
            col = col + lightAdd * (0.45 + 0.55 * (1.0 - col));

            // Brief hot white-gold impact core flash + subtle anamorphic flare
            if (core > 0.001 && normD < 0.75) {
                float coreAtten = exp(-normD * normD * 9.0) * core;
                col += vec3(1.0, 0.96, 0.86) * coreAtten;

                if (uSparksMult > 0.001) {
                    float streak = exp(-abs(d.y) * 95.0) * exp(-abs(d.x) / max(rad * 1.15, 0.04));
                    col += vec3(1.0, 0.88, 0.65) * (streak * core * 0.62 * uSparksMult);
                }
            }
        }
    }

    if (dot(emberGlow, emberGlow) > 1e-6) {
        col += emberGlow * (0.45 + 0.55 * (1.0 - col));
    }

    // 5. Dual-Kawase Modern HDR Bloom
    if (uBloomStrength > 0.001) {
        vec3 bloom = texture(uBloomTex, sampleUV).rgb;
        col += bloom * uBloomStrength * (1.0 - col * 0.28);
    }

    // 6. ACES Filmic Tone Mapping & Color Grading Presets
    if (uColorMode == 1) {
        // Crisp Remaster (Default): faithful to 2016 hand-drawn palette with modern depth & punch
        vec3 mapped = ACESFilm(col * 1.08);
        col = mix(col, mapped, 0.30);
        // Gentle vibrance boost (lifts muted colors without oversaturating already-saturated hues)
        float lum = dot(col, vec3(0.2126, 0.7152, 0.0722));
        float maxC = max(col.r, max(col.g, col.b));
        float minC = min(col.r, min(col.g, col.b));
        float sat = maxC - minC;
        col = mix(vec3(lum), col, 1.0 + 0.11 * (1.0 - sat));
        // Subtle S-curve micro-contrast
        col = clamp((col - 0.5) * 1.045 + 0.5, 0.0, 1.0);
    } else if (uColorMode == 2) {
        // Cinematic Warm
        vec3 mapped = ACESFilm(col * 1.18);
        col = mix(col, mapped, 0.62);
        // Split-tone: cool shadows, warm highlights
        float lum = dot(col, vec3(0.2126, 0.7152, 0.0722));
        vec3 shadowTint = vec3(0.95, 0.98, 1.05);
        vec3 highTint   = vec3(1.06, 1.01, 0.94);
        col *= mix(shadowTint, highTint, smoothstep(0.15, 0.85, lum));
        col = clamp((col - 0.5) * 1.08 + 0.5, 0.0, 1.0);
    } else if (uColorMode == 3) {
        // Vivid Arcade
        vec3 mapped = ACESFilm(col * 1.12);
        col = mix(col, mapped, 0.22);
        float lum = dot(col, vec3(0.2126, 0.7152, 0.0722));
        col = mix(vec3(lum), col, 1.20);
        col = clamp((col - 0.5) * 1.06 + 0.5, 0.0, 1.0);
    }

    // 7. Subtle Vignette
    if (uVignette > 0.001) {
        vec2 c = uv - vec2(0.5);
        float vig = 1.0 - dot(c, c) * (uVignette * 2.1);
        col *= clamp(vig, 0.60, 1.0);
    }

    FragColor = vec4(clamp(col, 0.0, 1.0), 1.0);
}
)GLSL";

// ============================================================================
// Runtime Settings & Active Explosion Effects
// ============================================================================

struct RemasterSettings {
    bool  enabled        = false;
    int   colorMode      = 1;     // 0=Off, 1=Crisp Remaster, 2=Cinematic Warm, 3=Vivid Arcade
    float casStrength    = 0.55f;
    float vignette       = 0.12f;
    float bloomStrength  = 0.34f;
    float lightMult      = 1.0f;
    float shockMult      = 1.0f;
    bool  impactCaEnable = true;
    float sparksMult     = 1.0f;
};

constexpr int kMaxActiveBlasts = 8;
constexpr int kMaxSparks       = 48;
constexpr int kMaxDust         = 28;
constexpr size_t OFF_TURNSTATS_WIND = 0x54;

struct ActiveDust {
    bool  active = false;
    float worldX = 0.0f;
    float worldY = 0.0f;
    float velX   = 0.0f;
    float velY   = 0.0f;
    float age    = 0.0f;
    float maxAge = 4.0f;
    float radius = 24.0f;
    float seed   = 0.0f;
};

struct ActiveSpark {
    bool  active  = false;
    bool  isEmber = false;
    float worldX  = 0.0f;
    float worldY  = 0.0f;
    float velX    = 0.0f;
    float velY    = 0.0f;
    float age     = 0.0f;
    float maxAge  = 1.0f;
    float size    = 1.0f;
    float phase   = 0.0f;
};

struct ActiveBlast {
    bool  active       = false;
    float worldX       = 0.0f;
    float worldY       = 0.0f;
    float radius       = 80.0f;
    float power        = 1.0f;   // normalized [0.35 .. 1.6]
    float age          = 0.0f;
    float maxAge       = 2.1f;
    float colorR       = 1.0f;
    float colorG       = 0.62f;
    float colorB       = 0.24f;
};

struct GlResources {
    HGLRC  ctx          = nullptr;
    int    width        = 0;
    int    height       = 0;
    bool   initAttempted = false;
    bool   ready        = false;

    GLuint vao          = 0;
    GLuint progPrefilt  = 0;
    GLuint progDown     = 0;
    GLuint progUp       = 0;
    GLuint progComp     = 0;
    GLuint progSparks   = 0;
    GLuint progDust     = 0;

    GLuint sceneFbo     = 0;
    GLuint sceneTex     = 0;

    GLuint bloomDown0Fbo = 0;
    GLuint bloomDown0Tex = 0;
    GLuint bloomDown1Fbo = 0;
    GLuint bloomDown1Tex = 0;
    GLuint bloomUp0Fbo   = 0;
    GLuint bloomUp0Tex   = 0;

    // Cached uniform locations
    GLint uPre_Src       = -1;
    GLint uPre_Texel     = -1;
    GLint uDown_Src      = -1;
    GLint uDown_Texel    = -1;
    GLint uDown_Off      = -1;
    GLint uUp_Src        = -1;
    GLint uUp_Texel      = -1;
    GLint uUp_Off        = -1;

    GLint uComp_Scene    = -1;
    GLint uComp_Bloom    = -1;
    GLint uComp_Texel    = -1;
    GLint uComp_Aspect   = -1;
    GLint uComp_Time     = -1;
    GLint uComp_Color    = -1;
    GLint uComp_Cas      = -1;
    GLint uComp_BloomStr = -1;
    GLint uComp_Vig      = -1;
    GLint uComp_Trauma   = -1;
    GLint uComp_CaEn     = -1;
    GLint uComp_Sparks   = -1;
    GLint uComp_ShkCnt   = -1;
    GLint uComp_ShkPos   = -1;
    GLint uComp_ShkMeta  = -1;
    GLint uComp_LgtCnt   = -1;
    GLint uComp_LgtPos   = -1;
    GLint uComp_LgtCol   = -1;

    GLint uSpk_Aspect    = -1;
    GLint uSpk_Mult      = -1;
    GLint uSpk_Count     = -1;
    GLint uSpk_Seg       = -1;
    GLint uSpk_Meta      = -1;

    GLint uDst_Aspect    = -1;
    GLint uDst_Time      = -1;
    GLint uDst_Mult      = -1;
    GLint uDst_Count     = -1;
    GLint uDst_PosRad    = -1;
    GLint uDst_Meta      = -1;
};

using SwapBuffersFn = BOOL (WINAPI*)(HDC hdc);
using WorldToHudFn  = float* (__cdecl*)(float* outHudPos, const float* worldPos);

constexpr size_t OFF_CAM_EYE_X   = 0x124;
constexpr size_t OFF_CAM_EYE_Y   = 0x128;
constexpr size_t OFF_CAM_SHAKE_X = 0x13C;
constexpr size_t OFF_CAM_SHAKE_Y = 0x140;

const ModRegistry* g_registry = nullptr;
LogFn              g_log      = nullptr;
GlProcs            g_gl       = {};
GlResources        g_res      = {};

std::mutex         g_blastMtx;
ActiveBlast        g_blasts[kMaxActiveBlasts] = {};
ActiveSpark        g_sparks[kMaxSparks]       = {};
ActiveDust         g_dust[kMaxDust]           = {};
uint32_t           g_sparkRng                 = 0x6D2B79F5u;
uint32_t           g_blastLogCount = 0;

float GetCurrentWindSpeed() {
    const auto& a = projectwmd::addr::Get();
    if (!a.resolved || !a.g_wind_root) return 0.0f;
    void* root = *reinterpret_cast<void* const*>(a.g_wind_root);
    if (!root) return 0.0f;
    void* inner = *reinterpret_cast<void* const*>(static_cast<const uint8_t*>(root) + 0x3034);
    if (!inner) return 0.0f;
    float w = 0.0f;
    std::memcpy(&w, static_cast<const uint8_t*>(inner) + 0x12C8, sizeof(float));
    if (!std::isfinite(w)) return 0.0f;
    return std::clamp(w, -4.0f, 4.0f);
}

float FastSparkRand01() {
    g_sparkRng ^= g_sparkRng << 13;
    g_sparkRng ^= g_sparkRng >> 17;
    g_sparkRng ^= g_sparkRng << 5;
    return static_cast<float>(g_sparkRng & 0x00FFFFFFu) / static_cast<float>(0x01000000u);
}

SwapBuffersFn      g_origSwapBuffers    = nullptr;
SwapBuffersFn      g_origWglSwapBuffers = nullptr;
bool               g_hookedQwindows     = false;
bool               g_hookedExe          = false;
bool               g_hookedGlut         = false;
bool               g_loggedFirstFrame   = false;

LARGE_INTEGER      g_qpcFreq            = {};
LARGE_INTEGER      g_lastQpc            = {};
float              g_elapsedTime        = 0.0f;

// ============================================================================
// Settings Helper
// ============================================================================

bool IsBoolEnabled(const std::string& val) {
    return val != "false" && val != "FALSE" && val != "OFF" && val != "Off" && val != "off" && val != "0";
}

RemasterSettings ReadSettings() {
    RemasterSettings out{};
    if (!g_registry) return out;

    const int count = g_registry->Count();
    const ModEntry* mod = nullptr;
    for (int i = 0; i < count; ++i) {
        const ModEntry* e = g_registry->Get(i);
        if (e && e->id == "visual_remaster") {
            mod = e;
            break;
        }
    }
    if (!mod || !mod->enabled) {
        out.enabled = false;
        return out;
    }
    out.enabled = true;

    const std::string color = mod->GetSettingValue("color_preset");
    if (color == "Off")                 out.colorMode = 0;
    else if (color == "Cinematic Warm") out.colorMode = 2;
    else if (color == "Vivid Arcade")   out.colorMode = 3;
    else                                out.colorMode = 1; // Crisp Remaster

    const std::string cas = mod->GetSettingValue("cas_sharpening");
    if (cas == "Off")         out.casStrength = 0.0f;
    else if (cas == "Subtle") out.casStrength = 0.30f;
    else if (cas == "Strong") out.casStrength = 0.85f;
    else                      out.casStrength = 0.55f; // Normal

    const std::string vig = mod->GetSettingValue("vignette");
    if (vig == "Off")         out.vignette = 0.0f;
    else if (vig == "Normal") out.vignette = 0.24f;
    else                      out.vignette = 0.11f; // Subtle

    const std::string bloom = mod->GetSettingValue("bloom_strength");
    if (bloom == "Off")         out.bloomStrength = 0.0f;
    else if (bloom == "Subtle") out.bloomStrength = 0.18f;
    else if (bloom == "Strong") out.bloomStrength = 0.58f;
    else                        out.bloomStrength = 0.34f; // Normal

    const std::string light = mod->GetSettingValue("explosion_lighting");
    if (light == "Off")         out.lightMult = 0.0f;
    else if (light == "Subtle") out.lightMult = 0.55f;
    else if (light == "Strong") out.lightMult = 1.55f;
    else                        out.lightMult = 1.00f; // Normal

    const std::string shock = mod->GetSettingValue("shockwave");
    if (shock == "Off")         out.shockMult = 0.0f;
    else if (shock == "Subtle") out.shockMult = 0.55f;
    else if (shock == "Strong") out.shockMult = 1.55f;
    else                        out.shockMult = 1.00f; // Normal

    out.impactCaEnable = IsBoolEnabled(mod->GetSettingValue("impact_ca"));

    const std::string sparks = mod->GetSettingValue("explosion_sparks");
    if (sparks == "Off")         out.sparksMult = 0.0f;
    else if (sparks == "Subtle") out.sparksMult = 0.55f;
    else if (sparks == "Strong") out.sparksMult = 1.55f;
    else                         out.sparksMult = 1.00f; // Normal
    return out;
}

// ============================================================================
// OpenGL Loader & Resource Management
// ============================================================================

void* LoadGlProc(const char* name) {
    void* p = reinterpret_cast<void*>(wglGetProcAddress(name));
    if (p == nullptr || p == reinterpret_cast<void*>(0x1) ||
        p == reinterpret_cast<void*>(0x2) || p == reinterpret_cast<void*>(0x3) ||
        p == reinterpret_cast<void*>(-1)) {
        HMODULE ogl = GetModuleHandleA("opengl32.dll");
        if (ogl) p = reinterpret_cast<void*>(GetProcAddress(ogl, name));
    }
    return p;
}

bool LoadAllGlProcs() {
    if (g_gl.loaded) return g_gl.valid;
    g_gl.loaded = true;

#define LOAD_GL(field, name) g_gl.field = reinterpret_cast<decltype(g_gl.field)>(LoadGlProc(name))
    LOAD_GL(ActiveTexture,          "glActiveTexture");
    LOAD_GL(GenFramebuffers,        "glGenFramebuffers");
    LOAD_GL(DeleteFramebuffers,     "glDeleteFramebuffers");
    LOAD_GL(BindFramebuffer,        "glBindFramebuffer");
    LOAD_GL(FramebufferTexture2D,   "glFramebufferTexture2D");
    LOAD_GL(CheckFramebufferStatus, "glCheckFramebufferStatus");
    LOAD_GL(BlitFramebuffer,        "glBlitFramebuffer");
    LOAD_GL(CreateShader,           "glCreateShader");
    LOAD_GL(ShaderSource,           "glShaderSource");
    LOAD_GL(CompileShader,          "glCompileShader");
    LOAD_GL(GetShaderiv,            "glGetShaderiv");
    LOAD_GL(GetShaderInfoLog,       "glGetShaderInfoLog");
    LOAD_GL(DeleteShader,           "glDeleteShader");
    LOAD_GL(CreateProgram,          "glCreateProgram");
    LOAD_GL(AttachShader,           "glAttachShader");
    LOAD_GL(LinkProgram,            "glLinkProgram");
    LOAD_GL(GetProgramiv,           "glGetProgramiv");
    LOAD_GL(GetProgramInfoLog,      "glGetProgramInfoLog");
    LOAD_GL(DeleteProgram,          "glDeleteProgram");
    LOAD_GL(UseProgram,             "glUseProgram");
    LOAD_GL(GetUniformLocation,     "glGetUniformLocation");
    LOAD_GL(Uniform1i,              "glUniform1i");
    LOAD_GL(Uniform1f,              "glUniform1f");
    LOAD_GL(Uniform2f,              "glUniform2f");
    LOAD_GL(Uniform4fv,             "glUniform4fv");
    LOAD_GL(GenVertexArrays,        "glGenVertexArrays");
    LOAD_GL(DeleteVertexArrays,     "glDeleteVertexArrays");
    LOAD_GL(BindVertexArray,        "glBindVertexArray");
#undef LOAD_GL

    g_gl.valid = g_gl.ActiveTexture && g_gl.GenFramebuffers && g_gl.DeleteFramebuffers &&
                 g_gl.BindFramebuffer && g_gl.FramebufferTexture2D && g_gl.CheckFramebufferStatus &&
                 g_gl.BlitFramebuffer && g_gl.CreateShader && g_gl.ShaderSource &&
                 g_gl.CompileShader && g_gl.GetShaderiv && g_gl.DeleteShader &&
                 g_gl.CreateProgram && g_gl.AttachShader && g_gl.LinkProgram &&
                 g_gl.GetProgramiv && g_gl.DeleteProgram && g_gl.UseProgram &&
                 g_gl.GetUniformLocation && g_gl.Uniform1i && g_gl.Uniform1f &&
                 g_gl.Uniform2f && g_gl.Uniform4fv && g_gl.GenVertexArrays &&
                 g_gl.DeleteVertexArrays && g_gl.BindVertexArray;

    if (g_log) {
        const char* ver = reinterpret_cast<const char*>(glGetString(GL_VERSION));
        const char* ren = reinterpret_cast<const char*>(glGetString(GL_RENDERER));
        g_log("[VisualRemaster] OpenGL context: ver='%s' renderer='%s' procs=%d",
              ver ? ver : "?", ren ? ren : "?", g_gl.valid ? 1 : 0);
    }
    return g_gl.valid;
}

GLuint CompileShader(GLenum type, const char* src, const char* label) {
    GLuint s = g_gl.CreateShader(type);
    if (!s) return 0;
    g_gl.ShaderSource(s, 1, &src, nullptr);
    g_gl.CompileShader(s);
    GLint ok = 0;
    g_gl.GetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char buf[512] = {};
        if (g_gl.GetShaderInfoLog) g_gl.GetShaderInfoLog(s, sizeof(buf) - 1, nullptr, buf);
        if (g_log) g_log("[VisualRemaster] ERROR compiling %s shader: %s", label, buf);
        g_gl.DeleteShader(s);
        return 0;
    }
    return s;
}

GLuint BuildProgram(const char* vertSrc, const char* fragSrc, const char* label) {
    GLuint vs = CompileShader(GL_VERTEX_SHADER, vertSrc, label);
    if (!vs) return 0;
    GLuint fs = CompileShader(GL_FRAGMENT_SHADER, fragSrc, label);
    if (!fs) {
        g_gl.DeleteShader(vs);
        return 0;
    }
    GLuint prog = g_gl.CreateProgram();
    g_gl.AttachShader(prog, vs);
    g_gl.AttachShader(prog, fs);
    g_gl.LinkProgram(prog);
    g_gl.DeleteShader(vs);
    g_gl.DeleteShader(fs);

    GLint ok = 0;
    g_gl.GetProgramiv(prog, GL_LINK_STATUS, &ok);
    if (!ok) {
        char buf[512] = {};
        if (g_gl.GetProgramInfoLog) g_gl.GetProgramInfoLog(prog, sizeof(buf) - 1, nullptr, buf);
        if (g_log) g_log("[VisualRemaster] ERROR linking %s program: %s", label, buf);
        g_gl.DeleteProgram(prog);
        return 0;
    }
    return prog;
}

void DestroyFboPair(GLuint& fbo, GLuint& tex) {
    if (fbo) { g_gl.DeleteFramebuffers(1, &fbo); fbo = 0; }
    if (tex) { glDeleteTextures(1, &tex); tex = 0; }
}

bool CreateFboPair(GLuint& fbo, GLuint& tex, int w, int h, GLenum internalFmt, GLenum type) {
    DestroyFboPair(fbo, tex);
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, internalFmt, w, h, 0, GL_RGBA, type, nullptr);

    g_gl.GenFramebuffers(1, &fbo);
    g_gl.BindFramebuffer(GL_FRAMEBUFFER, fbo);
    g_gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);

    GLenum status = g_gl.CheckFramebufferStatus(GL_FRAMEBUFFER);
    if (status != GL_FRAMEBUFFER_COMPLETE && internalFmt == GL_RGBA16F) {
        // Graceful fallback to RGBA8 if RGBA16F FBO is unsupported
        glBindTexture(GL_TEXTURE_2D, tex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        status = g_gl.CheckFramebufferStatus(GL_FRAMEBUFFER);
    }
    return status == GL_FRAMEBUFFER_COMPLETE;
}

void DestroyAllResources() {
    if (!g_gl.valid) return;
    DestroyFboPair(g_res.sceneFbo,      g_res.sceneTex);
    DestroyFboPair(g_res.bloomDown0Fbo, g_res.bloomDown0Tex);
    DestroyFboPair(g_res.bloomDown1Fbo, g_res.bloomDown1Tex);
    DestroyFboPair(g_res.bloomUp0Fbo,   g_res.bloomUp0Tex);
    if (g_res.progPrefilt) { g_gl.DeleteProgram(g_res.progPrefilt); g_res.progPrefilt = 0; }
    if (g_res.progDown)    { g_gl.DeleteProgram(g_res.progDown);    g_res.progDown    = 0; }
    if (g_res.progUp)      { g_gl.DeleteProgram(g_res.progUp);      g_res.progUp      = 0; }
    if (g_res.progComp)    { g_gl.DeleteProgram(g_res.progComp);    g_res.progComp    = 0; }
    if (g_res.progSparks)  { g_gl.DeleteProgram(g_res.progSparks);  g_res.progSparks  = 0; }
    if (g_res.progDust)    { g_gl.DeleteProgram(g_res.progDust);    g_res.progDust    = 0; }
    if (g_res.vao)         { g_gl.DeleteVertexArrays(1, &g_res.vao); g_res.vao        = 0; }
    g_res.width = 0;
    g_res.height = 0;
    g_res.ready = false;
}

bool EnsureResources(HGLRC ctx, int w, int h) {
    if (w < 320 || h < 200) return false;
    if (!LoadAllGlProcs()) return false;

    if (g_res.ctx != ctx) {
        // Context changed (or first time): reset handles without deleting foreign context IDs
        g_res = GlResources{};
        g_res.ctx = ctx;
    }

    if (!g_res.initAttempted) {
        g_res.initAttempted = true;
        g_gl.GenVertexArrays(1, &g_res.vao);
        g_res.progPrefilt = BuildProgram(kVertFullscreen, kFragBloomPrefilter, "BloomPrefilter");
        g_res.progDown    = BuildProgram(kVertFullscreen, kFragKawaseDown,     "KawaseDown");
        g_res.progUp      = BuildProgram(kVertFullscreen, kFragKawaseUp,       "KawaseUp");
        g_res.progComp    = BuildProgram(kVertFullscreen, kFragComposite,      "Composite");
        g_res.progSparks  = BuildProgram(kVertFullscreen, kFragSparks,         "Sparks");
        g_res.progDust    = BuildProgram(kVertFullscreen, kFragDust,           "Dust");

        if (!g_res.vao || !g_res.progPrefilt || !g_res.progDown || !g_res.progUp || !g_res.progComp || !g_res.progSparks || !g_res.progDust) {
            if (g_log) g_log("[VisualRemaster] ERROR: GLSL program initialization failed; post-FX disabled.");
            return false;
        }

        g_res.uPre_Src       = g_gl.GetUniformLocation(g_res.progPrefilt, "uSrcTex");
        g_res.uPre_Texel     = g_gl.GetUniformLocation(g_res.progPrefilt, "uTexelSize");
        g_res.uDown_Src      = g_gl.GetUniformLocation(g_res.progDown,    "uSrcTex");
        g_res.uDown_Texel    = g_gl.GetUniformLocation(g_res.progDown,    "uTexelSize");
        g_res.uDown_Off      = g_gl.GetUniformLocation(g_res.progDown,    "uOffset");
        g_res.uUp_Src        = g_gl.GetUniformLocation(g_res.progUp,      "uSrcTex");
        g_res.uUp_Texel      = g_gl.GetUniformLocation(g_res.progUp,      "uTexelSize");
        g_res.uUp_Off        = g_gl.GetUniformLocation(g_res.progUp,      "uOffset");

        g_res.uComp_Scene    = g_gl.GetUniformLocation(g_res.progComp, "uSceneTex");
        g_res.uComp_Bloom    = g_gl.GetUniformLocation(g_res.progComp, "uBloomTex");
        g_res.uComp_Texel    = g_gl.GetUniformLocation(g_res.progComp, "uTexelSize");
        g_res.uComp_Aspect   = g_gl.GetUniformLocation(g_res.progComp, "uAspect");
        g_res.uComp_Time     = g_gl.GetUniformLocation(g_res.progComp, "uTime");
        g_res.uComp_Color    = g_gl.GetUniformLocation(g_res.progComp, "uColorMode");
        g_res.uComp_Cas      = g_gl.GetUniformLocation(g_res.progComp, "uCasStrength");
        g_res.uComp_BloomStr = g_gl.GetUniformLocation(g_res.progComp, "uBloomStrength");
        g_res.uComp_Vig      = g_gl.GetUniformLocation(g_res.progComp, "uVignette");
        g_res.uComp_Trauma   = g_gl.GetUniformLocation(g_res.progComp, "uTrauma");
        g_res.uComp_CaEn     = g_gl.GetUniformLocation(g_res.progComp, "uImpactCaEnable");
        g_res.uComp_Sparks   = g_gl.GetUniformLocation(g_res.progComp, "uSparksMult");
        g_res.uComp_ShkCnt   = g_gl.GetUniformLocation(g_res.progComp, "uShockCount");
        g_res.uComp_ShkPos   = g_gl.GetUniformLocation(g_res.progComp, "uShockPosRad");
        g_res.uComp_ShkMeta  = g_gl.GetUniformLocation(g_res.progComp, "uShockMeta");
        g_res.uComp_LgtCnt   = g_gl.GetUniformLocation(g_res.progComp, "uLightCount");
        g_res.uComp_LgtPos   = g_gl.GetUniformLocation(g_res.progComp, "uLightPosRad");
        g_res.uComp_LgtCol   = g_gl.GetUniformLocation(g_res.progComp, "uLightColor");

        g_res.uSpk_Aspect    = g_gl.GetUniformLocation(g_res.progSparks, "uAspect");
        g_res.uSpk_Mult      = g_gl.GetUniformLocation(g_res.progSparks, "uSparksMult");
        g_res.uSpk_Count     = g_gl.GetUniformLocation(g_res.progSparks, "uSparkCount");
        g_res.uSpk_Seg       = g_gl.GetUniformLocation(g_res.progSparks, "uSparkSeg");
        g_res.uSpk_Meta      = g_gl.GetUniformLocation(g_res.progSparks, "uSparkMeta");

        g_res.uDst_Aspect    = g_gl.GetUniformLocation(g_res.progDust, "uAspect");
        g_res.uDst_Time      = g_gl.GetUniformLocation(g_res.progDust, "uTime");
        g_res.uDst_Mult      = g_gl.GetUniformLocation(g_res.progDust, "uSparksMult");
        g_res.uDst_Count     = g_gl.GetUniformLocation(g_res.progDust, "uDustCount");
        g_res.uDst_PosRad    = g_gl.GetUniformLocation(g_res.progDust, "uDustPosRad");
        g_res.uDst_Meta      = g_gl.GetUniformLocation(g_res.progDust, "uDustMeta");

        if (g_log) g_log("[VisualRemaster] GLSL 330 shaders compiled & linked OK!");
    }

    if (!g_res.progComp) return false;

    if (g_res.width != w || g_res.height != h || !g_res.ready) {
        const int w2 = std::max(1, w / 2);
        const int h2 = std::max(1, h / 2);
        const int w4 = std::max(1, w / 4);
        const int h4 = std::max(1, h / 4);

        bool ok = CreateFboPair(g_res.sceneFbo,      g_res.sceneTex,      w,  h,  GL_RGBA8,   GL_UNSIGNED_BYTE) &&
                  CreateFboPair(g_res.bloomDown0Fbo, g_res.bloomDown0Tex, w2, h2, GL_RGBA16F, GL_HALF_FLOAT) &&
                  CreateFboPair(g_res.bloomDown1Fbo, g_res.bloomDown1Tex, w4, h4, GL_RGBA16F, GL_HALF_FLOAT) &&
                  CreateFboPair(g_res.bloomUp0Fbo,   g_res.bloomUp0Tex,   w2, h2, GL_RGBA16F, GL_HALF_FLOAT);

        g_res.width  = w;
        g_res.height = h;
        g_res.ready  = ok;
        if (g_log) {
            g_log("[VisualRemaster] Framebuffers %s (%dx%d, bloom %dx%d -> %dx%d)",
                  ok ? "ready" : "FAILED", w, h, w2, h2, w4, h4);
        }
    }
    return g_res.ready;
}

// ============================================================================
// World -> OpenGL Screen UV Projection (Zoom-aware via native WorldToHUD)
// ============================================================================

bool ProjectWorldToScreenUV(float worldX, float worldY, float worldRadius,
                            int vpW, int vpH,
                            float& outUvX, float& outUvY, float& outRadUV) {
    const auto& a = projectwmd::addr::Get();
    if (!a.resolved || !a.fn_world_to_hud || !a.g_cameraman) return false;

    void* cam = *reinterpret_cast<void* const*>(a.g_cameraman);
    if (!cam) return false;

    const auto* camBytes = static_cast<const uint8_t*>(cam);
    float camX = 0.0f, camY = 0.0f;
    float shakeX = 0.0f, shakeY = 0.0f;
    std::memcpy(&camX,   camBytes + OFF_CAM_EYE_X,   sizeof(float));
    std::memcpy(&camY,   camBytes + OFF_CAM_EYE_Y,   sizeof(float));
    std::memcpy(&shakeX, camBytes + OFF_CAM_SHAKE_X, sizeof(float));
    std::memcpy(&shakeY, camBytes + OFF_CAM_SHAKE_Y, sizeof(float));
    camX += shakeX;
    camY += shakeY;

    auto worldToHud = reinterpret_cast<WorldToHudFn>(a.fn_world_to_hud);

    const float centerWorld[3] = { camX, camY, 0.0f };
    const float rightWorld[3]  = { camX + 100.0f, camY, 0.0f };
    const float targetWorld[3] = { worldX, worldY, 0.0f };

    float centerHud[3] = {};
    float rightHud[3]  = {};
    float targetHud[3] = {};

    worldToHud(centerHud, centerWorld);
    worldToHud(rightHud,  rightWorld);
    worldToHud(targetHud, targetWorld);

    const float aspect = (vpH > 0) ? (static_cast<float>(vpW) / static_cast<float>(vpH)) : (16.0f / 9.0f);
    float halfW = 540.0f * aspect;
    float halfH = 540.0f;
    // Auto-adapt if WorldToHUD outputs [0..W, 0..H] instead of centered [-W/2..W/2, -H/2..H/2]
    if (std::fabs(centerHud[0]) > 150.0f && std::fabs(centerHud[1]) > 100.0f) {
        halfW = std::fabs(centerHud[0]);
        halfH = std::fabs(centerHud[1]);
    }

    if (halfW < 10.0f || halfH < 10.0f) return false;

    outUvX = 0.5f + (targetHud[0] - centerHud[0]) / (2.0f * halfW);
    outUvY = 0.5f + (targetHud[1] - centerHud[1]) / (2.0f * halfH);

    const float hudPer100 = std::fabs(rightHud[0] - centerHud[0]);
    const float screenH   = (hudPer100 > 0.1f) ? ((worldRadius / 100.0f) * hudPer100 / (2.0f * halfH)) : 0.08f;
    outRadUV = std::clamp(screenH, 0.025f, 0.38f);
    return true;
}

struct CamUvBasis {
    bool  valid      = false;
    float camX       = 0.0f;
    float camY       = 0.0f;
    float uvPerWorldX = 0.0f;
    float uvPerWorldY = 0.0f;

    void Project(float wx, float wy, float& u, float& v) const {
        u = 0.5f + (wx - camX) * uvPerWorldX;
        v = 0.5f + (wy - camY) * uvPerWorldY;
    }
};

CamUvBasis ComputeCamUvBasis(int vpW, int vpH) {
    CamUvBasis out{};
    const auto& a = projectwmd::addr::Get();
    if (!a.resolved || !a.fn_world_to_hud || !a.g_cameraman) return out;

    void* cam = *reinterpret_cast<void* const*>(a.g_cameraman);
    if (!cam) return out;

    const auto* camBytes = static_cast<const uint8_t*>(cam);
    float shakeX = 0.0f, shakeY = 0.0f;
    std::memcpy(&out.camX, camBytes + OFF_CAM_EYE_X,   sizeof(float));
    std::memcpy(&out.camY, camBytes + OFF_CAM_EYE_Y,   sizeof(float));
    std::memcpy(&shakeX,   camBytes + OFF_CAM_SHAKE_X, sizeof(float));
    std::memcpy(&shakeY,   camBytes + OFF_CAM_SHAKE_Y, sizeof(float));
    out.camX += shakeX;
    out.camY += shakeY;

    auto worldToHud = reinterpret_cast<WorldToHudFn>(a.fn_world_to_hud);
    const float cW[3] = { out.camX,          out.camY,          0.0f };
    const float rW[3] = { out.camX + 100.0f, out.camY,          0.0f };
    const float uW[3] = { out.camX,          out.camY + 100.0f, 0.0f };

    float cH[3] = {}, rH[3] = {}, uH[3] = {};
    worldToHud(cH, cW);
    worldToHud(rH, rW);
    worldToHud(uH, uW);

    const float aspect = (vpH > 0) ? (static_cast<float>(vpW) / static_cast<float>(vpH)) : (16.0f / 9.0f);
    float halfW = 540.0f * aspect;
    float halfH = 540.0f;
    if (std::fabs(cH[0]) > 150.0f && std::fabs(cH[1]) > 100.0f) {
        halfW = std::fabs(cH[0]);
        halfH = std::fabs(cH[1]);
    }
    if (halfW < 10.0f || halfH < 10.0f) return out;

    out.uvPerWorldX = (rH[0] - cH[0]) / (200.0f * halfW);
    out.uvPerWorldY = (uH[1] - cH[1]) / (200.0f * halfH);
    out.valid = true;
    return out;
}

// ============================================================================
// Post-Processing Frame Execution (called right before SwapBuffers)
// ============================================================================

void RenderPostProcess(HDC hdc) {
    const RemasterSettings cfg = ReadSettings();
    if (!cfg.enabled) return;

    // Early out if every single visual feature is turned off
    if (cfg.colorMode == 0 && cfg.casStrength <= 0.001f && cfg.vignette <= 0.001f &&
        cfg.bloomStrength <= 0.001f && cfg.lightMult <= 0.001f &&
        cfg.shockMult <= 0.001f && cfg.sparksMult <= 0.001f && !cfg.impactCaEnable) {
        return;
    }

    HGLRC ctx = wglGetCurrentContext();
    if (!ctx) return;

    // Measure wall-clock dt for FPS-independent animation (60 FPS, 120 FPS, etc.)
    if (g_qpcFreq.QuadPart == 0) {
        QueryPerformanceFrequency(&g_qpcFreq);
        QueryPerformanceCounter(&g_lastQpc);
    }
    LARGE_INTEGER nowQpc = {};
    QueryPerformanceCounter(&nowQpc);
    float dt = 1.0f / 60.0f;
    if (g_qpcFreq.QuadPart > 0) {
        dt = static_cast<float>(nowQpc.QuadPart - g_lastQpc.QuadPart) / static_cast<float>(g_qpcFreq.QuadPart);
        dt = std::clamp(dt, 0.001f, 0.05f);
    }
    g_lastQpc = nowQpc;
    g_elapsedTime += dt;

    // Determine backbuffer dimensions from current window client rect (fallback to GL_VIEWPORT)
    int vpW = 0;
    int vpH = 0;
    HWND hwnd = WindowFromDC(hdc);
    if (hwnd) {
        RECT rc = {};
        if (GetClientRect(hwnd, &rc)) {
            vpW = rc.right - rc.left;
            vpH = rc.bottom - rc.top;
        }
    }
    GLint prevViewport[4] = {};
    glGetIntegerv(GL_VIEWPORT, prevViewport);
    if (vpW < 320 || vpH < 200) {
        vpW = prevViewport[2];
        vpH = prevViewport[3];
    }
    if (vpW < 320 || vpH < 200) return;

    // Save OpenGL state we might touch
    GLint     prevDrawFbo   = 0;
    GLint     prevReadFbo   = 0;
    GLint     prevProgram   = 0;
    GLint     prevVao       = 0;
    GLint     prevActiveTex = GL_TEXTURE0;
    GLint     prevTex0      = 0;
    GLint     prevTex1      = 0;
    GLboolean prevScissor   = glIsEnabled(GL_SCISSOR_TEST);
    GLboolean prevBlend     = glIsEnabled(GL_BLEND);
    GLboolean prevDepth     = glIsEnabled(GL_DEPTH_TEST);
    GLboolean prevCull      = glIsEnabled(GL_CULL_FACE);
    GLboolean prevSrgb      = glIsEnabled(GL_FRAMEBUFFER_SRGB);

    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &prevDrawFbo);
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &prevReadFbo);
    glGetIntegerv(GL_CURRENT_PROGRAM,          &prevProgram);
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING,     &prevVao);
    glGetIntegerv(GL_ACTIVE_TEXTURE,           &prevActiveTex);

    if (!EnsureResources(ctx, vpW, vpH)) {
        g_gl.BindFramebuffer(GL_DRAW_FRAMEBUFFER, static_cast<GLuint>(prevDrawFbo));
        g_gl.BindFramebuffer(GL_READ_FRAMEBUFFER, static_cast<GLuint>(prevReadFbo));
        return;
    }

    g_gl.ActiveTexture(GL_TEXTURE0);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &prevTex0);
    g_gl.ActiveTexture(GL_TEXTURE1);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &prevTex1);

    // Advance active explosion effects & build shader uniform arrays
    float shockPosRad[kMaxActiveBlasts * 4] = {};
    float shockMeta[kMaxActiveBlasts * 4]   = {};
    float lightPosRad[kMaxActiveBlasts * 4] = {};
    float lightColor[kMaxActiveBlasts * 4]  = {};
    float sparkSeg[kMaxSparks * 4]          = {};
    float sparkMeta[kMaxSparks * 4]         = {};
    float dustPosRad[kMaxDust * 4]          = {};
    float dustMeta[kMaxDust * 4]            = {};
    int shockCount = 0;
    int lightCount = 0;
    int sparkCount = 0;
    int dustCount  = 0;

    const CamUvBasis camBasis = ComputeCamUvBasis(vpW, vpH);
    const float windSpeed     = GetCurrentWindSpeed();

    {
        std::lock_guard<std::mutex> lock(g_blastMtx);
        for (int i = 0; i < kMaxActiveBlasts; ++i) {
            ActiveBlast& b = g_blasts[i];
            if (!b.active) continue;

            b.age += dt;
            if (b.age >= b.maxAge) {
                b.active = false;
                continue;
            }

            float uvX = 0.5f, uvY = 0.5f, radUV = 0.08f;
            if (!ProjectWorldToScreenUV(b.worldX, b.worldY, b.radius, vpW, vpH, uvX, uvY, radUV)) {
                continue;
            }
            // Skip blasts far outside screen bounds
            if (uvX < -0.55f || uvX > 1.55f || uvY < -0.55f || uvY > 1.55f) {
                continue;
            }

            // 1) Expanding Shockwave + Lingering Crater Heat-Haze
            if (cfg.shockMult > 0.001f && shockCount < kMaxActiveBlasts) {
                const float shockDur = 0.42f + 0.22f * b.power;
                float ringRad = 0.0f;
                float ringStr = 0.0f;
                float ringW   = 0.035f;

                if (b.age < shockDur) {
                    const float t = b.age / shockDur;
                    const float eased = 1.0f - (1.0f - t) * (1.0f - t);
                    ringRad = radUV * (0.25f + 3.4f * eased);
                    ringW   = std::clamp(radUV * (0.38f + 0.45f * t), 0.018f, 0.11f);
                    ringStr = (1.0f - t) * (1.0f - t) * 0.022f * b.power * cfg.shockMult;
                }

                // Heat-haze lingers gently over the blast crater for ~2.0s
                const float hazeFade = std::clamp(1.0f - (b.age / b.maxAge), 0.0f, 1.0f);
                const float hazeStr  = hazeFade * hazeFade * 0.0024f * std::min(b.power, 1.3f) * cfg.shockMult;

                if (ringStr > 0.0004f || hazeStr > 0.0003f) {
                    const int idx = shockCount * 4;
                    shockPosRad[idx + 0] = uvX;
                    shockPosRad[idx + 1] = uvY;
                    shockPosRad[idx + 2] = ringRad;
                    shockPosRad[idx + 3] = ringStr;

                    shockMeta[idx + 0]   = ringW;
                    shockMeta[idx + 1]   = hazeStr;
                    shockMeta[idx + 2]   = radUV;
                    shockMeta[idx + 3]   = b.age;
                    ++shockCount;

                    // Secondary pressure wave on heavy blasts
                    if (b.power >= 1.10f && ringStr > 0.0008f && shockCount < kMaxActiveBlasts) {
                        const int idx2 = shockCount * 4;
                        shockPosRad[idx2 + 0] = uvX;
                        shockPosRad[idx2 + 1] = uvY;
                        shockPosRad[idx2 + 2] = ringRad * 0.62f;
                        shockPosRad[idx2 + 3] = ringStr * 0.45f;
                        shockMeta[idx2 + 0]   = ringW * 0.78f;
                        shockMeta[idx2 + 1]   = 0.0f;
                        shockMeta[idx2 + 2]   = radUV;
                        shockMeta[idx2 + 3]   = b.age;
                        ++shockCount;
                    }
                }
            }

            // 2) Dynamic 2D Radial Explosion Point-Light + Brief Impact Flash
            if (cfg.lightMult > 0.001f && lightCount < kMaxActiveBlasts) {
                const float lightDur = 0.48f + 0.28f * b.power;
                if (b.age < lightDur) {
                    const float t = b.age / lightDur;
                    const float falloff = std::exp(-t * 3.2f) * (1.0f - t);
                    const float lightRad = radUV * (2.6f + 1.4f * t);
                    const float inten = falloff * 0.58f * b.power * cfg.lightMult;

                    // Punchy 60ms white-gold core flash right on impact
                    const float coreFlash = (b.age < 0.085f)
                        ? ((1.0f - b.age / 0.085f) * 0.42f * std::min(b.power, 1.35f) * cfg.lightMult)
                        : 0.0f;

                    if (inten > 0.005f || coreFlash > 0.005f) {
                        const int idx = lightCount * 4;
                        lightPosRad[idx + 0] = uvX;
                        lightPosRad[idx + 1] = uvY;
                        lightPosRad[idx + 2] = lightRad;
                        lightPosRad[idx + 3] = inten;

                        lightColor[idx + 0]  = b.colorR;
                        lightColor[idx + 1]  = b.colorG;
                        lightColor[idx + 2]  = b.colorB;
                        lightColor[idx + 3]  = coreFlash;
                        ++lightCount;
                    }
                }
            }
        }

        // Advance world-space sparks & embers
        const float streakDt = std::max(dt, 0.011f);
        const float pxScale  = camBasis.valid ? std::fabs(camBasis.uvPerWorldY) : 0.001f;
        for (int i = 0; i < kMaxSparks; ++i) {
            ActiveSpark& s = g_sparks[i];
            if (!s.active) continue;

            s.age += dt;
            if (s.age >= s.maxAge) {
                s.active = false;
                continue;
            }

            if (s.isEmber) {
                const float drag = std::exp(-2.8f * dt);
                s.velX = s.velX * drag + (windSpeed * 42.0f + std::sin(s.age * 11.0f + s.phase) * 95.0f) * dt;
                s.velY = s.velY * drag - 180.0f * dt;
            } else {
                const float drag = std::exp(-1.9f * dt);
                s.velX *= drag;
                s.velY = s.velY * drag - 680.0f * dt;
            }

            s.worldX += s.velX * dt;
            s.worldY += s.velY * dt;

            if (cfg.sparksMult > 0.001f && camBasis.valid && sparkCount < kMaxSparks) {
                float headU = 0.0f, headV = 0.0f, tailU = 0.0f, tailV = 0.0f;
                camBasis.Project(s.worldX, s.worldY, headU, headV);
                if (headU < -0.15f || headU > 1.15f || headV < -0.15f || headV > 1.15f) {
                    continue;
                }
                const float tailWorldX = s.worldX - s.velX * streakDt;
                const float tailWorldY = s.worldY - s.velY * streakDt;
                camBasis.Project(tailWorldX, tailWorldY, tailU, tailV);

                const float lifeT = s.age / s.maxAge;
                const float fade  = (1.0f - lifeT) * (1.0f - lifeT * 0.6f);
                const float temp  = std::clamp(1.0f - lifeT * (s.isEmber ? 0.85f : 0.72f), 0.0f, 1.0f);
                const float radUV = std::clamp(s.size * pxScale, 0.0008f, 0.0045f);

                const int idx = sparkCount * 4;
                sparkSeg[idx + 0]  = tailU;
                sparkSeg[idx + 1]  = tailV;
                sparkSeg[idx + 2]  = headU;
                sparkSeg[idx + 3]  = headV;

                sparkMeta[idx + 0] = radUV;
                sparkMeta[idx + 1] = fade * (s.isEmber ? 0.85f : 1.15f);
                sparkMeta[idx + 2] = temp;
                sparkMeta[idx + 3] = s.isEmber ? 1.0f : 0.0f;
                ++sparkCount;
            }
        }

        // Advance lingering wind-driven post-explosion dust clouds
        for (int i = 0; i < kMaxDust; ++i) {
            ActiveDust& d = g_dust[i];
            if (!d.active) continue;

            d.age += dt;
            if (d.age >= d.maxAge) {
                d.active = false;
                continue;
            }

            const float damp = std::exp(-2.6f * dt);
            const float targetWindVx = windSpeed * 48.0f;
            d.velX = d.velX * damp + targetWindVx * (1.0f - damp);
            d.velY = d.velY * damp + 18.0f * (1.0f - damp);

            d.worldX += d.velX * dt;
            d.worldY += d.velY * dt;

            if (cfg.sparksMult > 0.001f && camBasis.valid && dustCount < kMaxDust) {
                float u = 0.0f, v = 0.0f;
                camBasis.Project(d.worldX, d.worldY, u, v);
                if (u < -0.25f || u > 1.25f || v < -0.25f || v > 1.25f) {
                    continue;
                }

                const float lifeT   = d.age / d.maxAge;
                const float grow    = 0.78f + 0.95f * std::sqrt(lifeT);
                const float radUV   = std::clamp(d.radius * grow * pxScale, 0.012f, 0.22f);
                const float fadeIn  = std::clamp((d.age - 0.45f) / 0.65f, 0.0f, 1.0f);
                const float fadeOut = (1.0f - lifeT) * (1.0f - lifeT);
                const float alpha   = fadeIn * fadeOut * 0.24f;
                const float warmth  = 0.0f;

                const int idx = dustCount * 4;
                dustPosRad[idx + 0] = u;
                dustPosRad[idx + 1] = v;
                dustPosRad[idx + 2] = radUV;
                dustPosRad[idx + 3] = alpha;

                dustMeta[idx + 0]   = warmth;
                dustMeta[idx + 1]   = d.seed;
                dustMeta[idx + 2]   = d.age;
                dustMeta[idx + 3]   = 0.0f;
                ++dustCount;
            }
        }
    }

    // Prepare clean fullscreen pass state
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_BLEND);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_FRAMEBUFFER_SRGB);

    // Step 1: Blit default backbuffer (FBO 0) -> g_res.sceneFbo (GPU-to-GPU fast copy)
    g_gl.BindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    g_gl.BindFramebuffer(GL_DRAW_FRAMEBUFFER, g_res.sceneFbo);
    g_gl.BlitFramebuffer(0, 0, vpW, vpH, 0, 0, vpW, vpH, GL_COLOR_BUFFER_BIT, GL_NEAREST);

    g_gl.BindVertexArray(g_res.vao);

    // Step 1a: Lingering wind-driven dust/smoke clouds (normal alpha blend into sceneFbo)
    if (cfg.sparksMult > 0.001f && dustCount > 0) {
        g_gl.BindFramebuffer(GL_FRAMEBUFFER, g_res.sceneFbo);
        glViewport(0, 0, vpW, vpH);
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        g_gl.UseProgram(g_res.progDust);
        g_gl.Uniform1f(g_res.uDst_Aspect, static_cast<float>(vpW) / static_cast<float>(vpH));
        g_gl.Uniform1f(g_res.uDst_Time, g_elapsedTime);
        g_gl.Uniform1f(g_res.uDst_Mult, cfg.sparksMult);
        g_gl.Uniform1i(g_res.uDst_Count, dustCount);
        g_gl.Uniform4fv(g_res.uDst_PosRad, dustCount, dustPosRad);
        g_gl.Uniform4fv(g_res.uDst_Meta,   dustCount, dustMeta);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        glDisable(GL_BLEND);
    }

    // Step 1b: Additive world-space sparks & embers into sceneFbo (picked up by Dual-Kawase Bloom!)
    if (cfg.sparksMult > 0.001f && sparkCount > 0) {
        g_gl.BindFramebuffer(GL_FRAMEBUFFER, g_res.sceneFbo);
        glViewport(0, 0, vpW, vpH);
        glEnable(GL_BLEND);
        glBlendFunc(GL_ONE, GL_ONE);
        g_gl.UseProgram(g_res.progSparks);
        g_gl.Uniform1f(g_res.uSpk_Aspect, static_cast<float>(vpW) / static_cast<float>(vpH));
        g_gl.Uniform1f(g_res.uSpk_Mult, cfg.sparksMult);
        g_gl.Uniform1i(g_res.uSpk_Count, sparkCount);
        g_gl.Uniform4fv(g_res.uSpk_Seg,  sparkCount, sparkSeg);
        g_gl.Uniform4fv(g_res.uSpk_Meta, sparkCount, sparkMeta);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        glDisable(GL_BLEND);
    }

    // Step 2: Dual-Kawase Modern HDR Bloom (half-res -> quarter-res -> half-res)
    if (cfg.bloomStrength > 0.001f) {
        const int w2 = std::max(1, vpW / 2);
        const int h2 = std::max(1, vpH / 2);
        const int w4 = std::max(1, vpW / 4);
        const int h4 = std::max(1, vpH / 4);

        // Pass 2a: Prefilter + Downsample to w/2 x h/2
        g_gl.BindFramebuffer(GL_FRAMEBUFFER, g_res.bloomDown0Fbo);
        glViewport(0, 0, w2, h2);
        g_gl.UseProgram(g_res.progPrefilt);
        g_gl.ActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, g_res.sceneTex);
        g_gl.Uniform1i(g_res.uPre_Src, 0);
        g_gl.Uniform2f(g_res.uPre_Texel, 1.0f / static_cast<float>(vpW), 1.0f / static_cast<float>(vpH));
        glDrawArrays(GL_TRIANGLES, 0, 3);

        // Pass 2b: Kawase Downsample to w/4 x h/4
        g_gl.BindFramebuffer(GL_FRAMEBUFFER, g_res.bloomDown1Fbo);
        glViewport(0, 0, w4, h4);
        g_gl.UseProgram(g_res.progDown);
        glBindTexture(GL_TEXTURE_2D, g_res.bloomDown0Tex);
        g_gl.Uniform1i(g_res.uDown_Src, 0);
        g_gl.Uniform2f(g_res.uDown_Texel, 1.0f / static_cast<float>(w2), 1.0f / static_cast<float>(h2));
        g_gl.Uniform1f(g_res.uDown_Off, 1.5f);
        glDrawArrays(GL_TRIANGLES, 0, 3);

        // Pass 2c: Kawase Upsample back to w/2 x h/2
        g_gl.BindFramebuffer(GL_FRAMEBUFFER, g_res.bloomUp0Fbo);
        glViewport(0, 0, w2, h2);
        g_gl.UseProgram(g_res.progUp);
        glBindTexture(GL_TEXTURE_2D, g_res.bloomDown1Tex);
        g_gl.Uniform1i(g_res.uUp_Src, 0);
        g_gl.Uniform2f(g_res.uUp_Texel, 1.0f / static_cast<float>(w4), 1.0f / static_cast<float>(h4));
        g_gl.Uniform1f(g_res.uUp_Off, 1.5f);
        glDrawArrays(GL_TRIANGLES, 0, 3);
    }

    // Step 3: Final Modern Composite directly to default backbuffer (FBO 0)
    const float liveTrauma = std::clamp(
        projectwmd::camera_shake::GetCurrentTrauma() + projectwmd::hitstop::GetCurrentIntensity() * 0.65f,
        0.0f, 1.25f);

    g_gl.BindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, vpW, vpH);
    g_gl.UseProgram(g_res.progComp);

    g_gl.ActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, g_res.sceneTex);
    g_gl.Uniform1i(g_res.uComp_Scene, 0);

    g_gl.ActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, g_res.bloomUp0Tex);
    g_gl.Uniform1i(g_res.uComp_Bloom, 1);

    g_gl.Uniform2f(g_res.uComp_Texel, 1.0f / static_cast<float>(vpW), 1.0f / static_cast<float>(vpH));
    g_gl.Uniform1f(g_res.uComp_Aspect, static_cast<float>(vpW) / static_cast<float>(vpH));
    g_gl.Uniform1f(g_res.uComp_Time, g_elapsedTime);

    g_gl.Uniform1i(g_res.uComp_Color, cfg.colorMode);
    g_gl.Uniform1f(g_res.uComp_Cas, cfg.casStrength);
    g_gl.Uniform1f(g_res.uComp_BloomStr, cfg.bloomStrength);
    g_gl.Uniform1f(g_res.uComp_Vig, cfg.vignette);
    g_gl.Uniform1f(g_res.uComp_Trauma, liveTrauma);
    g_gl.Uniform1f(g_res.uComp_CaEn, cfg.impactCaEnable ? 1.0f : 0.0f);
    g_gl.Uniform1f(g_res.uComp_Sparks, cfg.sparksMult);

    g_gl.Uniform1i(g_res.uComp_ShkCnt, shockCount);
    if (shockCount > 0) {
        g_gl.Uniform4fv(g_res.uComp_ShkPos,  shockCount, shockPosRad);
        g_gl.Uniform4fv(g_res.uComp_ShkMeta, shockCount, shockMeta);
    }

    g_gl.Uniform1i(g_res.uComp_LgtCnt, lightCount);
    if (lightCount > 0) {
        g_gl.Uniform4fv(g_res.uComp_LgtPos, lightCount, lightPosRad);
        g_gl.Uniform4fv(g_res.uComp_LgtCol, lightCount, lightColor);
    }

    glDrawArrays(GL_TRIANGLES, 0, 3);

    // Restore OpenGL state identically for Qt5 / XOM
    g_gl.ActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(prevTex1));
    g_gl.ActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(prevTex0));
    g_gl.ActiveTexture(static_cast<GLenum>(prevActiveTex));

    g_gl.BindVertexArray(static_cast<GLuint>(prevVao));
    g_gl.UseProgram(static_cast<GLuint>(prevProgram));
    g_gl.BindFramebuffer(GL_DRAW_FRAMEBUFFER, static_cast<GLuint>(prevDrawFbo));
    g_gl.BindFramebuffer(GL_READ_FRAMEBUFFER, static_cast<GLuint>(prevReadFbo));
    glViewport(prevViewport[0], prevViewport[1], prevViewport[2], prevViewport[3]);

    if (prevScissor) glEnable(GL_SCISSOR_TEST);
    if (prevBlend)   glEnable(GL_BLEND);
    if (prevDepth)   glEnable(GL_DEPTH_TEST);
    if (prevCull)    glEnable(GL_CULL_FACE);
    if (prevSrgb)    glEnable(GL_FRAMEBUFFER_SRGB);

    if (!g_loggedFirstFrame) {
        g_loggedFirstFrame = true;
        if (g_log) {
            g_log("[VisualRemaster] First post-processed frame presented (%dx%d, preset=%d, CAS=%.2f, bloom=%.2f)",
                  vpW, vpH, cfg.colorMode, cfg.casStrength, cfg.bloomStrength);
        }
    }
}

// ============================================================================
// SwapBuffers IAT Hook (Qt5 qwindows.dll + Worms W.M.D.exe + glut32.dll)
// ============================================================================

thread_local bool t_inSwap = false;

BOOL WINAPI Hook_SwapBuffers(HDC hdc) {
    if (!t_inSwap) {
        t_inSwap = true;
        RenderPostProcess(hdc);
        t_inSwap = false;
    }
    return g_origSwapBuffers ? g_origSwapBuffers(hdc) : SwapBuffers(hdc);
}

BOOL WINAPI Hook_WglSwapBuffers(HDC hdc) {
    if (!t_inSwap) {
        t_inSwap = true;
        RenderPostProcess(hdc);
        t_inSwap = false;
    }
    return g_origWglSwapBuffers ? g_origWglSwapBuffers(hdc) : SwapBuffers(hdc);
}

bool PatchModuleIatFunc(HMODULE mod, const char* dllName, const char* funcName,
                        void* hookFn, void** outOrigFn) {
    if (!mod) return false;
    auto* base = reinterpret_cast<uint8_t*>(mod);
    auto* dos  = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return false;
    auto* nt   = reinterpret_cast<const IMAGE_NT_HEADERS32*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return false;

    const auto& impDir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!impDir.VirtualAddress) return false;

    auto* desc = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(base + impDir.VirtualAddress);
    for (; desc->Name != 0; ++desc) {
        const char* modName = reinterpret_cast<const char*>(base + desc->Name);
        if (!modName || _stricmp(modName, dllName) != 0) continue;

        auto* origThunk = reinterpret_cast<const IMAGE_THUNK_DATA32*>(
            base + (desc->OriginalFirstThunk ? desc->OriginalFirstThunk : desc->FirstThunk));
        auto* iatThunk  = reinterpret_cast<IMAGE_THUNK_DATA32*>(base + desc->FirstThunk);

        for (; origThunk->u1.AddressOfData != 0; ++origThunk, ++iatThunk) {
            if (IMAGE_SNAP_BY_ORDINAL32(origThunk->u1.Ordinal)) continue;
            auto* impByName = reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(base + origThunk->u1.AddressOfData);
            if (!impByName || std::strcmp(reinterpret_cast<const char*>(impByName->Name), funcName) != 0) continue;

            void* current = reinterpret_cast<void*>(iatThunk->u1.Function);
            if (current == hookFn) return true;

            DWORD oldProt = 0;
            if (!VirtualProtect(&iatThunk->u1.Function, sizeof(DWORD), PAGE_READWRITE, &oldProt)) {
                return false;
            }
            if (outOrigFn && !*outOrigFn) {
                *outOrigFn = current;
            }
            iatThunk->u1.Function = reinterpret_cast<DWORD>(hookFn);
            VirtualProtect(&iatThunk->u1.Function, sizeof(DWORD), oldProt, &oldProt);
            return true;
        }
    }
    return false;
}

bool TryPatchKnownSwapTargets() {
    bool any = false;

    if (!g_hookedQwindows) {
        HMODULE hQwin = GetModuleHandleA("qwindows.dll");
        if (hQwin && PatchModuleIatFunc(hQwin, "GDI32.dll", "SwapBuffers",
                                        reinterpret_cast<void*>(&Hook_SwapBuffers),
                                        reinterpret_cast<void**>(&g_origSwapBuffers))) {
            g_hookedQwindows = true;
            any = true;
            if (g_log) g_log("[VisualRemaster] Hooked GDI32!SwapBuffers in qwindows.dll");
        }
    }

    if (!g_hookedExe) {
        HMODULE hExe = GetModuleHandleA(nullptr);
        bool p1 = PatchModuleIatFunc(hExe, "GDI32.dll", "SwapBuffers",
                                     reinterpret_cast<void*>(&Hook_SwapBuffers),
                                     reinterpret_cast<void**>(&g_origSwapBuffers));
        bool p2 = PatchModuleIatFunc(hExe, "OPENGL32.dll", "wglSwapBuffers",
                                     reinterpret_cast<void*>(&Hook_WglSwapBuffers),
                                     reinterpret_cast<void**>(&g_origWglSwapBuffers));
        if (p1 || p2) {
            g_hookedExe = true;
            any = true;
            if (g_log) g_log("[VisualRemaster] Hooked SwapBuffers in main exe (gdi=%d wgl=%d)", p1 ? 1 : 0, p2 ? 1 : 0);
        }
    }

    if (!g_hookedGlut) {
        HMODULE hGlut = GetModuleHandleA("glut32.dll");
        if (hGlut && PatchModuleIatFunc(hGlut, "GDI32.dll", "SwapBuffers",
                                        reinterpret_cast<void*>(&Hook_SwapBuffers),
                                        reinterpret_cast<void**>(&g_origSwapBuffers))) {
            g_hookedGlut = true;
            any = true;
            if (g_log) g_log("[VisualRemaster] Hooked GDI32!SwapBuffers in glut32.dll");
        }
    }

    return any || g_hookedQwindows || g_hookedExe || g_hookedGlut;
}

DWORD WINAPI DeferredQwindowsHookThread(LPVOID) {
    // Qt5 loads platforms/qwindows.dll during QApplication init (shortly after SteamStub unpacks .text)
    for (int i = 0; i < 300; ++i) {
        TryPatchKnownSwapTargets();
        if (g_hookedQwindows) return 0;
        Sleep(50);
    }
    if (g_log && !g_hookedQwindows) {
        g_log("[VisualRemaster] Note: qwindows.dll SwapBuffers IAT not found within 15s (exe=%d glut=%d)",
              g_hookedExe ? 1 : 0, g_hookedGlut ? 1 : 0);
    }
    return 0;
}

// ============================================================================
// Native Explosion Particle Hooks (Extra Smoke Copies + Wind-Driven Emitters)
// ============================================================================

using OrigExplosionFxFn  = uint32_t (__fastcall*)(void* effectsMan, void* edx, uint32_t effectKey, int layer, const float* worldPos2D, const float* color4f);
using OrigParticleInitFn = void (__fastcall*)(void* particleEffect, void* edx);

DWORD g_lastExplFxTick = 0;
uint32_t g_partInitLogCount = 0;

bool PatchRel32Call(uintptr_t callsite, void* hookFn) {
    if (!callsite || !hookFn) return false;
    auto* site = reinterpret_cast<uint8_t*>(callsite);
    if (site[0] != 0xE8) return false;
    DWORD oldProt = 0;
    if (!VirtualProtect(site, 5, PAGE_EXECUTE_READWRITE, &oldProt)) return false;
    const int32_t rel = static_cast<int32_t>(reinterpret_cast<uintptr_t>(hookFn) - (callsite + 5));
    std::memcpy(site + 1, &rel, sizeof(rel));
    VirtualProtect(site, 5, oldProt, &oldProt);
    FlushInstructionCache(GetCurrentProcess(), site, 5);
    return true;
}

uint32_t __fastcall Hook_ExplosionFx(void* effectsMan, void* edx, uint32_t effectKey, int layer,
                                     const float* worldPos2D, const float* color4f) {
    const auto& a = projectwmd::addr::Get();
    auto orig = reinterpret_cast<OrigExplosionFxFn>(a.fn_explosion_fx_orig);
    if (!orig) return 0x80004005u;

    const uint32_t res = orig(effectsMan, edx, effectKey, layer, worldPos2D, color4f);

    const RemasterSettings cfg = ReadSettings();
    if (!cfg.enabled || cfg.sparksMult <= 0.001f || !worldPos2D) return res;

    g_lastExplFxTick = GetTickCount();

    // Spawn 1 extra copy of the native explosion particle effect for denser smoke
    const float tint[4] = { 0.88f, 0.85f, 0.82f, 0.80f };
    const float offX = (FastSparkRand01() - 0.5f) * 22.0f;
    const float offY = (FastSparkRand01() - 0.25f) * 14.0f;
    const float pos[2] = { worldPos2D[0] + offX, worldPos2D[1] + offY };
    orig(effectsMan, edx, effectKey, layer, pos, tint);
    return res;
}

void __fastcall Hook_ParticleEffectInit(void* particleEffect, void* edx) {
    const auto& a = projectwmd::addr::Get();
    auto orig = reinterpret_cast<OrigParticleInitFn>(a.fn_particle_init_orig);
    if (orig) orig(particleEffect, edx);

    if (!particleEffect) return;
    const RemasterSettings cfg = ReadSettings();
    if (!cfg.enabled || cfg.sparksMult <= 0.001f) return;

    // Apply turn wind to newly spawned explosion particle emitters
    if (GetTickCount() - g_lastExplFxTick > 600u) return;

    const float windSpeed = GetCurrentWindSpeed();
    if (std::fabs(windSpeed) <= 0.01f) return;

    const auto* fxBytes = static_cast<const uint8_t*>(particleEffect);
    const void* fxData  = *reinterpret_cast<void* const*>(fxBytes + 0x30);
    if (!fxData) return;

    uint32_t emitterCount = 0;
    std::memcpy(&emitterCount, static_cast<const uint8_t*>(fxData) + 0x108, sizeof(uint32_t));
    if (emitterCount > 24u) emitterCount = 24u;

    const float windX = windSpeed * 220.0f;
    const bool isExtraCopy = (g_partInitLogCount % 2u == 1u);
    const float copyWindX  = isExtraCopy ? (windX * 1.25f) : windX;
    for (uint32_t i = 0; i < emitterCount; ++i) {
        void* emitterEntity = *reinterpret_cast<void* const*>(fxBytes + 0x34 + i * 4);
        if (!emitterEntity) continue;
        const auto* eeBytes = static_cast<const uint8_t*>(emitterEntity);
        if (eeBytes[0x0D] != 0) continue; // disabled/invalid

        void* particleEmitter = *reinterpret_cast<void* const*>(eeBytes + 0x14);
        if (!particleEmitter) continue;

        auto* peBytes = static_cast<uint8_t*>(particleEmitter);
        std::memcpy(peBytes + 0x17C, &copyWindX, sizeof(float));

        // Disable MaxWindSpeed cap on XParticleSet (+0x24C) so wind smoothly bends smoke
        void* particleSet = *reinterpret_cast<void* const*>(peBytes + 0x24C);
        if (particleSet) {
            auto* psBytes = static_cast<uint8_t*>(particleSet);
            psBytes[0x90] = 0;
        }
    }

    ++g_partInitLogCount;
    if (g_log && g_partInitLogCount <= 8) {
        g_log("[VisualRemaster] PartInit #%u emitters=%u windSpeed=%.3f -> windX=%.3f",
              g_partInitLogCount, emitterCount, windSpeed, copyWindX);
    }
}

} // namespace

void Init(const ModRegistry* registry, LogFn logFn) {
    g_registry = registry;
    g_log      = logFn;
}

bool InstallHooks() {
    const auto& a = projectwmd::addr::Get();
    const bool okExplFx   = PatchRel32Call(a.cs_explosion_fx,  reinterpret_cast<void*>(&Hook_ExplosionFx));
    const bool okPartInit = PatchRel32Call(a.cs_particle_init, reinterpret_cast<void*>(&Hook_ParticleEffectInit));

    TryPatchKnownSwapTargets();
    if (!g_hookedQwindows) {
        HANDLE h = CreateThread(nullptr, 0, &DeferredQwindowsHookThread, nullptr, 0, nullptr);
        if (h) CloseHandle(h);
    }
    if (g_log) {
        g_log("[VisualRemaster] Hooks initialized (qwindows=%d exe=%d glut=%d, watcher=%d, ExplFx=%d PartInit=%d)",
              g_hookedQwindows ? 1 : 0, g_hookedExe ? 1 : 0, g_hookedGlut ? 1 : 0,
              g_hookedQwindows ? 0 : 1, okExplFx ? 1 : 0, okPartInit ? 1 : 0);
    }
    return true;
}

void NotifyExplosion(float worldX, float worldY, float radius, float damage, float pushForce) {
    if (radius <= 1.0f && damage <= 0.5f && pushForce <= 0.5f) return;

    const float radTerm = std::clamp(radius / 180.0f, 0.25f, 1.65f);
    const float dmgTerm = std::clamp(damage / 55.0f,  0.20f, 1.55f);
    const float power   = std::clamp(0.60f * radTerm + 0.40f * dmgTerm, 0.35f, 1.60f);

    std::lock_guard<std::mutex> lock(g_blastMtx);

    // Pick free slot or overwrite oldest blast
    int slot = 0;
    float maxAge = -1.0f;
    for (int i = 0; i < kMaxActiveBlasts; ++i) {
        if (!g_blasts[i].active) {
            slot = i;
            break;
        }
        if (g_blasts[i].age > maxAge) {
            maxAge = g_blasts[i].age;
            slot = i;
        }
    }

    ActiveBlast& b = g_blasts[slot];
    b.active = true;
    b.worldX = worldX;
    b.worldY = worldY;
    b.radius = std::max(radius, 35.0f);
    b.power  = power;
    b.age    = 0.0f;
    b.maxAge = 1.65f + 0.55f * std::min(power, 1.4f);

    // Warm cinematic explosion light color; huge blasts shift slightly hotter/brighter gold
    if (power >= 1.15f) {
        b.colorR = 1.00f;
        b.colorG = 0.76f;
        b.colorB = 0.36f;
    } else {
        b.colorR = 1.00f;
        b.colorG = 0.58f;
        b.colorB = 0.22f;
    }

    ++g_blastLogCount;
    if (g_log && g_blastLogCount <= 6) {
        g_log("[VisualRemaster] Blast #%u world=(%.1f, %.1f) rad=%.1f dmg=%.1f power=%.2f",
              g_blastLogCount, worldX, worldY, radius, damage, power);
    }

    // Spawn physics-driven world-space sparks & floating embers
    const int spawnCount = std::clamp(static_cast<int>(10.0f + power * 14.0f), 10, 28);
    const float speedScale = std::sqrt(std::max(power, 0.35f));
    for (int n = 0; n < spawnCount; ++n) {
        int sSlot = 0;
        float oldestAge = -1.0f;
        for (int i = 0; i < kMaxSparks; ++i) {
            if (!g_sparks[i].active) {
                sSlot = i;
                break;
            }
            if (g_sparks[i].age > oldestAge) {
                oldestAge = g_sparks[i].age;
                sSlot = i;
            }
        }

        const bool isEmber = (n % 4 == 3);
        const float angle  = FastSparkRand01() * 6.2831853f;
        const float spd    = (isEmber ? (90.0f + FastSparkRand01() * 170.0f)
                                      : (210.0f + FastSparkRand01() * 410.0f)) * speedScale;
        const float upKick = (isEmber ? 110.0f : 150.0f) * speedScale;

        ActiveSpark& sp = g_sparks[sSlot];
        sp.active  = true;
        sp.isEmber = isEmber;
        sp.worldX  = worldX + (FastSparkRand01() - 0.5f) * radius * 0.28f;
        sp.worldY  = worldY + (FastSparkRand01() - 0.5f) * radius * 0.28f;
        sp.velX    = std::cos(angle) * spd;
        sp.velY    = std::sin(angle) * spd + upKick;
        sp.age     = 0.0f;
        sp.maxAge  = isEmber ? (1.15f + FastSparkRand01() * 0.75f)
                             : (0.42f + FastSparkRand01() * 0.55f);
        sp.size    = isEmber ? (1.6f + FastSparkRand01() * 1.4f)
                             : (1.0f + FastSparkRand01() * 1.1f);
        sp.phase   = FastSparkRand01() * 6.2831853f;
    }

    // Spawn larger lingering dust/smoke clouds that drift slowly with the wind
    const int dustSpawn = std::clamp(static_cast<int>(5.0f + power * 4.5f), 5, 11);
    for (int n = 0; n < dustSpawn; ++n) {
        int dSlot = 0;
        float oldestAge = -1.0f;
        for (int i = 0; i < kMaxDust; ++i) {
            if (!g_dust[i].active) {
                dSlot = i;
                break;
            }
            if (g_dust[i].age > oldestAge) {
                oldestAge = g_dust[i].age;
                dSlot = i;
            }
        }

        const float angle = FastSparkRand01() * 6.2831853f;
        const float puffSpd = (35.0f + FastSparkRand01() * 75.0f) * speedScale;

        ActiveDust& dp = g_dust[dSlot];
        dp.active = true;
        dp.worldX = worldX + (FastSparkRand01() - 0.5f) * radius * 0.65f;
        dp.worldY = worldY + (FastSparkRand01() - 0.5f) * radius * 0.55f;
        dp.velX   = std::cos(angle) * puffSpd;
        dp.velY   = std::sin(angle) * puffSpd * 0.65f + 28.0f * speedScale;
        dp.age    = 0.0f;
        dp.maxAge = 3.2f + FastSparkRand01() * 2.0f;
        dp.radius = std::clamp(radius * (0.28f + FastSparkRand01() * 0.22f), 18.0f, 56.0f);
        dp.seed   = FastSparkRand01() * 6.2831853f;
    }
}

void SpawnFuseSparks(float worldX, float worldY) {
    std::lock_guard<std::mutex> lock(g_blastMtx);

    // 5 bright sizzling fuse sparks shooting upward
    for (int n = 0; n < 5; ++n) {
        int sSlot = 0;
        float oldestAge = -1.0f;
        for (int i = 0; i < kMaxSparks; ++i) {
            if (!g_sparks[i].active) {
                sSlot = i;
                break;
            }
            if (g_sparks[i].age > oldestAge) {
                oldestAge = g_sparks[i].age;
                sSlot = i;
            }
        }
        const float angle = (FastSparkRand01() - 0.5f) * 2.2f + 1.5707963f; // upward cone
        const float spd   = 110.0f + FastSparkRand01() * 160.0f;

        ActiveSpark& sp = g_sparks[sSlot];
        sp.active  = true;
        sp.isEmber = (n < 2);
        sp.worldX  = worldX + (FastSparkRand01() - 0.5f) * 10.0f;
        sp.worldY  = worldY + (FastSparkRand01() - 0.5f) * 10.0f;
        sp.velX    = std::cos(angle) * spd;
        sp.velY    = std::sin(angle) * spd;
        sp.age     = 0.0f;
        sp.maxAge  = 0.35f + FastSparkRand01() * 0.30f;
        sp.size    = 2.0f + FastSparkRand01() * 1.4f;
        sp.phase   = FastSparkRand01() * 6.2831853f;
    }

    // 1 rising smoke wisp
    int dSlot = 0;
    float oldestAge = -1.0f;
    for (int i = 0; i < kMaxDust; ++i) {
        if (!g_dust[i].active) {
            dSlot = i;
            break;
        }
        if (g_dust[i].age > oldestAge) {
            oldestAge = g_dust[i].age;
            dSlot = i;
        }
    }
    ActiveDust& dp = g_dust[dSlot];
    dp.active = true;
    dp.worldX = worldX + (FastSparkRand01() - 0.5f) * 10.0f;
    dp.worldY = worldY + 6.0f;
    dp.velX   = (FastSparkRand01() - 0.5f) * 24.0f;
    dp.velY   = 40.0f + FastSparkRand01() * 30.0f;
    dp.age    = 0.0f;
    dp.maxAge = 1.2f + FastSparkRand01() * 0.7f;
    dp.radius = 20.0f + FastSparkRand01() * 10.0f;
    dp.seed   = FastSparkRand01() * 6.2831853f;
}

void Reset() {
    {
        std::lock_guard<std::mutex> lock(g_blastMtx);
        for (int i = 0; i < kMaxActiveBlasts; ++i) {
            g_blasts[i].active = false;
        }
        for (int i = 0; i < kMaxSparks; ++i) {
            g_sparks[i].active = false;
        }
        for (int i = 0; i < kMaxDust; ++i) {
            g_dust[i].active = false;
        }
    }
    DestroyAllResources();
}

} // namespace visual_remaster
} // namespace projectwmd
