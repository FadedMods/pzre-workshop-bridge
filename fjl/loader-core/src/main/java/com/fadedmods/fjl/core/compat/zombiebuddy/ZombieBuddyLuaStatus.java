package com.fadedmods.fjl.core.compat.zombiebuddy;

import com.fadedmods.fjl.api.PluginState;
import com.fadedmods.fjl.core.LoaderEngine;
import com.fadedmods.fjl.core.enabled.EnabledModResolver;
import java.lang.reflect.Method;
import java.util.LinkedHashMap;
import java.util.Map;
import java.util.Set;
import java.util.concurrent.ConcurrentHashMap;
import com.fadedmods.fjl.core.discovery.DiscoveredPlugin;

/** Real Kahlua tables, created lazily so provider admission never links the game runtime. */
public final class ZombieBuddyLuaStatus {
    private static final Map<DiscoveredPlugin, Set<String>> OWNERS = new ConcurrentHashMap<>();
    private ZombieBuddyLuaStatus() {}

    public static Object activeMods() {
        Object table = newTable();
        statuses().forEach((id, status) -> { if (status.loaded()) put(table, id, true); });
        return table;
    }

    public static Object modStatus(String modId) {
        String owner = ZombieBuddyRuntime.normalizeModId(modId);
        ZombieBuddyRuntime.ModStatus status = statuses().get(owner);
        if (status == null) return null;
        Object table = newTable();
        put(table, "loaded", status.loaded());
        put(table, "reason", status.reason());
        put(table, "persisted", false);
        put(table, "modId", owner);
        put(table, "provider", "Faded's Java Loader");
        return table;
    }

    private static Map<String, ZombieBuddyRuntime.ModStatus> statuses() {
        Map<String, ZombieBuddyRuntime.ModStatus> result = new LinkedHashMap<>(ZombieBuddyRuntime.getModStatuses());
        LoaderEngine engine = LoaderEngine.getInstance();
        if (engine == null || engine.getPluginManager() == null) return result;
        for (var container : engine.getPluginManager().getInternalAll()) {
            if (container.getDiscovered().isZombieBuddy()) continue;
            PluginState state = container.getState();
            boolean loaded = container.isEnabled() && (state == PluginState.LOADED
                    || state == PluginState.ENABLED || state == PluginState.GAME_READY);
            String reason = loaded ? "" : container.getSkipReason();
            if (reason == null || reason.isBlank()) reason = "Not active in this JVM; select the mod and fully restart PZ";
            var status = new ZombieBuddyRuntime.ModStatus(loaded, loaded ? "" : reason);
            for (String id : OWNERS.computeIfAbsent(container.getDiscovered(),
                    plugin -> EnabledModResolver.resolveOwningModIds(plugin.getEquivalentJarPaths()))) {
                result.merge(ZombieBuddyRuntime.normalizeModId(id), status, (left, right) -> !left.loaded() ? left : right);
            }
        }
        return result;
    }

    private static Object newTable() {
        try {
            Class<?> manager = Class.forName("zombie.Lua.LuaManager", false, ClassLoader.getSystemClassLoader());
            Object platform = manager.getField("platform").get(null);
            return platform.getClass().getMethod("newTable").invoke(platform);
        } catch (ReflectiveOperationException failure) {
            throw new IllegalStateException("Cannot create FJL Java mod status table", failure);
        }
    }

    private static void put(Object table, String key, Object value) {
        try {
            Method rawset = table.getClass().getMethod("rawset", Object.class, Object.class);
            rawset.invoke(table, key, value);
        } catch (ReflectiveOperationException failure) {
            throw new IllegalStateException("Cannot populate FJL Java mod status table", failure);
        }
    }
}
