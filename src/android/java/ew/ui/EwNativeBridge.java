// SPDX-FileCopyrightText: 2026 MarmieQi
// SPDX-License-Identifier: Apache-2.0

package ew.ui;

/**
 * Pure JNI contract between Android Java UI shell and C++/Python PackageManager.
 * All methods are registered via RegisterNatives by AndroidUiBridge.cpp.
 */
public final class EwNativeBridge {
    private EwNativeBridge() {}

    public static native String[] nativeCatalog(String preference);
    public static native String nativeQuery();
    public static native boolean nativeCommand(String cmd, String arg);
    public static native String nativeGetCacheDir();

}
