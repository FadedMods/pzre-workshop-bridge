package com.fadedmods.fjl.mixin;

import org.spongepowered.asm.service.IGlobalPropertyService;
import org.spongepowered.asm.service.IPropertyKey;

import java.util.Map;
import java.util.concurrent.ConcurrentHashMap;

/** Loader-owned blackboard used by Mixin without LaunchWrapper or ModLauncher. */
public final class FJLGlobalPropertyService implements IGlobalPropertyService {

    private static final Map<String, Object> PROPERTIES = new ConcurrentHashMap<>();

    @Override
    public IPropertyKey resolveKey(String name) {
        return new Key(name);
    }

    @Override
    @SuppressWarnings("unchecked")
    public <T> T getProperty(IPropertyKey key) {
        return (T) PROPERTIES.get(nameOf(key));
    }

    @Override
    public void setProperty(IPropertyKey key, Object value) {
        String name = nameOf(key);
        if (value == null) {
            PROPERTIES.remove(name);
        } else {
            PROPERTIES.put(name, value);
        }
    }

    @Override
    @SuppressWarnings("unchecked")
    public <T> T getProperty(IPropertyKey key, T defaultValue) {
        return (T) PROPERTIES.getOrDefault(nameOf(key), defaultValue);
    }

    @Override
    public String getPropertyString(IPropertyKey key, String defaultValue) {
        Object value = PROPERTIES.get(nameOf(key));
        return value == null ? defaultValue : value.toString();
    }

    private static String nameOf(IPropertyKey key) {
        if (!(key instanceof Key propertyKey)) {
            throw new IllegalArgumentException("Property key was not created by FJL: " + key);
        }
        return propertyKey.name();
    }

    private record Key(String name) implements IPropertyKey {
    }
}
