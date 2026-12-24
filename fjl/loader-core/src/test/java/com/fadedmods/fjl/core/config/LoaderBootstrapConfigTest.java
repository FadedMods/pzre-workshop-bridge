package com.fadedmods.fjl.core.config;

import org.junit.jupiter.api.Test;
import org.junit.jupiter.api.parallel.ResourceLock;
import org.junit.jupiter.api.parallel.Resources;
import com.fadedmods.fjl.api.LoaderConstants;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertNull;
import static org.junit.jupiter.api.Assertions.assertTrue;
import static org.junit.jupiter.api.Assertions.assertFalse;

class LoaderBootstrapConfigTest {

    @Test
    @ResourceLock(Resources.SYSTEM_PROPERTIES)
    void guardDefaultsOnAndOnlyExplicitFalseDisablesIt() {
        String key = LoaderConstants.PROP_STALE_PAYLOAD_GUARD;
        String previous = System.getProperty(key);
        try {
            System.setProperty(key, "true");
            assertTrue(LoaderBootstrapConfig.resolve(null).isStalePayloadGuard());
            System.setProperty(key, "false");
            assertFalse(LoaderBootstrapConfig.resolve(null).isStalePayloadGuard());
            System.setProperty(key, "typo");
            assertTrue(LoaderBootstrapConfig.resolve("stalePayloadGuard=false").isStalePayloadGuard());
            System.clearProperty(key);
            // Environment takes precedence over agent arguments when explicitly configured.
            if (System.getenv(LoaderConstants.ENV_STALE_PAYLOAD_GUARD) == null) {
                assertTrue(LoaderBootstrapConfig.resolve(null).isStalePayloadGuard());
                assertFalse(LoaderBootstrapConfig.resolve("stalePayloadGuard=false").isStalePayloadGuard());
            }
        } finally {
            if (previous == null) System.clearProperty(key);
            else System.setProperty(key, previous);
        }
    }

    @Test
    void parsesEqualsAndSpaceSeparatedCachedirArguments() {
        assertEquals("/home/container/.cache", LoaderBootstrapConfig.commandLineCachedir(
                new String[]{"zombie.network.GameServer", "-cachedir=/home/container/.cache"}));
        assertEquals("/srv/pz data", LoaderBootstrapConfig.commandLineCachedir(
                new String[]{"zombie.network.GameServer", "-cachedir", "/srv/pz data", "-servername", "main"}));
    }

    @Test
    void parsesCachedirFromJvmCommandStringFallback() {
        assertEquals("/home/container/.cache", LoaderBootstrapConfig.commandLineCachedir(
                "zombie.network.GameServer -cachedir /home/container/.cache -servername main"));
        assertEquals("/srv/pz data", LoaderBootstrapConfig.commandLineCachedir(
                "zombie.network.GameServer -cachedir=\"/srv/pz data\" -servername main"));
        assertEquals("/srv/single quoted", LoaderBootstrapConfig.commandLineCachedir(
                "zombie.network.GameServer -cachedir '/srv/single quoted'"));
        assertNull(LoaderBootstrapConfig.commandLineCachedir("zombie.network.GameServer -servername main"));
    }
}
