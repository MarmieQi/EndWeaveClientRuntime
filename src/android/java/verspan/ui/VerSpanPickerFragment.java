// SPDX-FileCopyrightText: 2026 MarmieQi
// SPDX-License-Identifier: Apache-2.0

package verspan.ui;

import static verspan.ui.VerSpanText.tr;

import android.app.Activity;
import android.app.Fragment;
import android.app.FragmentManager;
import android.content.Intent;
import android.database.Cursor;
import android.net.Uri;
import android.os.Bundle;
import android.provider.OpenableColumns;
import android.util.Log;

import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;

/**
 * Headless Fragment that launches Android's SAF file picker to import a local .whl
 * without needing external storage permissions, copies it to app cache, and hands
 * the path to Python PackageManager ("import").
 */
@SuppressWarnings("deprecation")
public final class VerSpanPickerFragment extends Fragment {
    private static final String TAG = "VerSpan";
    private static final String FRAG_TAG = "verspan_whl_picker";
    private static final int REQ_PICK = 0x5E77;

    public interface Callback {
        void onPicked(String stagedPath, String error);
    }

    private static Callback sCallback;

    public static void launch(Activity activity, Callback cb) {
        if (activity == null || activity.isFinishing()) return;
        sCallback = cb;
        FragmentManager fm = activity.getFragmentManager();
        Fragment existing = fm.findFragmentByTag(FRAG_TAG);
        VerSpanPickerFragment frag;
        if (existing instanceof VerSpanPickerFragment) {
            frag = (VerSpanPickerFragment) existing;
        } else {
            frag = new VerSpanPickerFragment();
            fm.beginTransaction().add(frag, FRAG_TAG).commitAllowingStateLoss();
            fm.executePendingTransactions();
        }
        frag.openPicker();
    }

    private void openPicker() {
        try {
            Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT);
            intent.addCategory(Intent.CATEGORY_OPENABLE);
            intent.setType("*/*");
            startActivityForResult(intent, REQ_PICK);
        } catch (Throwable t) {
            Log.e(TAG, "openPicker failed", t);
            deliver(null, tr("error.picker") + ": " + t.getMessage());
        }
    }

    @Override
    public void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        setRetainInstance(true);
    }

    @Override
    public void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (requestCode != REQ_PICK) return;
        if (resultCode != Activity.RESULT_OK || data == null || data.getData() == null) {
            deliver(null, null);
            return;
        }
        final Uri uri = data.getData();
        final Activity act = getActivity();
        if (act == null) {
            deliver(null, tr("error.activity"));
            return;
        }
        new Thread(() -> copyUriToCache(act, uri)).start();
    }

    private void copyUriToCache(Activity act, Uri uri) {
        try {
            String displayName = queryFileName(act, uri);
            if (displayName == null || displayName.isEmpty()) {
                displayName = "imported.whl";
            }
            if (!displayName.endsWith(".whl")) {
                deliver(null, tr("error.wheel"));
                return;
            }
            String cacheRoot = VerSpanNativeBridge.nativeGetCacheDir();
            File importDir = new File(cacheRoot, "imports");
            if (!importDir.exists()) importDir.mkdirs();
            File dst = new File(importDir, displayName);
            try (InputStream in = act.getContentResolver().openInputStream(uri);
                 FileOutputStream out = new FileOutputStream(dst)) {
                if (in == null) {
                    deliver(null, tr("error.read"));
                    return;
                }
                byte[] buf = new byte[32768];
                int n;
                while ((n = in.read(buf)) > 0) {
                    out.write(buf, 0, n);
                }
            }
            deliver(dst.getAbsolutePath(), null);
        } catch (Throwable t) {
            Log.e(TAG, "copyUriToCache failed", t);
            deliver(null, tr("error.copy") + ": " + t.getMessage());
        }
    }

    private static String queryFileName(Activity act, Uri uri) {
        Cursor c = null;
        try {
            c = act.getContentResolver().query(uri, null, null, null, null);
            if (c != null && c.moveToFirst()) {
                int idx = c.getColumnIndex(OpenableColumns.DISPLAY_NAME);
                if (idx >= 0) return c.getString(idx);
            }
        } catch (Throwable ignored) {
        } finally {
            if (c != null) c.close();
        }
        String last = uri.getLastPathSegment();
        if (last != null) {
            int slash = last.lastIndexOf('/');
            return slash >= 0 ? last.substring(slash + 1) : last;
        }
        return null;
    }

    private static void deliver(String path, String err) {
        Callback cb = sCallback;
        sCallback = null;
        if (cb != null) cb.onPicked(path, err);
    }
}
