package com.fadedmods.fjl.core.util;

import java.util.regex.Pattern;

/**
 * Strict lowercase namespace plugin IDs: {@code author.mod} segments of [a-z0-9_]+
 * with at least one dot.
 */
public final class PluginIdValidator {

    private static final Pattern ID = Pattern.compile("^[a-z0-9_]+(\\.[a-z0-9_]+)+$");

    private PluginIdValidator() {
    }

    public static boolean isValid(String id) {
        return id != null && ID.matcher(id).matches();
    }

    public static void requireValid(String id) {
        if (!isValid(id)) {
            throw new IllegalArgumentException(
                    "Invalid plugin id '" + id + "'. Expected lowercase namespace like 'faded.example'");
        }
    }
}
