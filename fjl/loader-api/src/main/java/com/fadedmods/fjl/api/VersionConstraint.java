package com.fadedmods.fjl.api;

/**
 * Supports:
 * <ul>
 *   <li>{@code 1.2.3} exact</li>
 *   <li>{@code >=1.2.0}</li>
 *   <li>{@code >1.0.0}</li>
 *   <li>{@code <=2.0.0}</li>
 *   <li>{@code <2.0.0}</li>
 *   <li>{@code ~1.2.0} (same major.minor, patch &gt;=)</li>
 *   <li>{@code ^1.2.0} (compatible within major)</li>
 *   <li>{@code *} any</li>
 * </ul>
 */
public final class VersionConstraint {

    private final String raw;
    private final Matcher matcher;

    private VersionConstraint(String raw, Matcher matcher) {
        this.raw = raw;
        this.matcher = matcher;
    }

    public static VersionConstraint parse(String text) {
        if (text == null || text.isBlank()) {
            throw new IllegalArgumentException("Empty version constraint");
        }
        String t = text.trim();
        if ("*".equals(t) || "any".equalsIgnoreCase(t)) {
            return new VersionConstraint(t, v -> true);
        }
        if (t.startsWith(">=")) {
            FJLVersion min = FJLVersion.parse(t.substring(2).trim());
            return new VersionConstraint(t, v -> v.compareTo(min) >= 0);
        }
        if (t.startsWith("<=")) {
            FJLVersion max = FJLVersion.parse(t.substring(2).trim());
            return new VersionConstraint(t, v -> v.compareTo(max) <= 0);
        }
        if (t.startsWith(">")) {
            FJLVersion min = FJLVersion.parse(t.substring(1).trim());
            return new VersionConstraint(t, v -> v.compareTo(min) > 0);
        }
        if (t.startsWith("<")) {
            FJLVersion max = FJLVersion.parse(t.substring(1).trim());
            return new VersionConstraint(t, v -> v.compareTo(max) < 0);
        }
        if (t.startsWith("~")) {
            FJLVersion base = FJLVersion.parse(t.substring(1).trim());
            return new VersionConstraint(t, v ->
                    v.getMajor() == base.getMajor()
                            && v.getMinor() == base.getMinor()
                            && v.compareTo(base) >= 0);
        }
        if (t.startsWith("^")) {
            FJLVersion base = FJLVersion.parse(t.substring(1).trim());
            return new VersionConstraint(t, v -> {
                if (v.compareTo(base) < 0) {
                    return false;
                }
                if (base.getMajor() > 0) {
                    return v.getMajor() == base.getMajor();
                }
                if (base.getMinor() > 0) {
                    return v.getMajor() == 0 && v.getMinor() == base.getMinor();
                }
                return v.getMajor() == 0 && v.getMinor() == 0 && v.getPatch() == base.getPatch();
            });
        }
        FJLVersion exact = FJLVersion.parse(t);
        return new VersionConstraint(t, v -> v.equals(exact));
    }

    public boolean matches(FJLVersion version) {
        return matcher.matches(version);
    }

    public String getRaw() {
        return raw;
    }

    @Override
    public String toString() {
        return raw;
    }

    @FunctionalInterface
    private interface Matcher {
        boolean matches(FJLVersion version);
    }
}
