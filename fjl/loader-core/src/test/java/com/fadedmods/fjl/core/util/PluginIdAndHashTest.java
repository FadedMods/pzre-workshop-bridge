package com.fadedmods.fjl.core.util;

import org.junit.jupiter.api.Test;
import org.junit.jupiter.api.io.TempDir;

import java.nio.file.Files;
import java.nio.file.Path;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertFalse;
import static org.junit.jupiter.api.Assertions.assertThrows;
import static org.junit.jupiter.api.Assertions.assertTrue;

class PluginIdAndHashTest {

    @Test
    void pluginIds() {
        assertTrue(PluginIdValidator.isValid("faded.example.hello"));
        assertTrue(PluginIdValidator.isValid("a.b"));
        assertFalse(PluginIdValidator.isValid("Invalid"));
        assertFalse(PluginIdValidator.isValid("nounderscore"));
        assertFalse(PluginIdValidator.isValid("Upper.Case"));
        assertThrows(IllegalArgumentException.class, () -> PluginIdValidator.requireValid("bad"));
    }

    @Test
    void sha256(@TempDir Path dir) throws Exception {
        Path f = dir.resolve("t.bin");
        Files.writeString(f, "hello");
        String hash = HashUtil.sha256(f);
        assertEquals(64, hash.length());
        assertEquals(HashUtil.sha256("hello".getBytes(java.nio.charset.StandardCharsets.UTF_8)), hash);
    }
}
