/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

package org.vanadium.sgsr;

import android.app.ActivityManager;
import android.content.Intent;
import android.content.pm.ApplicationInfo;
import android.content.pm.PackageManager;
import android.content.pm.ResolveInfo;
import android.os.Bundle;
import android.os.PowerManager;
import android.os.Process;
import android.text.Editable;
import android.text.TextWatcher;
import android.util.Log;
import android.view.View;
import android.view.inputmethod.InputMethodInfo;
import android.view.inputmethod.InputMethodManager;
import android.widget.CompoundButton;
import android.widget.EditText;
import android.widget.TextView;

import androidx.activity.EdgeToEdge;
import androidx.appcompat.app.AppCompatActivity;
import androidx.core.graphics.Insets;
import androidx.core.view.ViewCompat;
import androidx.core.view.WindowInsetsCompat;
import androidx.recyclerview.widget.LinearLayoutManager;
import androidx.recyclerview.widget.RecyclerView;
import androidx.recyclerview.widget.SimpleItemAnimator;

import com.google.android.material.chip.ChipGroup;
import com.google.android.material.dialog.MaterialAlertDialogBuilder;
import com.google.android.material.snackbar.Snackbar;

import java.text.Collator;
import java.util.ArrayList;
import java.util.Comparator;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.Set;
import java.util.TreeSet;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

public final class MainActivity extends AppCompatActivity implements AppListAdapter.Callback {
    private static final String TAG = "SGSR";
    // UserHandle.PER_USER_RANGE
    private static final int PER_USER_RANGE = 100000;

    private final ExecutorService mExecutor = Executors.newSingleThreadExecutor();
    private final AppListAdapter mAdapter = new AppListAdapter(this);

    private Config mConfig;
    private GameScheduler mScheduler;
    private FrameGeneration mFrameGeneration;
    private List<AppListAdapter.App> mApps;
    private EditText mSearch;
    private ChipGroup mFilters;
    private TextView mSchedulerSummary;
    private TextView mSystemSummary;
    private CompoundButton mSystemSwitch;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        EdgeToEdge.enable(this);
        super.onCreate(savedInstanceState);
        setContentView(R.layout.activity_main);
        mConfig = new Config(this);
        mScheduler = new GameScheduler(this);
        mFrameGeneration = new FrameGeneration(this);

        RecyclerView list = findViewById(R.id.list);
        list.setLayoutManager(new LinearLayoutManager(this));
        list.setAdapter(mAdapter);
        // The change animation would replace the switch while it is moving.
        ((SimpleItemAnimator) list.getItemAnimator()).setSupportsChangeAnimations(false);

        ViewCompat.setOnApplyWindowInsetsListener(findViewById(R.id.root), (view, insets) -> {
            Insets bars = insets.getInsets(WindowInsetsCompat.Type.systemBars()
                    | WindowInsetsCompat.Type.displayCutout() | WindowInsetsCompat.Type.ime());
            findViewById(R.id.app_bar).setPadding(bars.left, bars.top, bars.right, 0);
            list.setPadding(bars.left, 0, bars.right, bars.bottom);
            return WindowInsetsCompat.CONSUMED;
        });

        mSearch = findViewById(R.id.search);
        mSearch.addTextChangedListener(new TextWatcher() {
            @Override
            public void beforeTextChanged(CharSequence text, int start, int count, int after) {}

            @Override
            public void onTextChanged(CharSequence text, int start, int before, int count) {}

            @Override
            public void afterTextChanged(Editable text) {
                showApps();
            }
        });
        mFilters = findViewById(R.id.filters);
        mFilters.setOnCheckedStateChangeListener((group, ids) -> showApps());

        mSystemSummary = findViewById(R.id.system_summary);
        mSystemSwitch = findViewById(R.id.system_switch);
        findViewById(R.id.system_card).setOnClickListener(view -> chooseSystemQuality());
        findViewById(R.id.system_adjust).setOnClickListener(view -> chooseSystemQuality());
        showSystem();

        mSchedulerSummary = findViewById(R.id.scheduler_summary);
        View schedulerCard = findViewById(R.id.scheduler_card);
        schedulerCard.setVisibility(mScheduler.isSupported() ? View.VISIBLE : View.GONE);
        schedulerCard.setOnClickListener(view -> chooseSchedulerMode());
        findViewById(R.id.scheduler_change).setOnClickListener(view -> chooseSchedulerMode());
        showScheduler();

        mExecutor.execute(() -> {
            List<AppListAdapter.App> apps = loadApps();
            runOnUiThread(() -> {
                mApps = apps;
                if (savedInstanceState == null && apps.stream().noneMatch(app -> app.isGame())) {
                    mFilters.check(R.id.filter_all);
                }
                showApps();
            });
        });
    }

    @Override
    protected void onDestroy() {
        mExecutor.shutdownNow();
        super.onDestroy();
    }

    private static Intent launcherIntent(String category) {
        return new Intent(Intent.ACTION_MAIN).addCategory(category);
    }

    private List<AppListAdapter.App> loadApps() {
        PackageManager pm = getPackageManager();
        Map<String, AppListAdapter.App> apps = new LinkedHashMap<>();
        for (ResolveInfo info : pm.queryIntentActivities(launcherIntent(Intent.CATEGORY_LAUNCHER),
                PackageManager.ResolveInfoFlags.of(0))) {
            ApplicationInfo app = info.activityInfo.applicationInfo;
            // The framework never scales what runs as a part of the system.
            boolean isSystem = app.uid % PER_USER_RANGE < Process.FIRST_APPLICATION_UID;
            if (isSystem || app.packageName.equals(getPackageName())
                    || apps.containsKey(app.packageName)) {
                continue;
            }
            boolean isGame = app.category == ApplicationInfo.CATEGORY_GAME
                    || (app.flags & ApplicationInfo.FLAG_IS_GAME) != 0;
            apps.put(app.packageName, new AppListAdapter.App(app.packageName,
                    app.loadLabel(pm).toString(), isGame, app.loadIcon(pm)));
        }
        List<AppListAdapter.App> sorted = new ArrayList<>(apps.values());
        sorted.sort(Comparator.comparing(AppListAdapter.App::label, Collator.getInstance()));
        return sorted;
    }

    private void showApps() {
        if (mApps == null) {
            return;
        }
        String query = mSearch.getText().toString().trim().toLowerCase(Locale.getDefault());
        int filter = mFilters.getCheckedChipId();
        List<AppListAdapter.App> shown = new ArrayList<>();
        for (AppListAdapter.App app : mApps) {
            boolean matches = filter == R.id.filter_all
                    || (filter == R.id.filter_games ? app.isGame()
                            : isOn(app) || mFrameGeneration.isOn(app.packageName()));
            if (matches && (app.label().toLowerCase(Locale.getDefault()).contains(query)
                    || app.packageName().contains(query))) {
                shown.add(app);
            }
        }
        mAdapter.setApps(shown);
        findViewById(R.id.empty).setVisibility(shown.isEmpty() ? View.VISIBLE : View.GONE);
    }

    private String describe(Quality quality) {
        return getString(R.string.quality_summary, quality.scale(),
                QualitySheet.formatSharpness(quality.sharpness()));
    }

    // The whole system

    private void showSystem() {
        Quality quality = mConfig.getAllApps();
        mSystemSummary.setText(quality == null ? getString(R.string.whole_system_off)
                : getString(R.string.whole_system_on, describe(quality)));
        mSystemSwitch.setOnCheckedChangeListener(null);
        mSystemSwitch.setChecked(quality != null);
        mSystemSwitch.setOnCheckedChangeListener((view, on) -> {
            if (on) {
                chooseSystemQuality();
            } else {
                saveSystem(null);
            }
        });
    }

    private void chooseSystemQuality() {
        Quality current = mConfig.getAllApps();
        QualitySheet.show(this, getString(R.string.whole_system), R.string.apply_system,
                current != null ? current : SocProfile.getDefault(this), null, null,
                this::saveSystem, this::showSystem);
    }

    /** Returns the packages that every other app depends on, which must keep working. */
    private Set<String> getSystemPackages() {
        Set<String> packages = new TreeSet<>();
        packages.add(getPackageName());
        for (ResolveInfo info : getPackageManager().queryIntentActivities(
                launcherIntent(Intent.CATEGORY_HOME), PackageManager.ResolveInfoFlags.of(0))) {
            packages.add(info.activityInfo.packageName);
        }
        for (InputMethodInfo info : getSystemService(InputMethodManager.class)
                .getInputMethodList()) {
            packages.add(info.getPackageName());
        }
        return packages;
    }

    private void saveSystem(Quality quality) {
        boolean saved = save(() -> mConfig.setAllApps(quality, getSystemPackages()));
        showSystem();
        showApps();
        if (saved) {
            new MaterialAlertDialogBuilder(this)
                    .setTitle(R.string.restart_title)
                    .setMessage(R.string.restart_message)
                    .setNegativeButton(R.string.restart_later, null)
                    .setPositiveButton(R.string.restart_now, (dialog, which) ->
                            getSystemService(PowerManager.class).reboot(null))
                    .show();
        }
    }

    // The CPU scheduler for games

    private void showScheduler() {
        mSchedulerSummary.setText(switch (mScheduler.getMode()) {
            case GameScheduler.MODE_GAMES -> R.string.scheduler_games_summary;
            case GameScheduler.MODE_ALWAYS -> R.string.scheduler_always_summary;
            default -> R.string.scheduler_off_summary;
        });
    }

    private void chooseSchedulerMode() {
        // In the order of the modes.
        CharSequence[] modes = {getString(R.string.scheduler_off),
                getString(R.string.scheduler_games), getString(R.string.scheduler_always)};
        new MaterialAlertDialogBuilder(this)
                .setTitle(R.string.scheduler)
                .setSingleChoiceItems(modes, mScheduler.getMode(), (dialog, mode) -> {
                    save(() -> mScheduler.setMode(mode));
                    dialog.dismiss();
                    showScheduler();
                    showApps();
                })
                .setNegativeButton(android.R.string.cancel, null)
                .show();
    }

    // One app

    @Override
    public boolean isOn(AppListAdapter.App app) {
        Quality quality = mConfig.getApp(app.packageName());
        return quality != null ? !quality.isFull() : mConfig.followsAllApps(app.packageName());
    }

    @Override
    public CharSequence getSummary(AppListAdapter.App app) {
        String summary = getQualitySummary(app);
        if (mFrameGeneration.isOn(app.packageName())) {
            summary = getString(R.string.summary_with_frame_generation, summary);
        }
        return mScheduler.isPerApp() && mScheduler.isGame(app)
                ? getString(R.string.summary_with_scheduler, summary) : summary;
    }

    private String getQualitySummary(AppListAdapter.App app) {
        Quality quality = mConfig.getApp(app.packageName());
        if (quality != null && !quality.isFull()) {
            return describe(quality);
        }
        return getString(quality == null && mConfig.followsAllApps(app.packageName())
                ? R.string.app_follows_system : R.string.app_off);
    }

    @Override
    public void onToggle(AppListAdapter.App app, boolean on) {
        boolean systemOn = mConfig.followsAllApps(app.packageName());
        if (on) {
            saveApp(app, systemOn ? null : SocProfile.getDefault(this));
        } else {
            saveApp(app, systemOn ? Quality.FULL : null);
        }
    }

    @Override
    public void onClick(AppListAdapter.App app) {
        Quality current = mConfig.getApp(app.packageName());
        if (current == null || current.isFull()) {
            Quality all = mConfig.getAllApps();
            current = all != null ? all : SocProfile.getDefault(this);
        }
        QualitySheet.Toggle scheduler = !mScheduler.isPerApp() ? null
                : new QualitySheet.Toggle(mScheduler.isGame(app), on -> {
                    save(() -> mScheduler.setGame(app, on));
                    mAdapter.update(app);
                });
        QualitySheet.Toggle frameGeneration = new QualitySheet.Toggle(
                mFrameGeneration.isOn(app.packageName()), on -> {
                    save(() -> mFrameGeneration.set(app.packageName(), on));
                    mAdapter.update(app);
                });
        QualitySheet.show(this, app.label(), R.string.apply_app, current, scheduler,
                frameGeneration, quality -> saveApp(app, quality), () -> {});
    }

    private void saveApp(AppListAdapter.App app, Quality quality) {
        if (save(() -> mConfig.setApp(app.packageName(), quality)) && !stop(app.packageName())) {
            Snackbar.make(findViewById(R.id.root),
                    getString(R.string.applies_next_start, app.label()), Snackbar.LENGTH_LONG)
                    .show();
        }
        mAdapter.update(app);
    }

    private boolean stop(String packageName) {
        try {
            // Not in the public SDK.
            ActivityManager.class.getMethod("forceStopPackage", String.class)
                    .invoke(getSystemService(ActivityManager.class), packageName);
            return true;
        } catch (ReflectiveOperationException e) {
            Log.w(TAG, "Could not stop " + packageName, e);
            return false;
        }
    }

    private interface Change {
        boolean apply();
    }

    private boolean save(Change change) {
        boolean saved = false;
        try {
            saved = change.apply();
        } catch (SecurityException e) {
            Log.e(TAG, "Could not write the settings", e);
        }
        if (!saved) {
            Snackbar.make(findViewById(R.id.root), R.string.save_failed, Snackbar.LENGTH_LONG)
                    .show();
        }
        return saved;
    }
}
