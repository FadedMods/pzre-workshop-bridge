package com.fadedmods.fjl.core.event;

import com.fadedmods.fjl.api.FJLEventBus;
import com.fadedmods.fjl.api.FJLLogger;

import java.util.ArrayList;
import java.util.List;
import java.util.Map;
import java.util.concurrent.ConcurrentHashMap;
import java.util.concurrent.CopyOnWriteArrayList;
import java.util.function.Consumer;

public final class EventBusImpl implements FJLEventBus {

    private final Map<Class<?>, CopyOnWriteArrayList<ListenerEntry<?>>> listeners = new ConcurrentHashMap<>();
    private final FJLLogger logger;

    public EventBusImpl(FJLLogger logger) {
        this.logger = logger;
    }

    @Override
    public <T> void subscribe(Class<T> eventType, Consumer<T> listener) {
        listeners.computeIfAbsent(eventType, k -> new CopyOnWriteArrayList<>())
                .add(new ListenerEntry<>(listener, listener.getClass().getClassLoader()));
    }

    @Override
    public <T> void unsubscribe(Class<T> eventType, Consumer<T> listener) {
        CopyOnWriteArrayList<ListenerEntry<?>> list = listeners.get(eventType);
        if (list == null) {
            return;
        }
        list.removeIf(e -> e.consumer == listener);
    }

    @Override
    @SuppressWarnings("unchecked")
    public <T> void publish(T event) {
        if (event == null) {
            return;
        }
        CopyOnWriteArrayList<ListenerEntry<?>> list = listeners.get(event.getClass());
        if (list == null) {
            return;
        }
        for (ListenerEntry<?> entry : list) {
            try {
                ((Consumer<T>) entry.consumer).accept(event);
            } catch (Exception e) {
                logger.error("Event listener failed for " + event.getClass().getName(), e);
            }
        }
    }

    @Override
    public void unregisterAll(ClassLoader owner) {
        for (CopyOnWriteArrayList<ListenerEntry<?>> list : listeners.values()) {
            list.removeIf(e -> e.owner == owner);
        }
    }

    public void clear() {
        listeners.clear();
    }

    private static final class ListenerEntry<T> {
        private final Consumer<T> consumer;
        private final ClassLoader owner;

        private ListenerEntry(Consumer<T> consumer, ClassLoader owner) {
            this.consumer = consumer;
            this.owner = owner;
        }
    }
}
