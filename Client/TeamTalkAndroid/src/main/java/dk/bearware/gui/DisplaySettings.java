/*
 * Copyright (c) 2005-2026, BearWare.dk
 *
 * Contact Information:
 *
 * Bjoern D. Rasmussen
 * Kirketoften 5
 * DK-8260 Viby J
 * Denmark
 * Email: contact@bearware.dk
 * Phone: +45 20 20 54 59
 * Web: http://www.bearware.dk
 *
 * This source code is part of the TeamTalk SDK owned by
 * BearWare.dk. Use of this file, or its compiled unit, requires a
 * TeamTalk SDK License Key issued by BearWare.dk.
 *
 * The TeamTalk SDK License Agreement along with its Terms and
 * Conditions are outlined in the file License.txt included with the
 * TeamTalk SDK distribution.
 *
 */

package dk.bearware.gui;

import android.content.Context;
import android.content.SharedPreferences;
import android.preference.ListPreference;
import android.preference.PreferenceManager;

import androidx.appcompat.app.AppCompatDelegate;
import androidx.core.os.LocaleListCompat;

import java.util.Locale;

import dk.bearware.data.Preferences;

/**
 * Light/dark theme and app language chosen in the general preferences.
 */
public class DisplaySettings {

    public static final String THEME_SYSTEM = "system";
    public static final String THEME_LIGHT = "light";
    public static final String THEME_DARK = "dark";

    // Languages which have a translation in res/values-*. Empty means the system language.
    static final String[] LANGUAGE_TAGS = {
        "", "en", "ar", "az", "da", "de", "es", "fa", "fr", "hr", "in", "it",
        "ko", "mk", "nl", "pl", "pt", "ru", "sr", "tr", "uk", "vi", "zh"
    };

    /** Apply the stored theme and language. Call before an activity is created. */
    public static void apply(Context context) {
        SharedPreferences prefs = PreferenceManager.getDefaultSharedPreferences(context);
        applyTheme(prefs.getString(Preferences.PREF_DISPLAY_THEME, THEME_SYSTEM));
        applyLanguage(prefs.getString(Preferences.PREF_DISPLAY_LANGUAGE, ""));
    }

    public static void applyTheme(String theme) {
        int mode;
        if (THEME_LIGHT.equals(theme))
            mode = AppCompatDelegate.MODE_NIGHT_NO;
        else if (THEME_DARK.equals(theme))
            mode = AppCompatDelegate.MODE_NIGHT_YES;
        else
            mode = AppCompatDelegate.MODE_NIGHT_FOLLOW_SYSTEM;
        if (AppCompatDelegate.getDefaultNightMode() != mode)
            AppCompatDelegate.setDefaultNightMode(mode);
    }

    public static void applyLanguage(String tag) {
        LocaleListCompat wanted = (tag == null || tag.isEmpty())
                ? LocaleListCompat.getEmptyLocaleList()
                : LocaleListCompat.forLanguageTags(tag);
        if (!wanted.toLanguageTags().equals(AppCompatDelegate.getApplicationLocales().toLanguageTags()))
            AppCompatDelegate.setApplicationLocales(wanted);
    }

    /** Fill the language list with each language's name written in that language. */
    public static void setupLanguagePreference(ListPreference pref, String systemDefault) {
        CharSequence[] entries = new CharSequence[LANGUAGE_TAGS.length];
        for (int i = 0; i < LANGUAGE_TAGS.length; i++) {
            if (LANGUAGE_TAGS[i].isEmpty()) {
                entries[i] = systemDefault;
            }
            else {
                Locale locale = Locale.forLanguageTag(LANGUAGE_TAGS[i]);
                String name = locale.getDisplayLanguage(locale);
                entries[i] = name.isEmpty() ? LANGUAGE_TAGS[i]
                        : name.substring(0, 1).toUpperCase(locale) + name.substring(1);
            }
        }
        pref.setEntries(entries);
        pref.setEntryValues(LANGUAGE_TAGS);
    }
}
