package com.fadedmods.fjl.core.config;

import com.fadedmods.fjl.api.FJLConfig;
import com.fadedmods.fjl.api.FJLLogger;

import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.Collections;
import java.util.Optional;
import java.util.Properties;
import java.util.Set;
import java.util.stream.Collectors;

public final class PropertiesConfig implements FJLConfig {

    private final Path file;
    private final Properties properties;
    private final FJLLogger logger;

    public PropertiesConfig(Path file, FJLLogger logger) {
        this.file = file;
        this.logger = logger;
        this.properties = new Properties();
        load();
    }

    private void load() {
        if (file == null || !Files.isRegularFile(file)) {
            return;
        }
        try (InputStream in = Files.newInputStream(file)) {
            properties.load(in);
        } catch (IOException e) {
            logger.warn("Failed to load config " + file, e);
        }
    }

    @Override
    public Optional<String> getString(String key) {
        return Optional.ofNullable(properties.getProperty(key));
    }

    @Override
    public String getString(String key, String defaultValue) {
        return properties.getProperty(key, defaultValue);
    }

    @Override
    public boolean getBoolean(String key, boolean defaultValue) {
        String v = properties.getProperty(key);
        if (v == null) {
            return defaultValue;
        }
        return Boolean.parseBoolean(v);
    }

    @Override
    public int getInt(String key, int defaultValue) {
        String v = properties.getProperty(key);
        if (v == null) {
            return defaultValue;
        }
        try {
            return Integer.parseInt(v.trim());
        } catch (NumberFormatException e) {
            logger.warn("Invalid int for config key " + key + ": " + v);
            return defaultValue;
        }
    }

    @Override
    public void set(String key, String value) {
        if (value == null) {
            properties.remove(key);
        } else {
            properties.setProperty(key, value);
        }
    }

    @Override
    public Set<String> keys() {
        return properties.stringPropertyNames().stream().collect(Collectors.toUnmodifiableSet());
    }

    @Override
    public void save() {
        if (file == null) {
            return;
        }
        try {
            Files.createDirectories(file.getParent());
            try (OutputStream out = Files.newOutputStream(file)) {
                properties.store(out, "FJL plugin configuration");
            }
        } catch (IOException e) {
            logger.error("Failed to save config " + file, e);
        }
    }
}
