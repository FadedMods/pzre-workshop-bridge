package com.fadedmods.fjl.core.service;

import com.fadedmods.fjl.api.FJLServices;

import java.util.Map;
import java.util.Optional;
import java.util.concurrent.ConcurrentHashMap;

public final class ServiceRegistry implements FJLServices {

    private final Map<Class<?>, Object> services = new ConcurrentHashMap<>();
    private final Map<Class<?>, java.util.function.Supplier<?>> factories = new ConcurrentHashMap<>();

    public <T> void registerLazy(Class<T> type, java.util.function.Supplier<? extends T> factory) {
        factories.put(type, factory);
    }

    @Override
    public <T> void register(Class<T> type, T instance) {
        if (type == null || instance == null) {
            throw new IllegalArgumentException("type and instance required");
        }
        services.put(type, instance);
    }

    @Override
    @SuppressWarnings("unchecked")
    public <T> Optional<T> get(Class<T> type) {
        Object existing=services.get(type);
        if(existing!=null) return Optional.of((T)existing);
        var factory = factories.get(type);
        if (factory != null) services.computeIfAbsent(type, ignored -> factory.get());
        return Optional.ofNullable((T) services.get(type));
    }

    @Override
    public <T> void unregister(Class<T> type) {
        factories.remove(type);
        services.remove(type);
    }

    public void clear() {
        factories.clear();
        services.clear();
    }

    public void unregisterAll(ClassLoader owner) {
        services.entrySet().removeIf(entry -> entry.getKey().getClassLoader() == owner
                || entry.getValue().getClass().getClassLoader() == owner);
    }
}
