//
// SPDX-FileCopyrightText: The LineageOS Project
// SPDX-License-Identifier: Apache-2.0
//

#pragma once

#include <GLES3/gl31.h>

namespace framegen {

// Creates frames in between two frames of a game, from their pixels alone.
//
// The motion is found by looking in the earlier frame for every block of the
// later one. The blocks are then moved to where they are in the new frame.
//
// Needs a current OpenGL ES 3.1 context with EXT_color_buffer_half_float.
class Interpolator {
  public:
    ~Interpolator();

    bool init(int width, int height, bool external_input);

    // Makes the later frame the earlier one, and takes `texture` as the later.
    // With external input the texture is a GL_TEXTURE_EXTERNAL_OES.
    void push(GLuint texture, const float transform[16]);

    // Estimates the motion between the two frames. Call once after push().
    void estimate();

    // Finds the motion of each pixel at `t`, 0 is the earlier frame and 1 the
    // later. Changes the bound framebuffer.
    void prepare(float t);

    // Draws the frame at the `t` given to prepare() to the bound framebuffer.
    void draw(float t);

    // Has draw() and drawLast() turn the picture by this many quarters of a
    // circle, clockwise. An odd number swaps the width and the height.
    void turn(int quarters);

    // Draws the later frame as it is.
    void drawLast();

    // Share of the picture, 0 to 1, where no motion explains the change, and
    // mean change between the frames. Waits for the GPU.
    void stats(float* unexplained, float* change);

    bool ready() const { return frames_ >= 2; }
    void reset() { frames_ = 0; }

  private:
    // Each motion covers a square of this many times the texel of its luma.
    static constexpr int kGridShift = 2;
    static constexpr int kMips = 6;  // mip 0 of the luma is half of the size

    struct Target {
        GLuint texture = 0, fbo = 0;
        int width = 0, height = 0;
    };

    GLuint program(const char* fragment, const char* defines = "", const char* vertex = nullptr);
    Target target(int width, int height, GLenum format, int levels = 1);
    void pass(GLuint program, const Target& target);
    void viewport();
    void bind(int unit, GLuint texture, GLenum kind = GL_TEXTURE_2D);

    int width_ = 0, height_ = 0, frames_ = 0, last_ = 0;
    bool external_ = false, have_flow_ = false;
    GLuint vao_ = 0, pbo_ = 0, depth_ = 0;
    GLuint copy_ = 0, luma_ = 0, patch_ = 0, coarse_ = 0, search_ = 0, median_ = 0,
           select_ = 0, splat_ = 0,
           base_ = 0, draw_ = 0,
           stats_ = 0, blit_ = 0;
    int quarters_ = 0;
    Target color_[2], lumas_[2], patches_[2][kMips], luminance_, flow_[kMips], smooth_,
            selected_, history_, moved_, small_;
};

}  // namespace framegen
