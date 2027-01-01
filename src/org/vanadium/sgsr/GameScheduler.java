/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

package org.vanadium.sgsr;

import android.content.ContentResolver;
import android.content.Context;
import android.provider.Settings;
import android.text.TextUtils;

import java.util.Map;
import java.util.TreeMap;

/**
 * The settings that com.android.server.app.GameSchedulerController reads on every change.
 *
 * <ul>
 *   <li>game_scheduler: one of the modes.
 *   <li>game_scheduler_apps: {@code package=1,package=0,...}, the apps that are, or are not, to be
 *       taken for games. Only holds the ones that differ from what the app says of itself.
 * </ul>
 */
final class GameScheduler {
    static final int MODE_OFF = 0;
    static final int MODE_GAMES = 1;
    static final int MODE_ALWAYS = 2;

    /** Declared by the devices that have a scheduler for games. */
    private static final String FEATURE = "org.vanadium.game_scheduler";
    private static final String MODE = "game_scheduler";
    private static final String APPS = "game_scheduler_apps";

    private final ContentResolver mResolver;
    private final boolean mSupported;
    private final Map<String, Boolean> mApps = new TreeMap<>();

    GameScheduler(Context context) {
        mResolver = context.getContentResolver();
        mSupported = context.getPackageManager().hasSystemFeature(FEATURE);
        String apps = Settings.Global.getString(mResolver, APPS);
        if (!TextUtils.isEmpty(apps)) {
            for (String entry : apps.split(",")) {
                int separator = entry.indexOf('=');
                if (separator > 0) {
                    mApps.put(entry.substring(0, separator), entry.endsWith("=1"));
                }
            }
        }
    }

    boolean isSupported() {
        return mSupported;
    }

    int getMode() {
        int mode = Settings.Global.getInt(mResolver, MODE, MODE_OFF);
        return mode >= MODE_OFF && mode <= MODE_ALWAYS ? mode : MODE_OFF;
    }

    boolean setMode(int mode) {
        return Settings.Global.putInt(mResolver, MODE, mode);
    }

    /** Returns whether the choice for each app has an effect. */
    boolean isPerApp() {
        return mSupported && getMode() == MODE_GAMES;
    }

    boolean isGame(AppListAdapter.App app) {
        return mApps.getOrDefault(app.packageName(), app.isGame());
    }

    boolean setGame(AppListAdapter.App app, boolean game) {
        if (game == app.isGame()) {
            mApps.remove(app.packageName());
        } else {
            mApps.put(app.packageName(), game);
        }
        StringBuilder value = new StringBuilder();
        mApps.forEach((name, choice) -> value.append(value.isEmpty() ? "" : ",")
                .append(name).append('=').append(choice ? 1 : 0));
        return Settings.Global.putString(mResolver, APPS, value.toString());
    }
}
