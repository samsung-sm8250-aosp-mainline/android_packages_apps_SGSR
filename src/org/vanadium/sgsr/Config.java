/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

package org.vanadium.sgsr;

import android.content.ContentResolver;
import android.content.Context;
import android.provider.Settings;
import android.text.TextUtils;

import java.util.Collection;
import java.util.Map;
import java.util.Set;
import java.util.TreeMap;
import java.util.TreeSet;

/**
 * The settings that com.android.server.wm.UpscaleController reads.
 *
 * <ul>
 *   <li>upscale_apps: {@code package=scale:sharpness,...}. Read again on every change, and used
 *       by the processes that start from then on.
 *   <li>upscale_all_apps: {@code scale:sharpness;package,...}. The packages are the ones to leave
 *       alone. Read once at boot, as most apps are already running afterwards.
 * </ul>
 */
final class Config {
    private static final String APPS = "upscale_apps";
    private static final String ALL_APPS = "upscale_all_apps";

    private final ContentResolver mResolver;
    private final Map<String, Quality> mApps = new TreeMap<>();
    private final Set<String> mExcluded = new TreeSet<>();
    private Quality mAllApps;

    Config(Context context) {
        mResolver = context.getContentResolver();
        String apps = Settings.Global.getString(mResolver, APPS);
        if (!TextUtils.isEmpty(apps)) {
            for (String entry : apps.split(",")) {
                int separator = entry.indexOf('=');
                Quality quality =
                        separator > 0 ? Quality.parse(entry.substring(separator + 1)) : null;
                if (quality != null) {
                    mApps.put(entry.substring(0, separator), quality);
                }
            }
        }
        String all = Settings.Global.getString(mResolver, ALL_APPS);
        if (!TextUtils.isEmpty(all)) {
            String[] parts = all.split(";", 2);
            mAllApps = Quality.parse(parts[0]);
            if (parts.length == 2) {
                mExcluded.addAll(Set.of(parts[1].split(",")));
            }
        }
    }

    /** Returns what applies to all apps, or null when only the chosen ones are scaled. */
    Quality getAllApps() {
        return mAllApps;
    }

    boolean setAllApps(Quality quality, Collection<String> excluded) {
        mAllApps = quality;
        mExcluded.clear();
        mExcluded.addAll(excluded);
        return Settings.Global.putString(mResolver, ALL_APPS,
                quality == null ? "" : quality + ";" + TextUtils.join(",", excluded));
    }

    /** Returns whether this app is scaled without a choice of its own. */
    boolean followsAllApps(String packageName) {
        return mAllApps != null && !mExcluded.contains(packageName);
    }

    /** Returns the choice for this app, or null if there is none. */
    Quality getApp(String packageName) {
        return mApps.get(packageName);
    }

    boolean setApp(String packageName, Quality quality) {
        if (quality == null) {
            mApps.remove(packageName);
        } else {
            mApps.put(packageName, quality);
        }
        StringBuilder value = new StringBuilder();
        mApps.forEach((name, choice) -> value.append(value.isEmpty() ? "" : ",")
                .append(name).append('=').append(choice));
        return Settings.Global.putString(mResolver, APPS, value.toString());
    }
}
