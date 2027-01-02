/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

package org.vanadium.sgsr;

import android.content.Context;
import android.graphics.Point;
import android.view.View;
import android.view.WindowManager;
import android.widget.Button;
import android.widget.CompoundButton;
import android.widget.TextView;

import com.google.android.material.bottomsheet.BottomSheetBehavior;
import com.google.android.material.bottomsheet.BottomSheetDialog;
import com.google.android.material.slider.Slider;

import java.util.Locale;
import java.util.function.Consumer;

/** Asks for the resolution and the sharpness. */
final class QualitySheet {
    /** Something else to turn on or off for the app. Applies at once. */
    record Toggle(boolean on, Consumer<Boolean> onChange) {}

    private QualitySheet() {}

    static String formatSharpness(int sharpness) {
        return String.format(Locale.getDefault(), "%.1f", sharpness / 100f);
    }

    static void show(Context context, CharSequence title, int applyText, Quality initial,
            Toggle scheduler, Toggle frameGeneration, Consumer<Quality> onApply,
            Runnable onCancel) {
        BottomSheetDialog dialog = new BottomSheetDialog(context);
        dialog.setContentView(R.layout.sheet_quality);
        dialog.getBehavior().setState(BottomSheetBehavior.STATE_EXPANDED);
        dialog.getBehavior().setSkipCollapsed(true);
        ((TextView) dialog.findViewById(R.id.title)).setText(title);

        var bounds = context.getSystemService(WindowManager.class).getMaximumWindowMetrics()
                .getBounds();
        Point screen = new Point(bounds.width(), bounds.height());
        Quality quality = initial.forSliders();

        Slider scale = dialog.findViewById(R.id.scale);
        TextView scaleValue = dialog.findViewById(R.id.scale_value);
        setUp(scale, Quality.MIN_SCALE, Quality.MAX_SCALE, Quality.SCALE_STEP, quality.scale(),
                value -> context.getString(R.string.resolution_value, value,
                        screen.x * value / 100, screen.y * value / 100), scaleValue);

        Slider sharpness = dialog.findViewById(R.id.sharpness);
        TextView sharpnessValue = dialog.findViewById(R.id.sharpness_value);
        setUp(sharpness, Quality.MIN_SHARPNESS, Quality.MAX_SHARPNESS, Quality.SHARPNESS_STEP,
                quality.sharpness(), QualitySheet::formatSharpness, sharpnessValue);

        setUp(dialog.findViewById(R.id.scheduler), scheduler);
        setUp(dialog.findViewById(R.id.frame_generation), frameGeneration);
        dialog.findViewById(R.id.frame_generation_description)
                .setVisibility(frameGeneration != null ? View.VISIBLE : View.GONE);

        Button apply = dialog.findViewById(R.id.apply);
        apply.setText(applyText);
        apply.setOnClickListener(view -> {
            // Not cancel(), which is for leaving without a choice.
            dialog.dismiss();
            onApply.accept(new Quality(Math.round(scale.getValue()),
                    Math.round(sharpness.getValue())));
        });
        dialog.setOnCancelListener(view -> onCancel.run());
        dialog.show();
    }

    private static void setUp(CompoundButton button, Toggle toggle) {
        if (toggle != null) {
            button.setVisibility(View.VISIBLE);
            button.setChecked(toggle.on());
            button.setOnCheckedChangeListener((view, on) -> toggle.onChange().accept(on));
        }
    }

    private interface Formatter {
        String format(int value);
    }

    private static void setUp(Slider slider, int min, int max, int step, int value,
            Formatter formatter, TextView text) {
        slider.setValueFrom(min);
        slider.setValueTo(max);
        slider.setStepSize(step);
        slider.setValue(value);
        slider.setLabelFormatter(position -> formatter.format(Math.round(position)));
        slider.addOnChangeListener((view, position, fromUser) ->
                text.setText(formatter.format(Math.round(position))));
        text.setText(formatter.format(value));
    }
}
