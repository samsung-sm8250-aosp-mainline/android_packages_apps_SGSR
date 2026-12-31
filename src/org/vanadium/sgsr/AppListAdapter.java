/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

package org.vanadium.sgsr;

import android.graphics.drawable.Drawable;
import android.view.LayoutInflater;
import android.view.View;
import android.view.ViewGroup;
import android.widget.CompoundButton;
import android.widget.ImageView;
import android.widget.TextView;

import androidx.recyclerview.widget.RecyclerView;

import java.util.List;

final class AppListAdapter extends RecyclerView.Adapter<AppListAdapter.Holder> {
    record App(String packageName, String label, boolean isGame, Drawable icon) {}

    interface Callback {
        boolean isOn(App app);

        CharSequence getSummary(App app);

        void onToggle(App app, boolean on);

        void onClick(App app);
    }

    static final class Holder extends RecyclerView.ViewHolder {
        final ImageView icon;
        final TextView label;
        final TextView summary;
        final CompoundButton toggle;

        Holder(View view) {
            super(view);
            icon = view.findViewById(R.id.icon);
            label = view.findViewById(R.id.label);
            summary = view.findViewById(R.id.summary);
            toggle = view.findViewById(R.id.toggle);
        }
    }

    private final Callback mCallback;
    private List<App> mApps = List.of();

    AppListAdapter(Callback callback) {
        mCallback = callback;
    }

    void setApps(List<App> apps) {
        mApps = apps;
        notifyDataSetChanged();
    }

    void update(App app) {
        int position = mApps.indexOf(app);
        if (position >= 0) {
            notifyItemChanged(position);
        }
    }

    @Override
    public Holder onCreateViewHolder(ViewGroup parent, int viewType) {
        return new Holder(LayoutInflater.from(parent.getContext())
                .inflate(R.layout.item_app, parent, false));
    }

    @Override
    public void onBindViewHolder(Holder holder, int position) {
        App app = mApps.get(position);
        holder.icon.setImageDrawable(app.icon());
        holder.label.setText(app.label());
        holder.summary.setText(mCallback.getSummary(app));
        holder.toggle.setContentDescription(app.label());
        // Without the listener, as this is not the user changing it.
        holder.toggle.setOnCheckedChangeListener(null);
        holder.toggle.setChecked(mCallback.isOn(app));
        holder.toggle.setOnCheckedChangeListener((view, on) -> mCallback.onToggle(app, on));
        holder.itemView.setOnClickListener(view -> mCallback.onClick(app));
    }

    @Override
    public int getItemCount() {
        return mApps.size();
    }
}
