// SPDX-FileCopyrightText: 2026 MarmieQi
// SPDX-License-Identifier: Apache-2.0

package verspan.ui;

import static verspan.ui.VerSpanText.tr;

import android.app.Activity;
import android.text.SpannableStringBuilder;
import android.text.Spanned;
import android.text.style.ForegroundColorSpan;
import android.app.Application;
import static verspan.ui.VerSpanStyle.*;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.PixelFormat;
import android.graphics.Typeface;


import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.util.DisplayMetrics;
import android.util.Log;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowManager;
import android.widget.EditText;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

import org.json.JSONArray;
import org.json.JSONObject;

import java.lang.reflect.Field;
import java.lang.reflect.Method;
import java.util.Locale;
import java.util.Map;

/**
 * Pure native Android View floating overlay (zero WebView, instant 0ms open/close).
 */
public final class VerSpanUiEntry implements Application.ActivityLifecycleCallbacks {
    private static final String TAG = "VerSpan";
    private static final Handler MAIN = new Handler(Looper.getMainLooper());



    private static Application sApp;
    private static VerSpanUiEntry sLifecycle;
    private static Activity sActivity;
    private static WindowManager sWm;
    private static int sGeneration;

    private static View sPillView;
    private static View sPillDot;
    private static TextView sPillStatus;
    private static WindowManager.LayoutParams sPillParams;
    private static boolean sPillAttached;

    private static View sPanelRoot;
    private static WindowManager.LayoutParams sPanelParams;
    private static boolean sPanelAttached;
    private static boolean sPanelOpen;
    private static boolean sMainMenu;

    private static int sActiveTab = 0;
    private static VerSpanNavigation sNavigation;
    private static LinearLayout sPendingBanner;
    private static TextView sPendingText;
    private static TextView sUndoBtn;
    private static LinearLayout sOnlineProgressWrap;
    private static TextView sOnlineProgressLabel;
    private static TextView sOnlineProgressPct;
    private static TaskProgressBar sOnlineProgressBar;
    private static TextView sOnlineErrorText;
    private static boolean sTaskBusy;

    private static TextView sPillAction;
    private static LinearLayout sTabContent;
    private static String sLastRenderedSignature = "";
    private static JSONObject sLastState;
    private static boolean sAutoRefreshed;

    private static boolean sValExternal = true;
    private static boolean sValXbox = true;
    private static boolean sValRealms = true;
    private static int sValFallback = 0;
    private static boolean sMirrorEnabled;
    private static String sMirrorPreset;
    private static EditText sEditMirror;
    private static boolean sSettingsBound;

    private VerSpanUiEntry() {}

    public static boolean install() {
        final int gen = ++sGeneration;
        MAIN.post(() -> tryInstall(0, gen));
        return true;
    }

    public static void uninstall() {
        ++sGeneration;
        MAIN.post(() -> {
            MAIN.removeCallbacks(sPollTick);
            detachAllViews();
            if (sApp != null && sLifecycle != null) {
                try { sApp.unregisterActivityLifecycleCallbacks(sLifecycle); } catch (Throwable ignored) {}
            }
            sLifecycle = null;
            sApp = null;
            sActivity = null;
            sWm = null;
        });
    }

    public static void setMainMenu(final boolean mainMenu) {
        MAIN.post(() -> {
            if (sMainMenu == mainMenu) return;
            sMainMenu = mainMenu;
            if (mainMenu && VerSpanText.refresh()) {
                retranslateInPlace();
            }
            if (!mainMenu && sPanelOpen) {
                sPanelOpen = false;
                detachPanel();
            }
            syncVisibility();
            if (mainMenu) refreshStateFromNative(false);
        });
    }

    private static void tryInstall(final int attempt, final int gen) {
        if (gen != sGeneration || sApp != null) return;
        Application app = currentApplication();
        if (app == null) {
            if (attempt < 60) MAIN.postDelayed(() -> tryInstall(attempt + 1, gen), 500);
            else Log.e(TAG, "VerSpanUiEntry: Application unavailable");
            return;
        }
        sApp = app;
        sLifecycle = new VerSpanUiEntry();
        sApp.registerActivityLifecycleCallbacks(sLifecycle);
        attachToActivity(tryFindResumedActivity());
        MAIN.postDelayed(sPollTick, 600);
    }

    private static final Runnable sPollTick = new Runnable() {
        @Override
        public void run() {
            if (sApp == null) return;
            if (sActivity == null || sActivity.isFinishing() || sActivity.isDestroyed()) {
                attachToActivity(tryFindResumedActivity());
            }
            if (sMainMenu) refreshStateFromNative(false);
            MAIN.postDelayed(this, sPanelOpen ? (sTaskBusy ? 150 : 450) : 1800);
        }
    };

    private static void attachToActivity(Activity act) {
        if (act == null || act.isFinishing() || act.isDestroyed()) return;
        if (act == sActivity && sPillAttached) return;
        detachAllViews();
        sActivity = act;
        sWm = act.getWindowManager();
        if (sWm == null) return;
        if (act.getWindow() == null || act.getWindow().getDecorView().getWindowToken() == null) {
            MAIN.postDelayed(() -> {
                if (sApp != null && !act.isFinishing()) attachToActivity(act);
            }, 300);
            return;
        }
        VerSpanText.refresh();
        buildPill(act);
        syncVisibility();
        refreshStateFromNative(true);
    }

    private static void syncVisibility() {
        if (sActivity == null || sWm == null) return;
        if (!sMainMenu) {
            detachPill();
            detachPanel();
            return;
        }
        attachPill();
        if (sPanelOpen) attachPanel();
        else detachPanel();
    }

    private static void buildPill(Activity act) {
        LinearLayout pill = new LinearLayout(act);
        pill.setOrientation(LinearLayout.HORIZONTAL);
        pill.setGravity(Gravity.CENTER_VERTICAL);
        pill.setMinimumHeight(dp(act, 40));
        pill.setPadding(dp(act, 10), dp(act, 5), dp(act, 8), dp(act, 5));
        pill.setBackground(box(C_BG_CARD, C_BORDER, dp(act, 1), dp(act, 8)));
        pill.setElevation(dp(act, 6));

        View dot = new View(act);
        dot.setBackground(box(C_GREEN, 0, 0, dp(act, 4)));
        LinearLayout.LayoutParams dotLp = new LinearLayout.LayoutParams(dp(act, 7), dp(act, 7));
        dotLp.rightMargin = dp(act, 6);
        pill.addView(dot, dotLp);

        TextView title = new TextView(act);
        title.setText("EndWeave");
        title.setTextSize(TypedValue.COMPLEX_UNIT_SP, 12f);
        title.setTypeface(Typeface.DEFAULT_BOLD);
        title.setTextColor(C_TEXT_PRIMARY);
        pill.addView(title);

        TextView ver = new TextView(act);
        ver.setText("");
        ver.setTextSize(TypedValue.COMPLEX_UNIT_SP, 11);
        ver.setTypeface(Typeface.MONOSPACE);
        ver.setTextColor(C_TEXT_SECONDARY);
        pill.addView(ver);

        TextView chip = new TextView(act);
        sPillAction = chip;
        chip.setText(tr("action.manage"));
        chip.setTextSize(TypedValue.COMPLEX_UNIT_SP, 11f);
        chip.setTextColor(C_TEXT_PRIMARY);
        chip.setPadding(dp(act, 6), dp(act, 1), dp(act, 6), dp(act, 1));
        chip.setBackground(box(C_BUTTON, 0, 0, dp(act, 4)));
        LinearLayout.LayoutParams chipLp = new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.WRAP_CONTENT, LinearLayout.LayoutParams.WRAP_CONTENT);
        chipLp.leftMargin = dp(act, 7);
        pill.addView(chip, chipLp);

        DisplayMetrics dm = act.getResources().getDisplayMetrics();
        WindowManager.LayoutParams lp = new WindowManager.LayoutParams(
                WindowManager.LayoutParams.WRAP_CONTENT,
                WindowManager.LayoutParams.WRAP_CONTENT,
                WindowManager.LayoutParams.TYPE_APPLICATION,
                WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE
                        | WindowManager.LayoutParams.FLAG_FULLSCREEN
                        | WindowManager.LayoutParams.FLAG_LAYOUT_IN_SCREEN
                        | WindowManager.LayoutParams.FLAG_LAYOUT_NO_LIMITS,
                PixelFormat.TRANSLUCENT);
        lp.layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
        lp.gravity = Gravity.CENTER_VERTICAL | Gravity.LEFT;
        lp.x = dp(act, 16);

        final int touchSlop = dp(act, 6);
        pill.setOnTouchListener(new View.OnTouchListener() {
            float downRawX, downRawY;
            int startX, startY;
            boolean dragged;

            @Override
            public boolean onTouch(View v, MotionEvent e) {
                switch (e.getActionMasked()) {
                    case MotionEvent.ACTION_DOWN:
                        downRawX = e.getRawX();
                        downRawY = e.getRawY();
                        startX = lp.x;
                        startY = lp.y;
                        dragged = false;
                        return true;
                    case MotionEvent.ACTION_MOVE:
                        float dx = e.getRawX() - downRawX;
                        float dy = e.getRawY() - downRawY;
                        if (!dragged && (Math.abs(dx) > touchSlop || Math.abs(dy) > touchSlop)) {
                            dragged = true;
                        }
                        if (dragged && sPillAttached && sWm != null) {
                            lp.x = Math.max(0, Math.min(dm.widthPixels - v.getWidth(), Math.round(startX + dx)));
                            int range = dm.heightPixels - v.getHeight();
                            lp.y = Math.max(-range / 2, Math.min(range - range / 2, Math.round(startY + dy)));
                            try { sWm.updateViewLayout(sPillView, lp); } catch (Throwable ignored) {}
                        }
                        return true;
                    case MotionEvent.ACTION_UP:
                        if (!dragged) togglePanel();
                        return true;
                }
                return false;
            }
        });

        sPillView = pill;
        sPillDot = dot;
        sPillStatus = ver;
        sPillParams = lp;
    }

    private static void togglePanel() {
        sPanelOpen = !sPanelOpen;
        if (sPanelOpen) {
            attachPanel();
            refreshStateFromNative(true);
        } else {
            detachPanel();
        }
    }

    @SuppressWarnings("deprecation")
    private static void buildPanel(Activity act) {
        FrameLayout backdrop = new FrameLayout(act);

        backdrop.setSystemUiVisibility(
                View.SYSTEM_UI_FLAG_FULLSCREEN
                        | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
                        | View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY
                        | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN
                        | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION
                        | View.SYSTEM_UI_FLAG_LAYOUT_STABLE);
        backdrop.setOnClickListener(v -> togglePanel());

        backdrop.setBackgroundColor(0x60000000);
        ScrollView scroll = new ScrollView(act);
        sNavigation = new VerSpanNavigation(act, sActiveTab, idx -> {
            sActiveTab = idx;
            sSettingsBound = false;
            if (idx == 1 && !sAutoRefreshed) {
                sAutoRefreshed = true;
                VerSpanNativeBridge.nativeCommand("refresh", "");
            }
            sLastRenderedSignature = "";
            scroll.scrollTo(0, 0);
            renderPanel(act, sLastState);
        }, VerSpanUiEntry::togglePanel);
        VerSpanNavigation panel = sNavigation;
        backdrop.addView(panel, new FrameLayout.LayoutParams(0, 0));
        backdrop.addOnLayoutChangeListener((v, l, t, r, b, ol, ot, or, ob) ->
                VerSpanOverlay.position(backdrop, panel));
        LinearLayout card = panel.content;

        LinearLayout body = new LinearLayout(act);
        body.setOrientation(LinearLayout.VERTICAL);
        body.setPadding(0, 0, 0, unit(act, 8));
        card.addView(body, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f));

        sPendingBanner = new LinearLayout(act);
        sPendingBanner.setOrientation(LinearLayout.HORIZONTAL);
        sPendingBanner.setGravity(Gravity.CENTER_VERTICAL);
        sPendingBanner.setPadding(unit(act, 10), unit(act, 5), unit(act, 8), unit(act, 5));
        sPendingBanner.setBackground(box(C_AMBER_BG, C_AMBER, unit(act, 1), unit(act, 6)));
        sPendingBanner.setVisibility(View.GONE);
        sPendingText = new TextView(act);
        sPendingText.setTextSize(TypedValue.COMPLEX_UNIT_PX, menuDensity(act) * 13);
        sPendingText.setTextColor(C_AMBER_TEXT);
        sPendingBanner.addView(sPendingText, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
        sUndoBtn = makeActionButton(act, tr("action.undo"));
        sUndoBtn.setOnClickListener(v -> {
            VerSpanNativeBridge.nativeCommand("clear_pending", "");
            refreshStateFromNative(true);
        });
        sPendingBanner.addView(sUndoBtn);
        LinearLayout.LayoutParams pendLp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        pendLp.bottomMargin = unit(act, 8);
        body.addView(sPendingBanner, pendLp);


        scroll.setVerticalScrollBarEnabled(false);
        sTabContent = new LinearLayout(act);
        sTabContent.setOrientation(LinearLayout.VERTICAL);
        scroll.addView(sTabContent, new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));
        body.addView(scroll, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f));

        // Download-tab-only bottom progress & error area (pinned below ScrollView so list never shifts;
        // hidden on all other tabs).
        sOnlineProgressWrap = new LinearLayout(act);
        sOnlineProgressWrap.setOrientation(LinearLayout.VERTICAL);
        sOnlineProgressWrap.setPadding(unit(act, 10), unit(act, 7), unit(act, 10), unit(act, 7));
        sOnlineProgressWrap.setBackground(box(C_BG_ELEVATED, C_BORDER_SUBTLE, unit(act, 1), unit(act, 6)));
        sOnlineProgressWrap.setVisibility(View.GONE);
        LinearLayout progHead = new LinearLayout(act);
        progHead.setOrientation(LinearLayout.HORIZONTAL);
        sOnlineProgressLabel = new TextView(act);
        sOnlineProgressLabel.setTextSize(TypedValue.COMPLEX_UNIT_PX, menuDensity(act) * 12.5f);
        sOnlineProgressLabel.setTextColor(C_TEXT_PRIMARY);
        sOnlineProgressLabel.setSingleLine(true);
        progHead.addView(sOnlineProgressLabel, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
        sOnlineProgressPct = new TextView(act);
        sOnlineProgressPct.setTextSize(TypedValue.COMPLEX_UNIT_PX, menuDensity(act) * 12f);
        sOnlineProgressPct.setTypeface(Typeface.MONOSPACE);
        sOnlineProgressPct.setTextColor(C_TEXT_SECONDARY);
        progHead.addView(sOnlineProgressPct);
        sOnlineProgressWrap.addView(progHead);

        sOnlineProgressBar = new TaskProgressBar(act);
        LinearLayout.LayoutParams pbLp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, unit(act, 4));
        pbLp.topMargin = unit(act, 6);
        sOnlineProgressWrap.addView(sOnlineProgressBar, pbLp);

        LinearLayout.LayoutParams pwLp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        pwLp.topMargin = unit(act, 8);
        body.addView(sOnlineProgressWrap, pwLp);

        sOnlineErrorText = new TextView(act);
        sOnlineErrorText.setTextSize(TypedValue.COMPLEX_UNIT_PX, menuDensity(act) * 12.5f);
        sOnlineErrorText.setTextColor(C_RED);
        sOnlineErrorText.setVisibility(View.GONE);
        LinearLayout.LayoutParams errLp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        errLp.topMargin = unit(act, 6);
        body.addView(sOnlineErrorText, errLp);

        sPanelRoot = backdrop;
        sPanelParams = VerSpanMenuWindowPolicy.create(act);
        sSettingsBound = false;
        sLastRenderedSignature = "";
    }

    private static void retranslateInPlace() {
        if (sPillAction != null) sPillAction.setText(tr("action.manage"));
        if (sNavigation != null) sNavigation.retranslate();
        if (sUndoBtn != null) sUndoBtn.setText(tr("action.undo"));
        sSettingsBound = false;
        sLastRenderedSignature = "";
    }

    private static void refreshStateFromNative(boolean force) {
        try {
            String raw = VerSpanNativeBridge.nativeQuery();
            JSONObject st = raw == null || raw.isEmpty() ? null : new JSONObject(raw);
            if (st == null || !st.has("installed")) {
                updatePill(null);
                return;
            }
            sLastState = st;
            JSONObject settings = st.optJSONObject("settings");
            String language = settings == null ? "auto" : settings.optString("language", "auto");
            boolean langChanged = !language.equals(VerSpanText.preference);
            if (langChanged) {
                VerSpanText.preference = language;
                VerSpanText.refresh();
                retranslateInPlace();
            }
            updatePill(st);
            if (sPanelOpen && sPanelAttached && sActivity != null) {
                if (force || langChanged) sLastRenderedSignature = "";
                renderPanel(sActivity, st);
            }
        } catch (Throwable t) {
            if (t instanceof org.json.JSONException) updatePill(null);
            Log.w(TAG, "refreshStateFromNative: " + t.getMessage());
        }
    }

    private static boolean showUpdate(JSONObject st) {
        return st.optJSONObject("installed") != null && st.optJSONObject("pending") == null
                && st.optBoolean("update_available") && !st.optString("latest_version").isEmpty();
    }

    private static void updatePill(JSONObject st) {
        if (sPillDot == null || sPillStatus == null || sActivity == null) return;
        JSONObject installed = st == null ? null : st.optJSONObject("installed");
        int color;
        String label;
        if (st == null) {
            color = C_RED;
            label = tr("pill.statusFailed");
        } else if (st.optJSONObject("pending") != null) {
            color = C_AMBER;
            label = tr("pending.restart");
        } else if (installed == null) {
            color = C_TEXT_SECONDARY;
            label = tr("local.absent");
        } else if (showUpdate(st)) {
            color = C_UPDATE;
            label = tr("pill.updateAvailable");
        } else {
            color = C_GREEN;
            label = "v" + installed.optString("version");
        }
        sPillDot.setBackground(box(color, 0, 0, dp(sActivity, 4)));
        sPillStatus.setText(" " + label);
    }

    private static void renderPanel(Activity act, JSONObject st) {
        if (act == null || st == null || sTabContent == null) return;

        String mcVer = st.optString("mc_version", "?");
        int clientProto = st.optInt("client_protocol", 0);
        sNavigation.setVersion(mcVer, clientProto);

        JSONObject pend = st.optJSONObject("pending");
        sNavigation.setDownloadBadge(showUpdate(st));
        if (pend != null) {
            String action = pend.optString("action", "");
            String ver = pend.optString("version", "");
            sPendingText.setText("delete".equals(action)
                    ? tr("pending.delete")
                    : VerSpanText.format("pending.install", ver));
            sPendingBanner.setVisibility(View.VISIBLE);
        } else {
            sPendingBanner.setVisibility(View.GONE);
        }

        JSONObject task = st.optJSONObject("task");
        boolean busy = task != null && task.optBoolean("busy", false);
        sTaskBusy = busy;
        updateOnlineFeedback(task);
        if (sActiveTab == 2 && sSettingsBound) return;

        String sig = sActiveTab + "|" + st.optString("installed") + "|" + st.optString("releases")
                + "|" + st.optString("pending") + "|" + busy;
        if (sig.equals(sLastRenderedSignature)) return;
        sLastRenderedSignature = sig;

        sTabContent.removeAllViews();
        if (sActiveTab == 0) buildInstalledTab(act, st, busy);
        else if (sActiveTab == 1) buildOnlineTab(act, st, busy);
        else if (sActiveTab == 2) buildSettingsTab(act, st);
        else VerSpanLanguagePage.bind(act, sTabContent, sNavigation, code -> {
            String patch = "{\"language\":" + JSONObject.quote(code) + "}";
            VerSpanNativeBridge.nativeCommand("set_settings", patch);
            refreshStateFromNative(true);
        });
    }

    private static void buildInstalledTab(Activity act, JSONObject st, boolean busy) {
        JSONObject inst = st.optJSONObject("installed");
        int clientProto = st.optInt("client_protocol", 0);

        LinearLayout card = new LinearLayout(act);
        card.setOrientation(LinearLayout.VERTICAL);
        card.setPadding(unit(act, 12), unit(act, 10), unit(act, 12), unit(act, 10));
        card.setBackground(box(C_BG_ELEVATED, C_BORDER_SUBTLE, unit(act, 1), unit(act, 8)));
        TextView title = new TextView(act);
        title.setTextSize(TypedValue.COMPLEX_UNIT_PX, menuDensity(act) * 14);
        title.setTextColor(C_TEXT_PRIMARY);
        card.addView(title);
        if (inst != null && !inst.optString("version").isEmpty()) {
            SpannableStringBuilder version = new SpannableStringBuilder(
                    tr("local.version") + ": " + inst.optString("version") + "  ");
            version.append(tr("local.loaded"), new ForegroundColorSpan(C_GREEN), Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
            title.setText(version);

            TextView meta = new TextView(act);
            meta.setTextSize(TypedValue.COMPLEX_UNIT_PX, menuDensity(act) * 13);
            meta.setTextColor(C_TEXT_SECONDARY);
            meta.setPadding(0, unit(act, 5), 0, unit(act, 6));
            double mb = inst.optLong("size", 0) / (1024.0 * 1024.0);
            meta.setText(String.format(Locale.US, "%s: %s (%.1f MB)", tr("local.file"), inst.optString("filename"), mb));
            card.addView(meta);
            View line = new View(act);
            line.setBackgroundColor(C_BORDER);
            card.addView(line, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, unit(act, 1)));

            SpannableStringBuilder protocols = new SpannableStringBuilder();
            protocols.append(tr("local.support") + "\n", new ForegroundColorSpan(C_TEXT_SECONDARY), Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
            JSONArray items = inst.optJSONArray("protocols");
            for (int i = 0; items != null && i < items.length(); ++i) {
                JSONObject item = items.optJSONObject(i);
                if (item == null) continue;
                int id = item.optInt("protocol");
                boolean local = id == clientProto;
                String label = "[" + item.optString("name") + " (" + id + ")" + (local ? " " + tr("local.device") : "") + "]";
                if (i > 0) protocols.append("   ");
                protocols.append(label.replace(' ', '\u00a0').replace("-", "\u2011"),
                        new ForegroundColorSpan(local ? 0xFF42B8FF : C_TEXT_PRIMARY), Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
            }
            TextView list = new TextView(act);
            list.setTextSize(TypedValue.COMPLEX_UNIT_PX, menuDensity(act) * 14);
            list.setLineSpacing(unit(act, 6), 1f);
            list.setPadding(0, unit(act, 6), 0, 0);
            list.setText(protocols);
            card.addView(list);
        } else {
            title.setTextColor(C_AMBER);
            title.setText(tr("local.empty"));
        }
        sTabContent.addView(card);

        LinearLayout actions = new LinearLayout(act);
        actions.setOrientation(LinearLayout.HORIZONTAL);
        LinearLayout.LayoutParams actLp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        actLp.topMargin = unit(act, 8);

        TextView importBtn = makeActionButton(act, tr("action.import"));
        importBtn.setAlpha(busy ? 0.5f : 1.0f);
        importBtn.setEnabled(!busy);
        importBtn.setOnClickListener(v -> VerSpanPickerFragment.launch(act, (path, err) -> MAIN.post(() -> {
            if (err != null) {
                Log.w(TAG, err);
            } else if (path != null) {
                VerSpanNativeBridge.nativeCommand("import", path);
                try { new java.io.File(path).delete(); } catch (Throwable ignored) {}
                refreshStateFromNative(true);
            }
        })));
        actions.addView(importBtn);
        actions.addView(new View(act), new LinearLayout.LayoutParams(unit(act, 8), 1));

        TextView delBtn = makeActionButton(act, tr("action.delete"));
        boolean canDel = !busy && inst != null;
        delBtn.setAlpha(canDel ? 1.0f : 0.4f);
        delBtn.setEnabled(canDel);
        delBtn.setOnClickListener(v -> {
            VerSpanNativeBridge.nativeCommand("delete", "");
            refreshStateFromNative(true);
        });
        actions.addView(delBtn);

        sTabContent.addView(actions, actLp);
    }

    private static void buildOnlineTab(Activity act, JSONObject st, boolean busy) {
        String repo = st.optString("repo", "MarmieQi/endweave");
        JSONObject inst = st.optJSONObject("installed");
        String instVer = inst != null ? inst.optString("version", "") : "";

        LinearLayout top = new LinearLayout(act);
        top.setOrientation(LinearLayout.HORIZONTAL);
        top.setGravity(Gravity.CENTER_VERTICAL);
        TextView src = new TextView(act);
        src.setText(tr("download.source") + ": " + repo);
        src.setTextSize(TypedValue.COMPLEX_UNIT_PX, menuDensity(act) * 13);
        src.setTypeface(Typeface.MONOSPACE);
        src.setTextColor(C_TEXT_SECONDARY);
        top.addView(src, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));

        TextView refBtn = makeActionButton(act, tr("action.refresh"));
        refBtn.setEnabled(!busy);
        refBtn.setAlpha(busy ? 0.5f : 1.0f);
        refBtn.setOnClickListener(v -> {
            VerSpanNativeBridge.nativeCommand("refresh", "");
            refreshStateFromNative(true);
        });
        top.addView(refBtn);
        sTabContent.addView(top);

        JSONArray releases = st.optJSONArray("releases");
        if (releases == null || releases.length() == 0) {
            if (busy) return;
            TextView empty = new TextView(act);
            empty.setText(tr("download.empty"));
            empty.setTextSize(TypedValue.COMPLEX_UNIT_PX, menuDensity(act) * 14);
            empty.setTextColor(C_TEXT_SECONDARY);
            empty.setPadding(unit(act, 2), unit(act, 12), unit(act, 2), unit(act, 4));
            sTabContent.addView(empty);
            return;
        }

        for (int i = 0; i < releases.length(); i++) {
            JSONObject r = releases.optJSONObject(i);
            if (r == null) continue;
            final String ver = r.optString("version", "");
            String date = r.optString("published_at", "");
            double mb = r.optLong("size", 0) / (1024.0 * 1024.0);
            boolean isCurrent = !instVer.isEmpty() && instVer.equals(ver);
            boolean isLatest = r.optBoolean("latest", false);

            LinearLayout row = new LinearLayout(act);
            row.setOrientation(LinearLayout.HORIZONTAL);
            row.setGravity(Gravity.CENTER_VERTICAL);
            row.setPadding(unit(act, 10), unit(act, 8), unit(act, 10), unit(act, 8));
            row.setBackground(box(C_BG_ELEVATED, C_BORDER, unit(act, 1), unit(act, 7)));
            LinearLayout.LayoutParams rlp = new LinearLayout.LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
            rlp.topMargin = unit(act, 7);

            LinearLayout info = new LinearLayout(act);
            info.setOrientation(LinearLayout.VERTICAL);

            LinearLayout titleRow = new LinearLayout(act);
            titleRow.setOrientation(LinearLayout.HORIZONTAL);
            titleRow.setGravity(Gravity.CENTER_VERTICAL);
            TextView vText = new TextView(act);
            vText.setText("v" + ver);
            vText.setTextSize(TypedValue.COMPLEX_UNIT_PX, menuDensity(act) * 15);
            vText.setTypeface(Typeface.MONOSPACE, Typeface.BOLD);
            vText.setTextColor(C_TEXT_PRIMARY);
            titleRow.addView(vText);
            if (isLatest) {
                TextView lb = makeBadge(act, tr("download.latest"), C_BLUE_BG, C_ACCENT, C_BLUE_TEXT);
                LinearLayout.LayoutParams llp = new LinearLayout.LayoutParams(
                        ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
                llp.leftMargin = unit(act, 6);
                titleRow.addView(lb, llp);
            }
            if (isCurrent) {
                TextView cb = makeBadge(act, tr("download.installed"), C_GREEN_BG, C_GREEN_BORDER, C_GREEN);
                LinearLayout.LayoutParams clp = new LinearLayout.LayoutParams(
                        ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
                clp.leftMargin = unit(act, 6);
                titleRow.addView(cb, clp);
            }
            info.addView(titleRow);

            TextView sub = new TextView(act);
            sub.setText(String.format(Locale.US, "%s  ·  %.2f MB", date, mb));
            sub.setTextSize(TypedValue.COMPLEX_UNIT_PX, menuDensity(act) * 13);
            sub.setTextColor(C_TEXT_SECONDARY);
            sub.setPadding(0, unit(act, 2), 0, 0);
            info.addView(sub);
            row.addView(info, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));

            TextView dlBtn = isCurrent
                    ? makeActionButton(act, tr("action.reinstall"))
                    : makeActionButton(act, tr("nav.download"));
            dlBtn.setEnabled(!busy);
            dlBtn.setAlpha(busy ? 0.5f : 1.0f);
            dlBtn.setOnClickListener(v -> {
                VerSpanNativeBridge.nativeCommand("download", ver);
                refreshStateFromNative(true);
            });
            row.addView(dlBtn);
            sTabContent.addView(row, rlp);
        }
    }

    private static void buildSettingsTab(Activity act, JSONObject st) {
        JSONObject set = st.optJSONObject("settings");
        sValExternal = set == null || set.optBoolean("external_server", true);
        sValXbox = set == null || set.optBoolean("xbox_friend", true);
        sValRealms = set == null || set.optBoolean("realms", true);
        sValFallback = set != null ? Math.max(0, set.optInt("fallback_protocol", 0)) : 0;
        String mirror = set != null ? set.optString("mirror_prefix", "") : "";

        final View[] fallbackRow = { null };
        addToggleRow(act, tr("settings.external"), tr("settings.externalHint"), sValExternal, v -> {
            sValExternal = v;
            if (fallbackRow[0] != null) {
                fallbackRow[0].setEnabled(v);
                fallbackRow[0].setAlpha(v ? 1.0f : 0.45f);
            }
        });

        int clientProto = st.optInt("client_protocol", 0);
        JSONObject inst = st.optJSONObject("installed");
        JSONArray items = inst != null ? inst.optJSONArray("protocols") : null;
        java.util.List<String> fbLabels = new java.util.ArrayList<>();
        java.util.List<Integer> fbValues = new java.util.ArrayList<>();
        fbLabels.add(tr("settings.fallbackOff"));
        fbValues.add(0);
        int selectedIdx = 0;
        for (int i = 0; items != null && i < items.length(); ++i) {
            JSONObject item = items.optJSONObject(i);
            if (item == null) continue;
            int id = item.optInt("protocol", 0);
            if (id <= 0 || id == clientProto) continue;
            if (id == sValFallback) selectedIdx = fbValues.size();
            fbLabels.add(item.optString("name", String.valueOf(id)) + " (" + id + ")");
            fbValues.add(id);
        }
        fallbackRow[0] = VerSpanLanguagePage.addComboRow(
                act, sTabContent, sNavigation, tr("settings.fallback"), tr("settings.fallbackHint"),
                fbLabels, selectedIdx, sValExternal, 6, idx -> {
                    sValFallback = fbValues.get(idx);
                    saveSettings();
                });

        addToggleRow(act, tr("settings.friends"), tr("settings.friendHint"), sValXbox, v -> sValXbox = v);
        addToggleRow(act, tr("settings.realms"), tr("settings.realmHint"), sValRealms, v -> sValRealms = v);

        JSONArray presets = st.optJSONArray("mirror_presets");
        java.util.List<String> hosts = new java.util.ArrayList<>();
        for (int i = 0; presets != null && i < presets.length(); ++i) {
            hosts.add(presets.optString(i));
        }
        sMirrorEnabled = set != null && set.optBoolean("mirror_enabled", false);
        sMirrorPreset = set != null ? set.optString("mirror_preset", "") : "";
        int selected = hosts.indexOf(sMirrorPreset);
        int custom = hosts.size();
        hosts.add(tr("settings.custom"));

        LinearLayout mirrorCard = new LinearLayout(act);
        mirrorCard.setOrientation(LinearLayout.VERTICAL);
        mirrorCard.setVisibility(sMirrorEnabled ? View.VISIBLE : View.GONE);
        addToggleRow(act, tr("settings.mirror"), tr("settings.mirrorHint"), sMirrorEnabled, enabled -> {
            sMirrorEnabled = enabled;
            mirrorCard.setVisibility(enabled ? View.VISIBLE : View.GONE);
        });

        LinearLayout inputRow = new LinearLayout(act);
        inputRow.setOrientation(LinearLayout.HORIZONTAL);
        inputRow.setGravity(Gravity.CENTER_VERTICAL);
        LinearLayout.LayoutParams irLp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        irLp.topMargin = unit(act, 5);

        sEditMirror = new EditText(act);
        sEditMirror.setSingleLine(true);
        sEditMirror.setText(mirror);
        sEditMirror.setHint(tr("settings.example") + ": https://gh-proxy.org/");
        sEditMirror.setHintTextColor(0xFF484F58);
        sEditMirror.setTextColor(C_TEXT_PRIMARY);
        sEditMirror.setBackground(box(C_BG_INPUT, C_BORDER, unit(act, 1), unit(act, 5)));
        sizeWidget(act, sEditMirror, 10);
        sEditMirror.setGravity(Gravity.START | Gravity.CENTER_VERTICAL);
        inputRow.addView(sEditMirror, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));

        TextView saveBtn = makeActionButton(act, tr("action.save"));
        saveBtn.setOnClickListener(v -> saveSettings());
        LinearLayout.LayoutParams slp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        slp.leftMargin = unit(act, 8);
        inputRow.addView(saveBtn, slp);
        VerSpanLanguagePage.addComboRow(act, mirrorCard, sNavigation, tr("settings.mirrorAddress"), null,
                hosts, selected < 0 ? custom : selected, true, 6, idx -> {
                    sMirrorPreset = idx == custom ? "" : hosts.get(idx);
                    inputRow.setVisibility(idx == custom ? View.VISIBLE : View.GONE);
                    saveSettings();
                });
        inputRow.setVisibility(selected < 0 ? View.VISIBLE : View.GONE);
        mirrorCard.addView(inputRow, irLp);

        sTabContent.addView(mirrorCard);
        sSettingsBound = true;
    }

    private interface BoolConsumer { void accept(boolean v); }

    private static void addToggleRow(Activity act, String title, String subtitle,
                                     boolean initial, BoolConsumer onChange) {
        LinearLayout row = new LinearLayout(act);
        row.setOrientation(LinearLayout.HORIZONTAL);
        row.setGravity(Gravity.CENTER_VERTICAL);
        row.setMinimumHeight(unit(act, 42));
        row.setPadding(unit(act, 14), unit(act, 7), unit(act, 14), unit(act, 7));
        row.setBackground(pressBox(0xFF151515, C_BUTTON, 0xFF252525, unit(act, 1), unit(act, 6)));
        LinearLayout.LayoutParams rlp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        rlp.topMargin = unit(act, 6);

        LinearLayout texts = new LinearLayout(act);
        texts.setOrientation(LinearLayout.VERTICAL);
        TextView tv = new TextView(act);
        tv.setText(title);
        tv.setTextSize(TypedValue.COMPLEX_UNIT_PX, menuDensity(act) * 14);
        tv.setTextColor(C_TEXT_PRIMARY);
        texts.addView(tv);

        TextView sub = new TextView(act);
        sub.setText(subtitle);
        sub.setTextSize(TypedValue.COMPLEX_UNIT_PX, menuDensity(act) * 15);
        sub.setTextColor(C_TEXT_SECONDARY);
        texts.addView(sub);
        row.addView(texts, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));

        VerSpanCheckBox check = new VerSpanCheckBox(act);
        check.setContentDescription(title);
        check.setChecked(initial);
        check.setOnCheckedChangeListener((button, checked) -> {
            onChange.accept(checked);
            saveSettings();
        });
        row.setOnClickListener(v -> check.toggle());
        int size = unit(act, 19);
        LinearLayout.LayoutParams checkLp = new LinearLayout.LayoutParams(size, size);
        checkLp.leftMargin = unit(act, 12);
        row.addView(check, checkLp);
        sTabContent.addView(row, rlp);
    }

    private static void saveSettings() {
        try {
            JSONObject obj = new JSONObject();
            obj.put("external_server", sValExternal);
            obj.put("xbox_friend", sValXbox);
            obj.put("realms", sValRealms);
            obj.put("fallback_protocol", sValFallback);
            obj.put("mirror_enabled", sMirrorEnabled);
            obj.put("mirror_preset", sMirrorPreset);
            obj.put("mirror_prefix", sEditMirror != null ? sEditMirror.getText().toString().trim() : "");
            VerSpanNativeBridge.nativeCommand("set_settings", obj.toString());
        } catch (Throwable ignored) {}
    }

    private static void attachPill() {
        if (sPillAttached || sPillView == null || sWm == null) return;
        try {
            sWm.addView(sPillView, sPillParams);
            sPillAttached = true;
        } catch (Throwable t) {
            Log.w(TAG, "attachPill failed: " + t.getMessage());
        }
    }

    private static void detachPill() {
        if (!sPillAttached || sPillView == null || sWm == null) return;
        try { sWm.removeViewImmediate(sPillView); } catch (Throwable ignored) {}
        sPillAttached = false;
    }

    private static void attachPanel() {
        if (sPanelAttached || sActivity == null || sWm == null) return;
        if (sPanelRoot == null) buildPanel(sActivity);
        try {
            sWm.addView(sPanelRoot, sPanelParams);
            sPanelAttached = true;
            sPillView.setVisibility(View.INVISIBLE);
        } catch (Throwable t) {
            Log.w(TAG, "attachPanel failed: " + t.getMessage());
        }
    }

    private static void detachPanel() {
        if (!sPanelAttached || sPanelRoot == null || sWm == null) return;
        FrameLayout panel = (FrameLayout) sPanelRoot;
        if (panel.getChildCount() > 1) panel.removeViewAt(1);
        try { sWm.removeViewImmediate(sPanelRoot); } catch (Throwable ignored) {}
        sPanelAttached = false;
        sPillView.setVisibility(View.VISIBLE);
    }

    private static String translateTaskMessage(JSONObject task) {
        if (task == null) return tr("status.ready");
        String key = task.optString("message", "status.ready");
        String ver = task.optString("version", "");
        String text = tr(key);
        if (text == null || text.isEmpty()) text = key;
        if (!ver.isEmpty()) text = text.replace("{version}", ver);
        return text;
    }

    private static void updateOnlineFeedback(JSONObject task) {
        if (sOnlineProgressWrap == null || sOnlineErrorText == null) return;
        if (sActiveTab != 1) {
            sOnlineProgressWrap.setVisibility(View.GONE);
            sOnlineProgressBar.update(false, 0f);
            sOnlineErrorText.setVisibility(View.GONE);
            return;
        }
        boolean busy = task != null && task.optBoolean("busy", false);
        double progress = task != null ? task.optDouble("progress", 0.0) : 0.0;
        String key = task != null ? task.optString("message", "") : "";
        String err = task != null ? task.optString("error", "") : "";
        String msg = translateTaskMessage(task);

        if (busy) {
            sOnlineProgressWrap.setVisibility(View.VISIBLE);
            sOnlineProgressLabel.setText(msg);
            boolean determinate = progress > 0.001;
            sOnlineProgressPct.setText(determinate ? (Math.round(Math.min(1.0, progress) * 100) + "%") : "");
            sOnlineProgressBar.update(true, determinate ? (float) Math.min(1.0, progress) : -1f);
            sOnlineErrorText.setVisibility(View.GONE);
        } else {
            sOnlineProgressWrap.setVisibility(View.GONE);
            sOnlineProgressBar.update(false, 0f);
            boolean isOnlineErr = !err.isEmpty() &&
                    (key.equals("error.refresh") || key.equals("error.download") || key.equals("error.version"));
            if (isOnlineErr) {
                sOnlineErrorText.setVisibility(View.VISIBLE);
                sOnlineErrorText.setText(msg + ": " + err);
            } else {
                sOnlineErrorText.setVisibility(View.GONE);
            }
        }
    }

    private static final class TaskProgressBar extends View {
        private final Paint trackPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final Paint fillPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
        private boolean active;
        private float progress = -1f; // <0 = indeterminate sweep

        TaskProgressBar(Activity act) {
            super(act);
            trackPaint.setColor(C_BUTTON);
            fillPaint.setColor(C_ACCENT);
        }

        void update(boolean busy, float value) {
            boolean changed = (active != busy) || (Math.abs(progress - value) > 0.002f);
            active = busy;
            progress = value;
            if (changed || (active && progress < 0f)) invalidate();
        }

        @Override protected void onDraw(Canvas canvas) {
            float w = getWidth(), h = getHeight(), r = h / 2f;
            if (w <= 0 || h <= 0) return;
            canvas.drawRoundRect(0, 0, w, h, r, r, trackPaint);
            if (!active) return;
            if (progress >= 0f) {
                float fillW = Math.max(h, w * Math.min(1f, progress));
                canvas.drawRoundRect(0, 0, fillW, h, r, r, fillPaint);
            } else {
                float segW = w * 0.34f;
                float cycle = (getDrawingTime() % 1100L) / 1100f;
                float left = (w + segW) * cycle - segW;
                float right = left + segW;
                canvas.drawRoundRect(Math.max(0, left), 0, Math.min(w, right), h, r, r, fillPaint);
                postInvalidateOnAnimation();
            }
        }
    }

    private static void detachAllViews() {
        detachPanel();
        detachPill();
        sPanelRoot = null;
        sNavigation = null;
        sTabContent = null;
        sPillView = null;
        sPillAction = null;
        sSettingsBound = false;
    }

    private static Application currentApplication() {
        try {
            Class<?> at = Class.forName("android.app.ActivityThread");
            Method m = at.getMethod("currentApplication");
            return (Application) m.invoke(null);
        } catch (Throwable t) {
            return null;
        }
    }

    private static Activity tryFindResumedActivity() {
        try {
            Class<?> at = Class.forName("android.app.ActivityThread");
            Method cur = at.getMethod("currentActivityThread");
            Object thread = cur.invoke(null);
            if (thread == null) return null;
            Field f = at.getDeclaredField("mActivities");
            f.setAccessible(true);
            Map<?, ?> activities = (Map<?, ?>) f.get(thread);
            if (activities == null) return null;
            Activity fallback = null;
            for (Object record : activities.values()) {
                Class<?> rc = record.getClass();
                Field af = rc.getDeclaredField("activity");
                af.setAccessible(true);
                Activity act = (Activity) af.get(record);
                if (act == null || act.isFinishing() || act.isDestroyed()) continue;
                Field pf = rc.getDeclaredField("paused");
                pf.setAccessible(true);
                if (!pf.getBoolean(record)) return act;
                fallback = act;
            }
            return fallback;
        } catch (Throwable t) {
            return null;
        }
    }

    @Override public void onActivityCreated(Activity a, Bundle b) {}
    @Override public void onActivityStarted(Activity a) {}
    @Override public void onActivityResumed(Activity a) { attachToActivity(a); }
    @Override public void onActivityPaused(Activity a) {}
    @Override public void onActivityStopped(Activity a) {}
    @Override public void onActivitySaveInstanceState(Activity a, Bundle b) {}
    @Override public void onActivityDestroyed(Activity a) {
        if (a == sActivity) {
            detachAllViews();
            sActivity = null;
            sWm = null;
        }
    }
}
