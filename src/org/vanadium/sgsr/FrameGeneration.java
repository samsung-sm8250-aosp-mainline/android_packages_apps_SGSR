/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

package org.vanadium.sgsr;

import android.content.ContentResolver;
import android.content.Context;
import android.provider.Settings;
import android.text.TextUtils;

import java.util.Set;
import java.util.TreeSet;

/**
 * The setting that com.android.server.app.FrameGenerationController reads on every change.
 *
 * <p>frame_generation_apps: {@code package,...}, the apps to generate frames for.
 */
final class FrameGeneration {
    private static final String APPS = "frame_generation_apps";

    private final ContentResolver mResolver;
    private final Set<String> mApps = new TreeSet<>();

    FrameGeneration(Context context) {
        mResolver = context.getContentResolver();
        String apps = Settings.Global.getString(mResolver, APPS);
        if (!TextUtils.isEmpty(apps)) {
            mApps.addAll(Set.of(apps.split(",")));
        }
    }

    boolean isOn(String packageName) {
        return mApps.contains(packageName);
    }

    boolean set(String packageName, boolean on) {
        if (on) {
            mApps.add(packageName);
        } else {
            mApps.remove(packageName);
        }
        return Settings.Global.putString(mResolver, APPS, TextUtils.join(",", mApps));
    }
}
