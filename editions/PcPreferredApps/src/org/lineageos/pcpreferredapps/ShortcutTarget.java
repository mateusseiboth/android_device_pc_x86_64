package org.lineageos.pcpreferredapps;

import android.content.ComponentName;
import android.content.ContentResolver;
import android.content.Context;
import android.content.SharedPreferences;
import android.content.pm.PackageManager;
import android.provider.Settings;
import android.text.TextUtils;

/**
 * Gives back the accessibility shortcut's default (BackTalk on the microG edition) to the people whose shortcut
 * target Android stored as empty. Android writes the empty value at the first start when the default service of
 * that moment is not installed, and an empty value is never read as "use the default" again. Runs once per
 * person, and only when the default service is installed now.
 */
final class ShortcutTarget {
    private static final String PREFS = "shortcut_target";
    private static final String KEY_DONE = "default_restored";

    private ShortcutTarget() {}

    static void restoreDefaultIfEmpty(Context context) {
        final SharedPreferences prefs = context.getSharedPreferences(PREFS, Context.MODE_PRIVATE);
        if (prefs.getBoolean(KEY_DONE, false)) {
            return;
        }
        final ContentResolver resolver = context.getContentResolver();
        final String target = Settings.Secure.getString(resolver, Settings.Secure.ACCESSIBILITY_SHORTCUT_TARGET_SERVICE);
        if (!"".equals(target)) {
            prefs.edit().putBoolean(KEY_DONE, true).commit();
            return;
        }
        if (!isDefaultServiceInstalled(context)) {
            return;
        }
        // Null is the "never set" value: Android falls back to config_defaultAccessibilityService.
        Settings.Secure.putString(resolver, Settings.Secure.ACCESSIBILITY_SHORTCUT_TARGET_SERVICE, null);
        prefs.edit().putBoolean(KEY_DONE, true).commit();
    }

    private static boolean isDefaultServiceInstalled(Context context) {
        final int id = context.getResources().getIdentifier("config_defaultAccessibilityService", "string", "android");
        final String flat = id == 0 ? "" : context.getString(id);
        final ComponentName service = TextUtils.isEmpty(flat) ? null : ComponentName.unflattenFromString(flat);
        if (service == null) {
            return false;
        }
        try {
            context.getPackageManager().getServiceInfo(service, 0);
            return true;
        } catch (PackageManager.NameNotFoundException e) {
            return false;
        }
    }
}
