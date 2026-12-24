package com.fadedmods.fjl.core.enabled;

import com.fadedmods.fjl.api.FJLLogger;
import com.google.gson.*;
import java.io.IOException;
import java.nio.file.*;
import java.time.Instant;
import java.util.*;

/** Local, expiring, one-use startup intent; contains mod IDs, never executable paths or credentials. */
public final class ModSelectionRequest {
    private static final long MAX_AGE_SECONDS = 15 * 60;
    public record Request(Set<String> modIds, String target) {
        public Request {
            modIds = Collections.unmodifiableSet(new LinkedHashSet<>(modIds));
            validateTarget(target);
        }
    }
    private ModSelectionRequest() {}
    private static Path path(Path home) { return home.resolve("FadedJavaLoader/next-session.json"); }

    public static void write(Path home, String profile, Set<String> modIds, String target) throws IOException {
        validateTarget(target);
        validateIds(modIds);
        JsonObject data = new JsonObject();
        data.addProperty("schemaVersion", 1);
        data.addProperty("profile", profile);
        data.addProperty("createdAt", Instant.now().getEpochSecond());
        data.addProperty("target", target);
        data.add("mods", new Gson().toJsonTree(modIds));
        EnabledModResolver.atomicWrite(path(home), data.toString());
    }

    static Request consume(Path home, String profile, FJLLogger logger) {
        Path file = path(home);
        if (!Files.isRegularFile(file)) return null;
        try {
            if (Files.size(file) > 256 * 1024) throw new IllegalArgumentException("request too large");
            JsonObject data = JsonParser.parseString(Files.readString(file)).getAsJsonObject();
            if (!data.has("schemaVersion") || data.get("schemaVersion").getAsInt() != 1) {
                throw new IllegalArgumentException("Unknown restart request schema");
            }
            long age = Instant.now().getEpochSecond() - data.get("createdAt").getAsLong();
            if (age < 0 || age > MAX_AGE_SECONDS || !profile.equals(data.get("profile").getAsString())) {
                logger.warn("Discarded expired or different-profile restart selection");
                return null;
            }
            Set<String> ids = new LinkedHashSet<>();
            for (JsonElement value : data.getAsJsonArray("mods")) ids.add(value.getAsString());
            validateIds(ids);
            return new Request(ids, data.get("target").getAsString());
        } catch (Exception failure) {
            logger.warn("Discarded invalid restart selection", failure);
            return null;
        } finally {
            try { Files.deleteIfExists(file); }
            catch (IOException failure) { throw new IllegalStateException("Cannot consume restart selection", failure); }
        }
    }

    public static void clear(Path home) throws IOException { Files.deleteIfExists(path(home)); }

    static void validateIds(Set<String> ids) {
        if (ids.size() > 4096) throw new IllegalArgumentException("Too many mods");
        for (String id : ids) {
            if (id.isBlank() || id.length() > 256 || id.chars().anyMatch(Character::isISOControl)) {
                throw new IllegalArgumentException("Invalid mod ID");
            }
        }
    }

    static void validateTarget(String target) {
        if (target == null || target.length() > 1024 || target.chars().anyMatch(Character::isISOControl)) {
            throw new IllegalArgumentException("Invalid restart target");
        }
        if (target.equals("menu") || target.equals("newGame") || target.equals("server")) return;
        if (target.startsWith("save|")) {
            String[] parts = target.split("\\|", -1);
            if (parts.length == 3 && validSavePart(parts[1]) && validSavePart(parts[2])) return;
        }
        if (target.startsWith("server|") && target.substring(7).matches("[A-Za-z0-9.\\-]+:[0-9]{1,5}")) {
            int port = Integer.parseInt(target.substring(target.lastIndexOf(':') + 1));
            if (port > 0 && port <= 65535) return;
        }
        throw new IllegalArgumentException("Invalid restart target");
    }

    private static boolean validSavePart(String part) {
        return !part.isBlank() && !part.equals(".") && !part.equals("..")
                && !part.contains("/") && !part.contains("\\") && !part.contains(":");
    }
}
