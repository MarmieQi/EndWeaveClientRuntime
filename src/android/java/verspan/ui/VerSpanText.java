// SPDX-FileCopyrightText: 2026 MarmieQi
// SPDX-License-Identifier: Apache-2.0

package verspan.ui;

import java.util.LinkedHashMap;
import java.util.ArrayList;
import java.util.List;
import java.util.Map;

final class VerSpanText {
    private static final Map<String, String> strings = new LinkedHashMap<>();

    static String preference = "auto";

    static boolean refresh() {
        String[] entries = VerSpanNativeBridge.nativeCatalog(preference);
        boolean changed = false;
        for (int i = 0; i < entries.length; i += 2) {
            String value = entries[i + 1];
            changed |= !value.equals(strings.put(entries[i], value));
        }
        return changed;
    }

    static List<String> languageKeys() {
        List<String> keys = new ArrayList<>();
        keys.add("language.auto");
        for (String key : strings.keySet()) {
            if (key.startsWith("language.") && !key.equals("language.auto")) keys.add(key);
        }
        return keys;
    }

    static String tr(String key) {
        return strings.get(key);
    }

    static String format(String key, String version) {
        return tr(key).replace("{version}", version);
    }
}
