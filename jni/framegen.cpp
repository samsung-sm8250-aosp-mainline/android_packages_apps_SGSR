//
// SPDX-FileCopyrightText: The LineageOS Project
// SPDX-License-Identifier: Apache-2.0
//

#include "framegen.h"

#include <GLES2/gl2ext.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

#ifdef __ANDROID__
#include <android/log.h>
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, "FrameGen", __VA_ARGS__)
#else
#define LOGE(...) (fprintf(stderr, __VA_ARGS__), fputc('\n', stderr))
#endif

namespace framegen {
namespace {

const char kVertex[] = R"(#version 310 es
out highp vec2 uv;
void main() {
    vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);
    uv = p;
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
)";

// For the output. Turned, when its buffer has the orientation of the panel.
const char kTurnedVertex[] = R"(#version 310 es
uniform int quarters;
out highp vec2 uv;
void main() {
    vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);
    uv = p;
    for (int i = 0; i < quarters; i++) uv = vec2(1.0 - uv.y, uv.x);
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
)";

const char kCopy[] = R"(
uniform SAMPLER image;
uniform mat4 transform;
in vec2 uv;
out vec4 color;
void main() { color = vec4(texture(image, (transform * vec4(uv, 0.0, 1.0)).xy).rgb, 1.0); }
)";

const char kBlit[] = R"(
uniform sampler2D image;
in vec2 uv;
out vec4 color;
void main() { color = vec4(texture(image, uv).rgb, 1.0); }
)";

const char kLuma[] = R"(
uniform sampler2D image;
in vec2 uv;
out vec4 color;
void main() {
    // The second channel tells apart colors that are equally bright.
    vec3 c = texture(image, uv).rgb;
    color = vec4(dot(c, vec3(0.299, 0.587, 0.114)), 0.5 + 0.4 * (c.r - c.b), 0.0, 1.0);
}
)";

// Puts three samples of the luma around a texel, and its color, into one
// texel. One fetch then compares a small patch, at any offset.
const char kPatch[] = R"(
uniform sampler2D image;
uniform float level;
in vec2 uv;
out vec4 color;
void main() {
    vec2 d = 1.0 / vec2(textureSize(image, int(level)));
    color = vec4(textureLod(image, uv + d * vec2(-1.0, -0.75), level).r,
                 textureLod(image, uv + d * vec2(1.0, -0.75), level).r,
                 textureLod(image, uv + d * vec2(0.0, 1.0), level).r,
                 textureLod(image, uv, level).g);
}
)";

// Motions are in pixels of the full picture, from the earlier to the later
// frame. `cost` is the mean difference of the luma around a point of the later
// frame, and the place in the earlier one that it would have come from.
const char kCost[] = R"(
uniform sampler2D before, after;
uniform vec2 size;      // of the full picture
uniform float level;    // mip of the luma
uniform float spread;   // distance of the samples, in full pixels
in vec2 uv;

const vec2 kPoints[5] = vec2[](vec2(0.0), vec2(-1.0, -1.0), vec2(1.0, -1.0), vec2(-1.0, 1.0),
                               vec2(1.0, 1.0));
vec4 patches[5];

void load() {
    for (int i = 0; i < 5; i++) {
        patches[i] = textureLod(after, uv + kPoints[i] * spread / size, level);
    }
}

float cost(vec2 motion) {
    vec2 a = uv - motion / size, d = spread / size;
    vec4 sum = vec4(0.0);
    for (int i = 0; i < 5; i++) {
        sum += abs(textureLod(before, a + kPoints[i] * d, level) - patches[i]);
    }
    // Nothing is known about what is outside of the picture.
    vec2 beyond = max(vec2(0.0), abs(a - 0.5) - 0.5);
    return dot(sum, vec4(1.0, 1.0, 1.0, 2.0) / 15.0) + 4.0 * (beyond.x + beyond.y);
}
)";

const char kCoarse[] = R"(
out vec4 result;
void main() {
    load();
    vec2 best = vec2(0.0);
    float least = cost(best) - 0.004;
    for (int y = -RANGE_Y; y <= RANGE_Y; y++) {
        for (int x = -RANGE_X; x <= RANGE_X; x++) {
            vec2 v = vec2(x, y) * STEP;
            float c = cost(v) + 0.00002 * length(v);
            if (c < least) { least = c; best = v; }
        }
    }
    result = vec4(best, least, 1.0);
}
)";

const char kSearch[] = R"(
uniform sampler2D parent, history;
uniform float stride;     // of the first round of the search, in full pixels
uniform float smoothness;
uniform int rounds;
out vec4 result;

vec2 best, guide;
float least;

void consider(vec2 v) {
    float c = cost(v) + smoothness * length(v - guide);
    if (c < least) { least = c; best = v; }
}

void main() {
    load();
    vec2 texel = 1.0 / vec2(textureSize(parent, 0));
    guide = textureLod(parent, uv, 0.0).xy;
    best = guide;
    least = cost(guide);
    consider(textureLod(parent, uv + texel * vec2(-1.0, -1.0), 0.0).xy);
    consider(textureLod(parent, uv + texel * vec2(1.0, -1.0), 0.0).xy);
    consider(textureLod(parent, uv + texel * vec2(-1.0, 1.0), 0.0).xy);
    consider(textureLod(parent, uv + texel * vec2(1.0, 1.0), 0.0).xy);
    consider(textureLod(history, uv, 0.0).xy);
    consider(vec2(0.0));
    float s = stride;
    // Stop where it cannot get better, as with everything that stands still.
    for (int i = 0; i < rounds && least > 0.002; i++) {
        vec2 center = best;
        consider(center + vec2(-s, 0.0));
        consider(center + vec2(s, 0.0));
        consider(center + vec2(0.0, -s));
        consider(center + vec2(0.0, s));
        if (i > 0) { s *= 0.5; continue; }
        consider(center + vec2(-s, -s));
        consider(center + vec2(s, -s));
        consider(center + vec2(-s, s));
        consider(center + vec2(s, s));
        s *= 0.5;
    }
    result = vec4(best, least, 1.0);
}
)";

// The vector of the neighborhood that is closest to all the others.
const char kMedian[] = R"(
uniform sampler2D image;
out vec4 result;
void main() {
    ivec2 p = ivec2(gl_FragCoord.xy), last = textureSize(image, 0) - 1;
    vec4 v[9];
    for (int i = 0; i < 9; i++) {
        v[i] = texelFetch(image, clamp(p + ivec2(i % 3, i / 3) - 1, ivec2(0), last), 0);
    }
    float least = 1e9;
    for (int i = 0; i < 9; i++) {
        float sum = 0.0;
        for (int j = 0; j < 9; j++) sum += distance(v[i].xy, v[j].xy);
        if (i == 4) sum *= 0.9;
        if (sum < least) { least = sum; result = v[i]; }
    }
}
)";

// Moves the motions to where their blocks are at the time `t`. Where two
// blocks meet, the one that moves unlike its surroundings is in front: a
// character before the scenery, or the controls before both.
const char kSplatVertex[] = R"(#version 310 es
precision highp float;
precision highp int;
precision highp sampler2D;
uniform sampler2D flow;
uniform vec2 size;
uniform float t;
flat out highp vec4 motion;
void main() {
    ivec2 grid = textureSize(flow, 0);
    ivec2 p = ivec2(gl_VertexID % grid.x, gl_VertexID / grid.x);
    vec2 uv = (vec2(p) + 0.5) / vec2(grid);
    vec4 f = texelFetch(flow, p, 0);
    vec2 around = textureLod(flow, uv, LOCAL_MIP).xy;
    float front = f.z < 0.06 ? clamp(distance(f.xy, around) / 300.0, 0.0, 1.0) : 0.0;
    motion = vec4(f.xyz, front);
    gl_Position = vec4((uv - (1.0 - t) * f.xy / size) * 2.0 - 1.0, 0.9 - 1.8 * front, 1.0);
    gl_PointSize = 3.0;
}
)";

const char kSplat[] = R"(
flat in highp vec4 motion;
out vec4 result;
void main() { result = motion; }
)";

// For where no block arrives.
const char kSplatBase[] = R"(
uniform sampler2D flow;
in vec2 uv;
out vec4 result;
void main() { result = vec4(textureLod(flow, uv, 2.0).xy, 1.0, 0.0); }
)";

// Gives every second pixel the motion, out of those around it, that fits it.
// This keeps the edges of moving objects and of the controls of a game. The
// scenery often fits as well when an object passes over it, so the motion that
// is most in front wins among those that fit.
const char kSelect[] = R"(
uniform sampler2D before, after, flow, history;
uniform vec2 size;
uniform float t;
in vec2 uv;
out vec4 result;

float difference(vec2 motion) {
    vec2 a = uv - t * motion / size, b = uv + (1.0 - t) * motion / size;
    float d = dot(abs(textureLod(before, a, 0.0) - textureLod(after, b, 0.0)),
                  vec4(1.0, 1.0, 1.0, 2.0) / 3.0);
    // What one of the frames does not show cannot be compared.
    bool unknown = any(greaterThan(abs(a - 0.5), vec2(0.5))) ||
                   any(greaterThan(abs(b - 0.5), vec2(0.5)));
    return unknown ? 0.03 : d;
}

void main() {
    ivec2 grid = textureSize(flow, 0), last = grid - 1;
    vec2 p = uv * vec2(grid);
    vec3 c[NUMBER];
    float d[NUMBER];
    float least = 1e9;

    // Inside of an object, which is nearly everywhere, there is no choice.
    ivec2 at = ivec2(p);
    vec4 middle = texelFetch(flow, clamp(at, ivec2(0), last), 0);
    vec4 low = middle, high = middle;
    for (int i = 0; i < 4; i++) {
        vec2 o = vec2(i % 2, i / 2) * 2.0 - 1.0;
        vec4 f = texelFetch(flow, clamp(ivec2(p + o * REACH), ivec2(0), last), 0);
        low = min(low, f);
        high = max(high, f);
    }
    if (all(lessThan(high.xy - low.xy, vec2(1.5)))) {
        float fit = difference(middle.xy);
        if (fit < 0.02) { result = vec4(middle.xy, fit, 1.0); return; }
    }
    for (int i = 0; i < NUMBER; i++) {
        c[i] = vec3(0.0);
        if (i < 9) {
            vec2 o = vec2(i % 3, i / 3) - 1.0;
            c[i] = texelFetch(flow, clamp(ivec2(p + o * REACH), ivec2(0), last), 0).xyw;
        }
        if (i == 9) c[i] = vec3(textureLod(history, uv, 4.0).xy, 0.0);
        d[i] = difference(c[i].xy);
        least = min(least, d[i]);
    }
    float limit = least * 1.3 + 0.012;
    float best = -1.0;
    for (int i = 0; i < NUMBER; i++) {
        float value = c[i].z - 2.0 * d[i];
        if (d[i] <= limit && value > best) { best = value; result = vec4(c[i].xy, d[i], 1.0); }
    }
}
)";

const char kDraw[] = R"(
uniform sampler2D before, after, motion, history, summary;
uniform vec2 size;
uniform float t;
in vec2 uv;
out vec4 color;
void main() {
    // After a cut nothing fits, a mix of the two scenes would be seen.
    if (textureLod(summary, vec2(0.5), 5.0).r > 0.5) {
        color = vec4(textureLod(after, uv, 0.0).rgb, 1.0);
        return;
    }
    vec3 m = textureLod(motion, uv, 0.0).xyz;
    vec2 a = uv - t * m.xy / size, b = uv + (1.0 - t) * m.xy / size;
    vec3 ca = textureLod(before, a, 0.0).rgb, cb = textureLod(after, b, 0.0).rgb;
    bool out_a = any(notEqual(a, clamp(a, 0.0, 1.0))), out_b = any(notEqual(b, clamp(b, 0.0, 1.0)));

    // Where the frames disagree, something covers this place in one of them.
    // If the later frame has a known motion there that is another one, it is
    // covered in that frame.
    vec3 f = textureLod(history, b, 0.0).xyz;
    float covered = f.z < 0.05 && distance(f.xy, m.xy) > 4.0 ? 0.0 : 1.0;
    float w = mix(t, covered, smoothstep(0.04, 0.1, m.z));
    if (out_a && !out_b) w = 1.0;
    if (out_b && !out_a) w = 0.0;
    color = vec4(mix(ca, cb, w), 1.0);
}
)";

// Read back by the CPU, so make it small.
const char kStats[] = R"(
uniform sampler2D before, after, motion;
in vec2 uv;
out vec4 result;
void main() {
    vec2 texel = 1.0 / vec2(textureSize(motion, 0));
    float bad = 0.0, change = 0.0;
    for (int y = 0; y < 4; y++) {
        for (int x = 0; x < 4; x++) {
            vec2 p = uv + (vec2(x, y) - 1.5) * 0.25 / vec2(32.0, 16.0);
            bad += step(0.08, textureLod(motion, p, 0.0).z);
            change += abs(textureLod(before, p, 1.0).r - textureLod(after, p, 1.0).r);
        }
    }
    result = vec4(bad / 16.0, min(1.0, change / 16.0 * 8.0), 0.0, 1.0);
}
)";

void uniform(GLuint program, const char* name, float value) {
    glProgramUniform1f(program, glGetUniformLocation(program, name), value);
}
void uniform(GLuint program, const char* name, float x, float y) {
    glProgramUniform2f(program, glGetUniformLocation(program, name), x, y);
}
void uniform(GLuint program, const char* name, int value) {
    glProgramUniform1i(program, glGetUniformLocation(program, name), value);
}

}  // namespace

GLuint Interpolator::program(const char* fragment, const char* defines, const char* vertex) {
    std::string head = "#version 310 es\n";
    if (external_ && fragment == kCopy) {
        head += "#extension GL_OES_EGL_image_external_essl3 : require\n"
                "#define SAMPLER samplerExternalOES\n";
    } else {
        head += "#define SAMPLER sampler2D\n";
    }
    head += "precision highp float;\nprecision highp int;\nprecision highp sampler2D;\n";
    head += defines;
    if (fragment == kCoarse || fragment == kSearch) head += kCost;
    const char* sources[2][2] = {{vertex ? vertex : kVertex, ""}, {head.c_str(), fragment}};
    GLuint result = glCreateProgram();
    for (int i = 0; i < 2; i++) {
        GLuint shader = glCreateShader(i == 0 ? GL_VERTEX_SHADER : GL_FRAGMENT_SHADER);
        glShaderSource(shader, 2, sources[i], nullptr);
        glCompileShader(shader);
        glAttachShader(result, shader);
        glDeleteShader(shader);
    }
    glLinkProgram(result);
    GLint ok = 0;
    glGetProgramiv(result, GL_LINK_STATUS, &ok);
    if (!ok) {
        char text[1024] = "";
        GLuint shaders[2];
        glGetAttachedShaders(result, 2, nullptr, shaders);
        glGetShaderInfoLog(shaders[1], sizeof(text), nullptr, text);
        LOGE("shader: %s", text);
        glDeleteProgram(result);
        return 0;
    }
    const char* units[] = {"before", "after", "image", "parent", "flow", "motion",
                           "history", "summary"};
    const int numbers[] = {0, 1, 2, 2, 2, 2, 3, 4};
    for (int i = 0; i < 8; i++) uniform(result, units[i], numbers[i]);
    uniform(result, "size", float(width_), float(height_));
    return result;
}

Interpolator::Target Interpolator::target(int width, int height, GLenum format, int levels) {
    Target t;
    t.width = std::max(width, 1);
    t.height = std::max(height, 1);
    glGenTextures(1, &t.texture);
    glBindTexture(GL_TEXTURE_2D, t.texture);
    glTexStorage2D(GL_TEXTURE_2D, levels, format, t.width, t.height);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER,
                    levels > 1 ? GL_LINEAR_MIPMAP_NEAREST : GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glGenFramebuffers(1, &t.fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, t.fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t.texture, 0);
    return t;
}

bool Interpolator::init(int width, int height, bool external_input) {
    width_ = width;
    height_ = height;
    external_ = external_input;

    char range[128];
    // The mip with the coarsest luma has texels of 64 pixels.
    snprintf(range, sizeof(range), "#define RANGE_X 9\n#define RANGE_Y 5\n#define STEP 32.0\n");
    copy_ = program(kCopy);
    blit_ = program(kBlit, "", kTurnedVertex);
    luma_ = program(kLuma);
    patch_ = program(kPatch);
    coarse_ = program(kCoarse, range);
    search_ = program(kSearch);
    median_ = program(kMedian);
    std::string splat = kSplatVertex;
    splat.replace(splat.find("LOCAL_MIP"), 9, "5.0");
    splat_ = program(kSplat, "", splat.c_str());
    base_ = program(kSplatBase);
    select_ = program(kSelect, "#define NUMBER 11\n#define REACH 1.25\n");
    draw_ = program(kDraw, "", kTurnedVertex);
    stats_ = program(kStats);
    if (!copy_ || !blit_ || !luma_ || !patch_ || !coarse_ || !search_ || !median_ || !select_ ||
        !splat_ || !base_ || !draw_ || !stats_) {
        return false;
    }

    for (int i = 0; i < 2; i++) {
        color_[i] = target(width, height, GL_RGBA8);
        lumas_[i] = target(width / 2, height / 2, GL_RGBA8, kMips);
        for (int j = 0; j < kMips; j++) {
            Target& t = patches_[i][j];
            t.texture = lumas_[i].texture;
            t.width = std::max(lumas_[i].width >> j, 1);
            t.height = std::max(lumas_[i].height >> j, 1);
            glGenFramebuffers(1, &t.fbo);
            glBindFramebuffer(GL_FRAMEBUFFER, t.fbo);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t.texture,
                                   j);
        }
    }
    luminance_ = target(width / 2, height / 2, GL_RG8, kMips);
    for (int i = 1; i < kMips; i++) {
        const int shift = std::min(i + kGridShift, kMips);
        flow_[i] = target(width >> shift, height >> shift, GL_RGBA16F);
    }
    const int w = flow_[1].width, h = flow_[1].height;
    smooth_ = target(w, h, GL_RGBA16F, 6);
    history_ = target(w, h, GL_RGBA16F, 6);
    moved_ = target(w, h, GL_RGBA16F);
    glGenRenderbuffers(1, &depth_);
    glBindRenderbuffer(GL_RENDERBUFFER, depth_);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, w, h);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depth_);
    selected_ = target(width / 2, height / 2, GL_RGBA16F);
    small_ = target(32, 16, GL_RGBA8, 6);
    const bool ok = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    glGenVertexArrays(1, &vao_);
    glGenBuffers(1, &pbo_);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, pbo_);
    glBufferData(GL_PIXEL_PACK_BUFFER, 32 * 16 * 4, nullptr, GL_STREAM_READ);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    return ok && glGetError() == GL_NO_ERROR;
}

Interpolator::~Interpolator() {
    for (GLuint p : {copy_, luma_, patch_, coarse_, search_, median_, select_, splat_, base_, draw_,
                     stats_, blit_}) {
        glDeleteProgram(p);
    }
    auto release = [](Target& t) {
        glDeleteFramebuffers(1, &t.fbo);
        glDeleteTextures(1, &t.texture);
    };
    for (Target& t : color_) release(t);
    for (Target& t : lumas_) release(t);
    for (Target& t : flow_) release(t);
    for (auto& frame : patches_) {
        for (Target& t : frame) glDeleteFramebuffers(1, &t.fbo);
    }
    for (Target* t : {&luminance_, &smooth_, &selected_, &history_, &moved_, &small_}) release(*t);
    glDeleteRenderbuffers(1, &depth_);
    glDeleteVertexArrays(1, &vao_);
    glDeleteBuffers(1, &pbo_);
}

void Interpolator::bind(int unit, GLuint texture, GLenum kind) {
    glActiveTexture(GL_TEXTURE0 + unit);
    glBindTexture(kind, texture);
}

void Interpolator::pass(GLuint program, const Target& target) {
    const GLenum all = GL_COLOR_ATTACHMENT0;
    glBindFramebuffer(GL_FRAMEBUFFER, target.fbo);
    glViewport(0, 0, target.width, target.height);
    // Everything is drawn over, so the GPU need not load the old contents.
    glInvalidateFramebuffer(GL_FRAMEBUFFER, 1, &all);
    glUseProgram(program);
    glDrawArrays(GL_TRIANGLES, 0, 3);
}

void Interpolator::push(GLuint texture, const float transform[16]) {
    glBindVertexArray(vao_);
    glDisable(GL_BLEND);
    last_ ^= 1;
    frames_ = std::min(frames_ + 1, 2);
    glProgramUniformMatrix4fv(copy_, glGetUniformLocation(copy_, "transform"), 1, GL_FALSE,
                              transform);
    bind(2, texture, external_ ? GL_TEXTURE_EXTERNAL_OES : GL_TEXTURE_2D);
    pass(copy_, color_[last_]);
    if (external_) bind(2, 0, GL_TEXTURE_EXTERNAL_OES);
    bind(2, color_[last_].texture);
    pass(luma_, luminance_);
    bind(2, luminance_.texture);
    glGenerateMipmap(GL_TEXTURE_2D);
    for (int i = 0; i < kMips; i++) {
        uniform(patch_, "level", float(i));
        Target& t = patches_[last_][i];
        pass(patch_, t);
    }
    if (frames_ < 2) have_flow_ = false;
}

void Interpolator::estimate() {
    glBindVertexArray(vao_);
    if (!have_flow_) {
        glBindFramebuffer(GL_FRAMEBUFFER, history_.fbo);
        glClearColor(0, 0, 0, 0);
        glClear(GL_COLOR_BUFFER_BIT);
        have_flow_ = true;
    }
    bind(0, lumas_[last_ ^ 1].texture);
    bind(1, lumas_[last_].texture);
    bind(3, history_.texture);

    const int top = kMips - 1;
    uniform(coarse_, "level", float(top));
    uniform(coarse_, "spread", float(2 << top));
    pass(coarse_, flow_[top]);
    for (int i = top - 1; i >= 1; i--) {
        const float texel = float(2 << i);
        uniform(search_, "level", float(i));
        uniform(search_, "spread", texel * 2.0f);
        uniform(search_, "stride", i == 1 ? texel : 2.0f * texel);
        uniform(search_, "smoothness", 0.0001f);
        uniform(search_, "rounds", i == 1 ? 3 : 2);
        bind(2, flow_[i + 1].texture);
        pass(search_, flow_[i]);
    }
    bind(2, flow_[1].texture);
    pass(median_, smooth_);
    bind(2, smooth_.texture);
    glGenerateMipmap(GL_TEXTURE_2D);
    std::swap(smooth_, history_);
}

void Interpolator::prepare(float t) {
    glBindVertexArray(vao_);
    bind(2, history_.texture);
    pass(base_, moved_);
    glClearDepthf(1.0f);
    glClear(GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    uniform(splat_, "t", t);
    glUseProgram(splat_);
    glDrawArrays(GL_POINTS, 0, moved_.width * moved_.height);
    glDisable(GL_DEPTH_TEST);
    const GLenum depth = GL_DEPTH_ATTACHMENT;
    glInvalidateFramebuffer(GL_FRAMEBUFFER, 1, &depth);

    bind(0, lumas_[last_ ^ 1].texture);
    bind(1, lumas_[last_].texture);
    bind(2, moved_.texture);
    uniform(select_, "t", t);
    pass(select_, selected_);
    bind(2, selected_.texture);
    pass(stats_, small_);
    bind(4, small_.texture);
    glGenerateMipmap(GL_TEXTURE_2D);
}

void Interpolator::turn(int quarters) {
    quarters_ = quarters;
    uniform(draw_, "quarters", quarters);
    uniform(blit_, "quarters", quarters);
}

void Interpolator::viewport() {
    const bool sideways = quarters_ % 2 != 0;
    glViewport(0, 0, sideways ? height_ : width_, sideways ? width_ : height_);
}

void Interpolator::draw(float t) {
    glBindVertexArray(vao_);
    bind(3, history_.texture);
    bind(4, small_.texture);
    bind(0, color_[last_ ^ 1].texture);
    bind(1, color_[last_].texture);
    bind(2, selected_.texture);
    uniform(draw_, "t", t);
    viewport();
    glUseProgram(draw_);
    glDrawArrays(GL_TRIANGLES, 0, 3);
}

void Interpolator::drawLast() {
    glBindVertexArray(vao_);
    bind(2, color_[last_].texture);
    viewport();
    glUseProgram(blit_);
    glDrawArrays(GL_TRIANGLES, 0, 3);
}

void Interpolator::stats(float* unexplained, float* change) {
    glBindVertexArray(vao_);
    glBindFramebuffer(GL_FRAMEBUFFER, small_.fbo);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, pbo_);
    glReadPixels(0, 0, 32, 16, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    *unexplained = *change = 0;
    auto* p = static_cast<const uint8_t*>(
            glMapBufferRange(GL_PIXEL_PACK_BUFFER, 0, 32 * 16 * 4, GL_MAP_READ_BIT));
    if (p != nullptr) {
        for (int i = 0; i < 32 * 16; i++) {
            *unexplained += p[4 * i] / 255.0f / 512;
            *change += p[4 * i + 1] / 255.0f / 8 / 512;
        }
        glUnmapBuffer(GL_PIXEL_PACK_BUFFER);
    }
    glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
}

}  // namespace framegen
