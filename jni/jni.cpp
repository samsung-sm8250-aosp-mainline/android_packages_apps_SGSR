/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#include <android/native_window_jni.h>
#include <android/surface_texture_jni.h>
#include <jni.h>

#include "session.h"

using framegen::Session;

extern "C" JNIEXPORT jlong JNICALL Java_org_vanadium_sgsr_FrameGenSession_nativeStart(
        JNIEnv* env, jclass, jobject input, jobject output, jint width, jint height,
        jint rotation, jfloat refresh_rate) {
    return reinterpret_cast<jlong>(new Session(ASurfaceTexture_fromSurfaceTexture(env, input),
                                               ANativeWindow_fromSurface(env, output), width,
                                               height, rotation, refresh_rate));
}

extern "C" JNIEXPORT void JNICALL
Java_org_vanadium_sgsr_FrameGenSession_nativeFrameAvailable(JNIEnv*, jclass, jlong session) {
    reinterpret_cast<Session*>(session)->onFrameAvailable();
}

extern "C" JNIEXPORT jlong JNICALL
Java_org_vanadium_sgsr_FrameGenSession_nativeTakeInterval(JNIEnv*, jclass, jlong session) {
    return reinterpret_cast<Session*>(session)->takeInterval();
}

extern "C" JNIEXPORT void JNICALL
Java_org_vanadium_sgsr_FrameGenSession_nativeStop(JNIEnv*, jclass, jlong session) {
    delete reinterpret_cast<Session*>(session);
}
