package com.fadedmods.fjl.mixin;

import org.spongepowered.asm.logging.ILogger;
import org.spongepowered.asm.logging.Level;
import org.spongepowered.asm.logging.LoggerAdapterAbstract;

import java.util.Arrays;
import java.util.Map;
import java.util.concurrent.ConcurrentHashMap;

final class FJLMixinLogger extends LoggerAdapterAbstract {

    private static final Map<String, ILogger> LOGGERS = new ConcurrentHashMap<>();

    static ILogger get(String name) {
        return LOGGERS.computeIfAbsent(name, FJLMixinLogger::new);
    }

    private FJLMixinLogger(String id) {
        super(id);
    }

    @Override
    public String getType() {
        return "FJL Mixin Logger";
    }

    @Override
    public void catching(Level level, Throwable throwable) {
        log(level, "Catching " + throwable, throwable);
    }

    @Override
    public void log(Level level, String message, Object... params) {
        Throwable throwable = params != null && params.length > 0
                && params[params.length - 1] instanceof Throwable value ? value : null;
        write(level, format(message, params), throwable);
    }

    @Override
    public void log(Level level, String message, Throwable throwable) {
        write(level, message, throwable);
    }

    @Override
    public <T extends Throwable> T throwing(T throwable) {
        write(Level.ERROR, "Throwing " + throwable, throwable);
        return throwable;
    }

    private void write(Level level, String message, Throwable throwable) {
        String text = "[Mixin/" + getId() + "] " + String.valueOf(message);
        switch (level) {
            case FATAL, ERROR -> {
                if (throwable == null) {
                    FJLMixinRuntime.getLogger().error(text);
                } else {
                    FJLMixinRuntime.getLogger().error(text, throwable);
                }
            }
            case WARN -> {
                if (throwable == null) {
                    FJLMixinRuntime.getLogger().warn(text);
                } else {
                    FJLMixinRuntime.getLogger().warn(text, throwable);
                }
            }
            case INFO -> FJLMixinRuntime.getLogger().info(text);
            case DEBUG -> FJLMixinRuntime.getLogger().debug(text);
            case TRACE -> FJLMixinRuntime.getLogger().trace(text);
        }
    }

    private static String format(String message, Object[] params) {
        if (message == null || params == null || params.length == 0) {
            return message;
        }
        StringBuilder output = new StringBuilder(message.length() + 32);
        int parameter = 0;
        for (int index = 0; index < message.length(); index++) {
            char current = message.charAt(index);
            if (current == '{' && index + 1 < message.length() && message.charAt(index + 1) == '}'
                    && parameter < params.length) {
                Object value = params[parameter++];
                if (!(value instanceof Throwable)) {
                    output.append(render(value));
                }
                index++;
            } else {
                output.append(current);
            }
        }
        return output.toString();
    }

    private static String render(Object value) {
        if (value == null) {
            return "null";
        }
        if (!value.getClass().isArray()) {
            return value.toString();
        }
        String rendered = Arrays.deepToString(new Object[]{value});
        return rendered.substring(1, rendered.length() - 1);
    }
}
