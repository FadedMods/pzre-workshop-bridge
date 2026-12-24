package com.fadedmods.fjl.api;

import java.util.Objects;
import java.util.regex.Pattern;

/**
 * Detected or configured Project Zomboid build identity.
 */
public final class FJLGameBuild {

    private static final Pattern VERSION_TOKEN =
            Pattern.compile("([0-9]+(?:\\.[0-9]+){1,2})(?:[A-Za-z_+-][A-Za-z0-9_+.-]*)?");

    private final String version;
    private final String revision;
    private final String raw;

    public FJLGameBuild(String version, String revision, String raw) {
        this.version = Objects.requireNonNull(version, "version");
        this.revision = revision == null ? "" : revision;
        this.raw = raw == null ? version : raw;
    }

    public static FJLGameBuild unknown() {
        return new FJLGameBuild("0.0.0", "", "unknown");
    }

    public static FJLGameBuild parse(String text) {
        if (text == null || text.isBlank()) {
            return unknown();
        }
        String raw = text.trim();
        String[] tokens = raw.split("\\s+");
        var version = VERSION_TOKEN.matcher(tokens[0]);
        if (!version.matches()) {
            return unknown();
        }
        String revision = tokens.length > 1 ? tokens[1] : "";
        return new FJLGameBuild(version.group(1), revision, raw);
    }

    public String getVersion() {
        return version;
    }

    public String getRevision() {
        return revision;
    }

    public String getRaw() {
        return raw;
    }

    /**
     * Matches patterns such as {@code 42.20.*}, {@code 42.20.0}, {@code 42.*}.
     */
    public boolean matches(String pattern) {
        if (pattern == null || pattern.isBlank()) {
            return false;
        }
        String p = pattern.trim();
        if ("*".equals(p)) {
            return true;
        }
        StringBuilder regex = new StringBuilder("^");
        int start = 0;
        for (int i = 0; i < p.length(); i++) {
            if (p.charAt(i) == '*') {
                regex.append(Pattern.quote(p.substring(start, i))).append(".*");
                start = i + 1;
            }
        }
        regex.append(Pattern.quote(p.substring(start))).append('$');
        return version.matches(regex.toString());
    }

    @Override
    public String toString() {
        return raw;
    }

    @Override
    public boolean equals(Object o) {
        if (this == o) {
            return true;
        }
        if (!(o instanceof FJLGameBuild that)) {
            return false;
        }
        return version.equals(that.version) && revision.equals(that.revision);
    }

    @Override
    public int hashCode() {
        return Objects.hash(version, revision);
    }
}
