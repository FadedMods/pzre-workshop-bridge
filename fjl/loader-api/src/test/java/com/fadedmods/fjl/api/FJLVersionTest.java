package com.fadedmods.fjl.api;

import org.junit.jupiter.api.Test;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertFalse;
import static org.junit.jupiter.api.Assertions.assertThrows;
import static org.junit.jupiter.api.Assertions.assertTrue;

class FJLVersionTest {

    @Test
    void parseAndCompare() {
        FJLVersion a = FJLVersion.parse("1.2.3");
        FJLVersion b = FJLVersion.parse("1.2.4");
        FJLVersion c = FJLVersion.parse("2.0.0");
        assertTrue(a.compareTo(b) < 0);
        assertTrue(b.compareTo(c) < 0);
        assertEquals(0, a.compareTo(FJLVersion.parse("1.2.3")));
    }

    @Test
    void constraints() {
        FJLVersion v = FJLVersion.parse("0.1.0");
        assertTrue(v.satisfies(">=0.1.0"));
        assertTrue(v.satisfies("^0.1.0"));
        assertTrue(v.satisfies("~0.1.0"));
        assertTrue(v.satisfies("*"));
        assertFalse(v.satisfies(">=1.0.0"));
        assertTrue(v.satisfies("0.1.0"));
        assertTrue(FJLVersion.parse("0.1.9").satisfies("^0.1.0"));
        assertFalse(FJLVersion.parse("0.2.0").satisfies("^0.1.0"));
        assertFalse(FJLVersion.parse("0.0.4").satisfies("^0.0.3"));
    }

    @Test
    void invalidVersion() {
        assertThrows(IllegalArgumentException.class, () -> FJLVersion.parse(""));
        assertThrows(NumberFormatException.class, () -> FJLVersion.parse("not.a.version"));
        assertThrows(IllegalArgumentException.class, () -> FJLVersion.parse("1.0.0-"));
    }

    @Test
    void semanticPreReleaseOrdering() {
        assertTrue(FJLVersion.parse("1.0.0-alpha.2").compareTo(FJLVersion.parse("1.0.0-alpha.10")) < 0);
        assertTrue(FJLVersion.parse("1.0.0-alpha").compareTo(FJLVersion.parse("1.0.0")) < 0);
        assertEquals(FJLVersion.parse("1.0.0+build.1"), FJLVersion.parse("1.0.0+build.2"));
    }

    @Test
    void unknownEnvironmentOnlyAllowsBothPlugins() {
        assertTrue(FJLEnvironment.UNKNOWN.allows(PluginEnvironment.BOTH));
        assertFalse(FJLEnvironment.UNKNOWN.allows(PluginEnvironment.CLIENT));
        assertFalse(FJLEnvironment.UNKNOWN.allows(PluginEnvironment.SERVER));
    }

    @Test
    void gameBuildMatch() {
        FJLGameBuild b = new FJLGameBuild("42.20.0", "abc", "42.20.0 abc");
        assertTrue(b.matches("42.20.*"));
        assertTrue(b.matches("42.20.0"));
        assertFalse(b.matches("41.*"));
        assertEquals(FJLGameBuild.unknown(), FJLGameBuild.parse("../../42.20"));
        assertFalse(b.matches("42.20.[0-9]+"));
    }
}
