package com.fadedmods.fjl.core.compat;

import java.io.IOException;
import java.nio.file.FileVisitor;
import java.nio.file.Files;
import java.nio.file.Path;

/** Missing animation collections in a mod are empty collections, not corrupt game assets. */
public final class OptionalAnimationDirectories {
    private OptionalAnimationDirectories() { }

    public static Path walkFileTree(Path start, FileVisitor<? super Path> visitor) throws IOException {
        if (isOptionalModDirectory(start) && Files.notExists(start)) {
            // Windows mod payloads commonly use lowercase animsets. Resolve
            // that spelling on Linux without changing any mod or saved world.
            Path lower = start.resolveSibling(start.getFileName().toString().toLowerCase(java.util.Locale.ROOT));
            if (!lower.equals(start) && Files.isDirectory(lower)) {
                return Files.walkFileTree(lower, visitor);
            }
            return start;
        }
        return Files.walkFileTree(start, visitor);
    }

    static boolean isOptionalModDirectory(Path start) {
        if (start == null || start.getFileName() == null) return false;
        String name = start.getFileName().toString();
        if (!"AnimSets".equals(name) && !"animsets".equals(name) && !"actiongroups".equals(name)) return false;
        Path media = start.getParent();
        Path build = media == null ? null : media.getParent();
        return media != null && "media".equals(media.getFileName().toString())
                && build != null && build.getFileName() != null
                && ("common".equals(build.getFileName().toString())
                || build.getFileName().toString().matches("42(?:\\.\\d+)?"));
    }
}
