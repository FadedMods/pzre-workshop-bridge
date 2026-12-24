package com.fadedmods.fjl.mixin;

import org.spongepowered.asm.mixin.Mixins;

import java.lang.reflect.Field;
import java.lang.reflect.Method;
import java.util.ArrayList;
import java.util.List;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/**
 * Drops one prepared mixin whose injection point is absent, then lets the other
 * mixins on that game class apply. One stale injector must not truncate the class.
 */
final class MixinInjectionRecovery {
    private static final Pattern CONFIG_AND_MIXIN = Pattern.compile(
            "([A-Za-z0-9_.-]+\\.mixins\\.json):([A-Za-z0-9_$]+)");

    private MixinInjectionRecovery() {
    }

    static boolean retireFromFailure(Throwable failure) {
        for (Throwable current = failure; current != null; current = current.getCause()) {
            String message = current.getMessage();
            if (message == null) {
                continue;
            }
            Matcher matcher = CONFIG_AND_MIXIN.matcher(message);
            if (matcher.find() && retire(matcher.group(1), matcher.group(2))) {
                return true;
            }
        }
        return false;
    }

    static boolean retire(String configResource, String mixinName) {
        if (configResource == null || mixinName == null || mixinName.isBlank()) {
            return false;
        }
        try {
            for (var handle : Mixins.getConfigs()) {
                if (handle == null || !configResource.equals(handle.getName())) {
                    continue;
                }
                Object internal = handle.getConfig();
                if (internal == null) {
                    return false;
                }
                List<Object> doomed = new ArrayList<>();
                collect(internal, "mixins", mixinName, doomed);
                collect(internal, "pendingMixins", mixinName, doomed);
                if (doomed.isEmpty()) {
                    return false;
                }
                Method remove = internal.getClass().getDeclaredMethod("removeMixin",
                        Class.forName("org.spongepowered.asm.mixin.transformer.MixinInfo"));
                remove.setAccessible(true);
                for (Object info : doomed) {
                    remove.invoke(internal, info);
                }
                removeFrom(internal, "mixins", doomed);
                removeFrom(internal, "pendingMixins", doomed);
                return true;
            }
        } catch (ReflectiveOperationException | RuntimeException failure) {
            return false;
        }
        return false;
    }

    private static void collect(Object config, String fieldName, String mixinName, List<Object> doomed)
            throws ReflectiveOperationException {
        Field field = config.getClass().getDeclaredField(fieldName);
        field.setAccessible(true);
        Object value = field.get(config);
        if (!(value instanceof List<?> mixins)) {
            return;
        }
        for (Object info : mixins) {
            if (matches(info, mixinName) && !doomed.contains(info)) {
                doomed.add(info);
            }
        }
    }

    private static void removeFrom(Object config, String fieldName, List<Object> doomed)
            throws ReflectiveOperationException {
        Field field = config.getClass().getDeclaredField(fieldName);
        field.setAccessible(true);
        Object value = field.get(config);
        if (value instanceof List<?> mixins) {
            mixins.removeAll(doomed);
        }
    }

    private static boolean matches(Object info, String mixinName) throws ReflectiveOperationException {
        Object className = info.getClass().getMethod("getClassName").invoke(info);
        if (!(className instanceof String name) || name.isBlank()) {
            return false;
        }
        return name.equals(mixinName) || name.endsWith("." + mixinName) || name.endsWith("$" + mixinName);
    }
}
