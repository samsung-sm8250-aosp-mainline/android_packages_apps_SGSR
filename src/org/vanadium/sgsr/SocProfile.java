/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

package org.vanadium.sgsr;

import android.content.Context;
import android.os.Build;

/** The suggested quality for the GPU of this SoC. See res/values/soc_profiles.xml. */
final class SocProfile {
    private SocProfile() {}

    static Quality getDefault(Context context) {
        Quality fallback = null;
        for (String entry : context.getResources().getStringArray(R.array.soc_profiles)) {
            String[] parts = entry.split("=");
            if (parts[0].equalsIgnoreCase(Build.SOC_MODEL)) {
                return Quality.parse(parts[1]);
            }
            if (parts[0].equals("default")) {
                fallback = Quality.parse(parts[1]);
            }
        }
        return fallback;
    }
}
