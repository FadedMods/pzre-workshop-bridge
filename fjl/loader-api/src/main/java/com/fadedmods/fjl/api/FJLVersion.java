package com.fadedmods.fjl.api;

import java.util.Objects;

/**
 * Semantic-ish version: major.minor.patch with optional pre-release suffix.
 * Comparison ignores pre-release for ordering (pre-release is less than release).
 */
public final class FJLVersion implements Comparable<FJLVersion> {

    private final int major;
    private final int minor;
    private final int patch;
    private final String preRelease;
    private final String raw;

    public FJLVersion(int major, int minor, int patch) {
        this(major, minor, patch, null, major + "." + minor + "." + patch);
    }

    public FJLVersion(int major, int minor, int patch, String preRelease, String raw) {
        if (major < 0 || minor < 0 || patch < 0) {
            throw new IllegalArgumentException("Version components must be non-negative");
        }
        this.major = major;
        this.minor = minor;
        this.patch = patch;
        this.preRelease = preRelease;
        this.raw = raw == null ? toCanonical() : raw;
    }

    public static FJLVersion parse(String text) {
        if (text == null || text.isBlank()) {
            throw new IllegalArgumentException("Version text is blank");
        }
        String raw = text.trim();
        if (raw.startsWith("v") || raw.startsWith("V")) {
            raw = raw.substring(1);
        }
        String versionWithoutBuild = raw;
        int plus = raw.indexOf('+');
        if (plus >= 0) {
            String buildMetadata = raw.substring(plus + 1);
            if (!buildMetadata.matches("[0-9A-Za-z-]+(?:\\.[0-9A-Za-z-]+)*")) {
                throw new IllegalArgumentException("Invalid build metadata: " + text);
            }
            versionWithoutBuild = raw.substring(0, plus);
        }
        String core = versionWithoutBuild;
        String pre = null;
        int dash = versionWithoutBuild.indexOf('-');
        if (dash >= 0) {
            core = versionWithoutBuild.substring(0, dash);
            pre = versionWithoutBuild.substring(dash + 1);
            if (pre.isBlank() || !pre.matches("[0-9A-Za-z-]+(?:\\.[0-9A-Za-z-]+)*")) {
                throw new IllegalArgumentException("Invalid pre-release version: " + text);
            }
        }
        String[] parts = core.split("\\.");
        if (parts.length < 1 || parts.length > 3) {
            throw new IllegalArgumentException("Invalid version: " + text);
        }
        int major = Integer.parseInt(parts[0]);
        int minor = parts.length > 1 ? Integer.parseInt(parts[1]) : 0;
        int patch = parts.length > 2 ? Integer.parseInt(parts[2]) : 0;
        return new FJLVersion(major, minor, patch, pre, text.trim());
    }

    public int getMajor() {
        return major;
    }

    public int getMinor() {
        return minor;
    }

    public int getPatch() {
        return patch;
    }

    public String getPreRelease() {
        return preRelease;
    }

    public String getRaw() {
        return raw;
    }

    public boolean satisfies(String constraint) {
        return VersionConstraint.parse(constraint).matches(this);
    }

    @Override
    public int compareTo(FJLVersion o) {
        int c = Integer.compare(major, o.major);
        if (c != 0) {
            return c;
        }
        c = Integer.compare(minor, o.minor);
        if (c != 0) {
            return c;
        }
        c = Integer.compare(patch, o.patch);
        if (c != 0) {
            return c;
        }
        if (preRelease == null && o.preRelease == null) {
            return 0;
        }
        if (preRelease == null) {
            return 1;
        }
        if (o.preRelease == null) {
            return -1;
        }
        String[] left = preRelease.split("\\.");
        String[] right = o.preRelease.split("\\.");
        for (int i = 0; i < Math.min(left.length, right.length); i++) {
            String a = left[i];
            String b = right[i];
            boolean aNumeric = a.matches("[0-9]+");
            boolean bNumeric = b.matches("[0-9]+");
            if (aNumeric && bNumeric) {
                int identifierComparison = compareNumericIdentifiers(a, b);
                if (identifierComparison != 0) {
                    return identifierComparison;
                }
            } else if (aNumeric != bNumeric) {
                return aNumeric ? -1 : 1;
            } else {
                int identifierComparison = a.compareTo(b);
                if (identifierComparison != 0) {
                    return identifierComparison;
                }
            }
        }
        return Integer.compare(left.length, right.length);
    }

    @Override
    public boolean equals(Object o) {
        if (this == o) {
            return true;
        }
        if (!(o instanceof FJLVersion that)) {
            return false;
        }
        return major == that.major
                && minor == that.minor
                && patch == that.patch
                && Objects.equals(preRelease, that.preRelease);
    }

    @Override
    public int hashCode() {
        return Objects.hash(major, minor, patch, preRelease);
    }

    @Override
    public String toString() {
        return raw;
    }

    private String toCanonical() {
        if (preRelease == null) {
            return major + "." + minor + "." + patch;
        }
        return major + "." + minor + "." + patch + "-" + preRelease;
    }

    private static int compareNumericIdentifiers(String left, String right) {
        String normalizedLeft = left.replaceFirst("^0+(?!$)", "");
        String normalizedRight = right.replaceFirst("^0+(?!$)", "");
        int length = Integer.compare(normalizedLeft.length(), normalizedRight.length());
        return length != 0 ? length : normalizedLeft.compareTo(normalizedRight);
    }
}
