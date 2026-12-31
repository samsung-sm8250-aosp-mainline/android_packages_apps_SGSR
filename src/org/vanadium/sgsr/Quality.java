/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

package org.vanadium.sgsr;

/** How an app is drawn: the share of the screen resolution and the sharpness, in percent. */
record Quality(int scale, int sharpness) {
    static final int MIN_SCALE = 50;
    static final int MAX_SCALE = 95;
    static final int SCALE_STEP = 5;
    static final int MIN_SHARPNESS = 100;
    static final int MAX_SHARPNESS = 200;
    static final int SHARPNESS_STEP = 10;

    /** Marks an app that keeps the full resolution while all the others are scaled. */
    static final Quality FULL = new Quality(100, MIN_SHARPNESS);

    boolean isFull() {
        return scale >= 100;
    }

    /** Returns the closest value that the sliders can show. */
    Quality forSliders() {
        return new Quality(snap(scale, MIN_SCALE, MAX_SCALE, SCALE_STEP),
                snap(sharpness, MIN_SHARPNESS, MAX_SHARPNESS, SHARPNESS_STEP));
    }

    private static int snap(int value, int min, int max, int step) {
        int clamped = Math.max(min, Math.min(max, value));
        return min + Math.round((clamped - min) / (float) step) * step;
    }

    static Quality parse(String text) {
        String[] parts = text.split(":");
        if (parts.length != 2) {
            return null;
        }
        try {
            return new Quality(Integer.parseInt(parts[0]), Integer.parseInt(parts[1]));
        } catch (NumberFormatException e) {
            return null;
        }
    }

    @Override
    public String toString() {
        return scale + ":" + sharpness;
    }
}
