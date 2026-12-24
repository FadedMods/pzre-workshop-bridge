package com.fadedmods.fjl.installer.install;

import com.fadedmods.fjl.api.LoaderConstants;
import com.fadedmods.fjl.api.FJLJvmOptions;
import com.google.gson.JsonArray;
import com.google.gson.JsonElement;
import com.google.gson.JsonObject;
import com.google.gson.JsonParser;

import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.AtomicMoveNotSupportedException;
import java.nio.file.StandardCopyOption;
import java.nio.file.attribute.PosixFilePermission;
import java.time.Instant;
import java.time.ZoneOffset;
import java.time.format.DateTimeFormatter;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;
import java.util.Set;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/**
 * Idempotently adds FJL startup hooks to PZ startup JSON/BAT/SH files with backups.
 */
public final class StartupPatcher {

    private static final Pattern BAT_JAVA = Pattern.compile(
            "(?im)^\\s*(?:(?:if\\s+errorlevel\\s+\\d+\\s+)|(?:call\\s+)?)"
                    + "(?:\"[^\"]*java(?:\\.exe)?\"|[^\\s\"]*java(?:\\.exe)?|java(?:\\.exe)?)\\s+");
    private static final Pattern SH_JAVA = Pattern.compile(
            "(?m)^\\s*(?:exec\\s+)?(?:\"[^\"]*(?:java|JAVA)[^\"]*\"|'[^']*(?:java|JAVA)[^']*'|\\$\\{?JAVA\\}?|java|[^\\s#]*/java)\\s+");
    private static final Pattern PLIST_JVM_OPTIONS = Pattern.compile(
            "(?s)(<key>\\s*JVMOptions\\s*</key>\\s*<array(?:\\s[^>]*)?>)(.*?)(</array>)");
    private static final Pattern PLIST_FJL_AGENT = Pattern.compile(
            "(?s)\\s*<string>\\s*-javaagent:[^<]*FadedJavaLoader[^<]*</string>");
    private static final Pattern PLIST_STRING = Pattern.compile("(?s)<string>([^<]*)</string>");
    private static final Pattern STARTUP_AGENT_TOKEN = Pattern.compile(
            "(?i)(?<![\\w-])(?:\"-(?:javaagent|agentpath|agentlib):[^\"]*\""
                    + "|'-(?:javaagent|agentpath|agentlib):[^']*'"
                    + "|-(?:javaagent|agentpath|agentlib):(?:\"[^\"]*\"|'[^']*'|[^\\s\"'<>]+)(?:=[^\\s\"'<>]*)?)");
    private static final Pattern STARTUP_AOT_TOKEN = Pattern.compile(
            "(?<![\\w-])(?:\"-XX:AOT(?:Mode|Cache|CacheOutput|Configuration)=[^\"]*\""
                    + "|'-XX:AOT(?:Mode|Cache|CacheOutput|Configuration)=[^']*'"
                    + "|-XX:AOT(?:Mode|Cache|CacheOutput|Configuration)=(?:\"[^\"]*\"|'[^']*'|[^\\s\"'<>]+))");

    public record PatchResult(String action, Path file, Path backup, String note) {
    }

    private final Path backupRoot;

    public StartupPatcher(Path backupRoot) {
        this.backupRoot = backupRoot;
    }

    public List<PatchResult> installAgent(PzInstallDetector.Detection detection, Path agentJar) throws IOException {
        return installAgent(detection, agentJar, null);
    }

    public List<PatchResult> installAgent(
            PzInstallDetector.Detection detection, Path agentJar, Path nativeAgentDll) throws IOException {
        Files.createDirectories(backupRoot);
        Path absoluteAgent = agentJar.toAbsolutePath().normalize();
        Path absoluteNative = nativeAgentDll != null ? nativeAgentDll.toAbsolutePath().normalize() : null;
        String absolutePath = absoluteAgent.toString();
        String agentArgBat = "-javaagent:\"" + absolutePath + "\"";
        String agentArgSh = "\"-javaagent:" + shellDoubleQuote(absolutePath.replace('\\', '/')) + "\"";
        String agentArgJson = isWindowsJsonNativeTarget(detection) && absoluteNative != null
                ? "-agentpath:" + absoluteNative.toString().replace('\\', '/')
                : "-javaagent:" + launcherJsonAgentPath(detection, absoluteAgent);

        List<PatchResult> results = new ArrayList<>();
        try {
            for (Path json : detection.startupJsonFiles()) {
                results.add(patchJson(json, agentArgJson));
            }
            for (Path bat : detection.startupBatFiles()) {
                results.add(patchBat(bat, agentArgBat));
            }
            for (Path sh : detection.startupShFiles()) {
                results.add(patchSh(sh, agentArgSh));
            }
            for (Path plist : detection.startupPlistFiles()) {
                results.add(patchPlist(plist, "-javaagent:" + absolutePath.replace('\\', '/')));
            }
            return results;
        } catch (IOException | RuntimeException failure) {
            IOException rollbackFailure = rollback(results);
            if (rollbackFailure != null) {
                failure.addSuppressed(rollbackFailure);
            }
            throw failure;
        }
    }

    public List<PatchResult> removeAgent(PzInstallDetector.Detection detection) throws IOException {
        List<PatchResult> results = new ArrayList<>();
        for (Path json : detection.startupJsonFiles()) {
            results.add(restoreOrUnpatchJson(json));
        }
        for (Path bat : detection.startupBatFiles()) {
            results.add(restoreOrUnpatchText(bat));
        }
        for (Path sh : detection.startupShFiles()) {
            results.add(restoreOrUnpatchText(sh));
        }
        for (Path plist : detection.startupPlistFiles()) {
            results.add(restoreOrUnpatchPlist(plist));
        }
        return results;
    }

    public boolean hasAgent(Path file) throws IOException {
        String content = readStartupText(file);
        return content.contains("FadedJavaLoader")
                && (content.contains("-javaagent:")
                || content.contains("-agentpath:")
                || content.contains("-agentlib:"));
    }

    public boolean hasAgent(Path file, Path expectedAgentJar) throws IOException {
        return hasAgent(file, expectedAgentJar, null);
    }

    public boolean hasAgent(Path file, Path expectedAgentJar, Path expectedNativeAgentDll) throws IOException {
        String content = readStartupText(file);
        if (containsZombieBuddyAgent(content) || hasUnsafeAotOptions(content)) {
            return false;
        }
        if (expectedNativeAgentDll != null && file.getFileName().toString().toLowerCase().endsWith(".json")) {
            String expectedNative = expectedNativeAgentDll.toAbsolutePath().normalize().toString();
            boolean exactNativePath = content.contains(expectedNative)
                    || content.contains(expectedNative.replace('\\', '/'));
            return exactNativePath
                    && content.contains("-agentpath:")
                    && countFjlStartupArguments(content) == 1;
        }
        String expected = expectedAgentJar.toAbsolutePath().normalize().toString();
        boolean exactPath = content.contains(expected)
                || content.contains(expected.replace('\\', '/'))
                || content.contains(xmlEscape(expected))
                || content.contains(xmlEscape(expected.replace('\\', '/')));
        Path startupDirectory = file.toAbsolutePath().normalize().getParent();
        Path absoluteAgent = expectedAgentJar.toAbsolutePath().normalize();
        if (!exactPath && startupDirectory != null && absoluteAgent.startsWith(startupDirectory)) {
            String relative = startupDirectory.relativize(absoluteAgent).toString();
            exactPath = content.contains(relative)
                    || content.contains(relative.replace('\\', '/'));
        }
        if (file.getFileName().toString().toLowerCase().endsWith(".bat")) {
            return exactPath && content.contains("-javaagent:")
                    && countFjlStartupArguments(content) == countJavaInvocations(content, BAT_JAVA);
        }
        if (file.getFileName().toString().toLowerCase().endsWith(".sh")) {
            return exactPath && content.contains("-javaagent:")
                    && countFjlStartupArguments(content) == countJavaInvocations(content, SH_JAVA);
        }
        return exactPath && content.contains("-javaagent:") && countFjlStartupArguments(content) == 1;
    }

    private static boolean isWindowsJsonNativeTarget(PzInstallDetector.Detection detection) {
        return detection.kind() == PzInstallDetector.Kind.CLIENT_WINDOWS
                || detection.kind() == PzInstallDetector.Kind.SERVER_WINDOWS;
    }

    private static String launcherJsonAgentPath(
            PzInstallDetector.Detection detection, Path absoluteAgent) {
        if (detection.kind() == PzInstallDetector.Kind.CLIENT_WINDOWS
                || detection.kind() == PzInstallDetector.Kind.SERVER_WINDOWS) {
            // The Windows native launcher resolves relative -javaagent paths against the
            // process working directory, not the directory containing ProjectZomboid64.exe.
            // Steam and desktop shortcuts do not always provide the game directory as cwd.
            return absoluteAgent.toString().replace('\\', '/');
        }

        Path absoluteRoot = detection.root().toAbsolutePath().normalize();
        if (absoluteAgent.startsWith(absoluteRoot)) {
            // Keep extracted Linux server packages portable. Their launch scripts enter the
            // server root before invoking the native launcher.
            return absoluteRoot.relativize(absoluteAgent).toString().replace('\\', '/');
        }
        return absoluteAgent.toString().replace('\\', '/');
    }

    private PatchResult patchJson(Path json, String agentArg) throws IOException {
        String original = Files.readString(json, StandardCharsets.UTF_8);
        JsonObject root;
        String recoveryNote = "";
        try {
            root = parseLauncherJson(original, json);
        } catch (RuntimeException | IOException malformed) {
            Path validBackup = findLatestValidJsonBackup(json);
            if (validBackup != null) {
                Path corruptCopy = backupCorrupt(json);
                Files.copy(validBackup, json, StandardCopyOption.REPLACE_EXISTING, StandardCopyOption.COPY_ATTRIBUTES);
                original = Files.readString(json, StandardCharsets.UTF_8);
                root = parseLauncherJson(original, json);
                recoveryNote = "recovered malformed launcher JSON from " + validBackup.getFileName()
                        + "; corrupt input preserved as " + corruptCopy.getFileName() + "; ";
            } else {
                String completed = completeTruncatedJson(original);
                if (completed == null) {
                    throw new IOException("Malformed launcher JSON in " + json
                            + "; no valid FJL backup exists and the file is not a safely completable EOF truncation. "
                            + "Use Steam Verify integrity of game files, then run FJL Repair again.", malformed);
                }
                try {
                    root = parseLauncherJson(completed, json);
                } catch (RuntimeException | IOException unsafeRepair) {
                    IOException failure = new IOException("Malformed launcher JSON in " + json
                            + "; no valid FJL backup exists and the truncated structure could not be recovered safely. "
                            + "Use Steam Verify integrity of game files, then run FJL Repair again.", malformed);
                    failure.addSuppressed(unsafeRepair);
                    throw failure;
                }
                Path corruptCopy = backupCorrupt(json);
                writeUtf8Atomically(json, completed);
                original = completed;
                recoveryNote = "completed a structurally intact EOF-truncated launcher JSON; corrupt input preserved as "
                        + corruptCopy.getFileName() + "; ";
            }
        }
        if (root.has("vmArgs") && !root.get("vmArgs").isJsonArray()) {
            throw new IOException("vmArgs is not an array in " + json);
        }
        JsonArray vmArgs = root.has("vmArgs") && root.get("vmArgs").isJsonArray()
                ? root.getAsJsonArray("vmArgs")
                : new JsonArray();
        int matching = 0;
        int fjlAgents = 0;
        int zombieBuddyAgents = 0;
        for (JsonElement element : vmArgs) {
            if (element.isJsonPrimitive() && element.getAsJsonPrimitive().isString()) {
                String value = element.getAsString();
                if (value.equals(agentArg)) {
                    matching++;
                }
                if (isFjlStartupArgument(value)) {
                    fjlAgents++;
                }
                if (isZombieBuddyStartupArgument(value)) {
                    zombieBuddyAgents++;
                }
            }
        }
        if (matching == 1 && fjlAgents == 1 && zombieBuddyAgents == 0
                && countAotGuards(original) == 1 && !hasUnsafeAotOptions(original)) {
            return new PatchResult("skipped", json, null, "exact agent argument already present");
        }
        Path backup = backup(json);
        // Remove any stale javaagent entries for FJL
        JsonArray cleaned = new JsonArray();
        for (JsonElement el : vmArgs) {
            if (!el.isJsonPrimitive() || !el.getAsJsonPrimitive().isString()) {
                throw new IOException("vmArgs contains a non-string value in " + json);
            }
            String s = el.getAsString();
            if (isFjlStartupArgument(s) || isZombieBuddyStartupArgument(s) || FJLJvmOptions.isAotOption(s)) {
                continue;
            }
            cleaned.add(s);
        }
        cleaned.add(agentArg);
        cleaned.add(FJLJvmOptions.AOT_DISABLED);
        root.add("vmArgs", cleaned);
        // Pretty-print similar structure
        try {
            writeUtf8Atomically(json, prettyJson(root));
        } catch (IOException | RuntimeException failure) {
            Files.copy(backup, json, StandardCopyOption.REPLACE_EXISTING, StandardCopyOption.COPY_ATTRIBUTES);
            throw failure;
        }
        return new PatchResult("modified", json, backup, recoveryNote + "added FJL startup argument to vmArgs; disabled incompatible AOT cache"
                + (zombieBuddyAgents > 0 ? "; removed conflicting ZombieBuddy startup arguments" : ""));
    }

    private static JsonObject parseLauncherJson(String content, Path file) throws IOException {
        JsonElement parsed = JsonParser.parseString(content);
        if (!parsed.isJsonObject()) {
            throw new IOException("Launcher JSON root is not an object in " + file);
        }
        JsonObject root = parsed.getAsJsonObject();
        if (root.has("vmArgs")) {
            if (!root.get("vmArgs").isJsonArray()) {
                throw new IOException("vmArgs is not an array in " + file);
            }
            for (JsonElement element : root.getAsJsonArray("vmArgs")) {
                if (!element.isJsonPrimitive() || !element.getAsJsonPrimitive().isString()) {
                    throw new IOException("vmArgs contains a non-string value in " + file);
                }
            }
        }
        return root;
    }

    /**
     * Completes only a structurally intact JSON object/array that ended at EOF.
     * Truncated strings, mismatched delimiters and arbitrary malformed JSON are
     * deliberately rejected so the installer never guesses user content.
     */
    private static String completeTruncatedJson(String content) {
        List<Character> closers = new ArrayList<>();
        boolean inString = false;
        boolean escaped = false;
        boolean rootClosed = false;
        for (int index = 0; index < content.length(); index++) {
            char ch = content.charAt(index);
            if (inString) {
                if (escaped) {
                    escaped = false;
                } else if (ch == '\\') {
                    escaped = true;
                } else if (ch == '"') {
                    inString = false;
                }
                continue;
            }
            if (ch == '"') {
                if (rootClosed) return null;
                inString = true;
            } else if (ch == '{') {
                if (rootClosed) return null;
                closers.add('}');
            } else if (ch == '[') {
                if (rootClosed || closers.isEmpty()) return null;
                closers.add(']');
            } else if (ch == '}' || ch == ']') {
                if (closers.isEmpty() || closers.remove(closers.size() - 1) != ch) return null;
                if (closers.isEmpty()) rootClosed = true;
            } else if (!Character.isWhitespace(ch) && rootClosed) {
                return null;
            }
        }
        if (inString || escaped || closers.isEmpty() || rootClosed) return null;

        int end = content.length();
        while (end > 0 && Character.isWhitespace(content.charAt(end - 1))) end--;
        if (end > 0 && content.charAt(end - 1) == ',') {
            end--;
            while (end > 0 && Character.isWhitespace(content.charAt(end - 1))) end--;
        }
        StringBuilder repaired = new StringBuilder(content.substring(0, end));
        for (int index = closers.size() - 1; index >= 0; index--) {
            repaired.append('\n').append(closers.get(index));
        }
        return repaired.append('\n').toString();
    }

    private PatchResult patchBat(Path bat, String agentArg) throws IOException {
        String original = Files.readString(bat, StandardCharsets.UTF_8);
        boolean replacingZombieBuddy = containsZombieBuddyAgent(original);
        int javaInvocations = countJavaInvocations(original, BAT_JAVA);
        if (javaInvocations > 0 && original.contains(agentArg)
                && countAotGuards(original) == javaInvocations && !hasUnsafeAotOptions(original)
                && countFjlStartupArguments(original) == javaInvocations && !replacingZombieBuddy) {
            return new PatchResult("skipped", bat, null, "exact agent argument already present");
        }
        original = stripAotOptions(stripZombieBuddyStartupArguments(stripFjlStartupArguments(original)));
        String patched = insertAgentAfterJavaInvocations(original, BAT_JAVA, agentArg + " " + FJLJvmOptions.AOT_DISABLED);
        if (patched.equals(original)) {
            throw new IOException("No Java invocation found in Windows startup script " + bat);
        }
        Path backup = backup(bat);
        writeUtf8Atomically(bat, patched);
        return new PatchResult("modified", bat, backup, "added javaagent to bat; disabled incompatible AOT cache"
                + (replacingZombieBuddy ? "; removed conflicting ZombieBuddy startup arguments" : ""));
    }

    private PatchResult patchSh(Path sh, String agentArg) throws IOException {
        String original = Files.readString(sh, StandardCharsets.UTF_8);
        boolean replacingZombieBuddy = containsZombieBuddyAgent(original);
        int javaInvocations = countJavaInvocations(original, SH_JAVA);
        if (javaInvocations > 0 && original.contains(agentArg)
                && countAotGuards(original) == javaInvocations && !hasUnsafeAotOptions(original)
                && countFjlStartupArguments(original) == javaInvocations && !replacingZombieBuddy) {
            return new PatchResult("skipped", sh, null, "exact agent argument already present");
        }
        original = stripAotOptions(stripZombieBuddyStartupArguments(stripFjlStartupArguments(original)));
        String patched = insertAgentAfterJavaInvocations(original, SH_JAVA, agentArg + " " + FJLJvmOptions.AOT_DISABLED);
        if (patched.equals(original)) {
            throw new IOException("No Java invocation found in Linux startup script " + sh);
        }
        Path backup = backup(sh);
        writeUtf8Atomically(sh, patched);
        return new PatchResult("modified", sh, backup, "added javaagent to shell script; disabled incompatible AOT cache"
                + (replacingZombieBuddy ? "; removed conflicting ZombieBuddy startup arguments" : ""));
    }

    private PatchResult patchPlist(Path plist, String agentArg) throws IOException {
        boolean binary = isBinaryPlist(plist);
        String original = readPlistText(plist);
        String escapedArg = xmlEscape(agentArg);
        String withoutZombieBuddy = stripZombieBuddyPlistArguments(original);
        boolean replacingZombieBuddy = !original.equals(withoutZombieBuddy);
        if (original.contains(escapedArg) && countOccurrences(original, "-javaagent:") == 1
                && countAotGuards(original) == 1 && !hasUnsafeAotOptions(original)
                && !replacingZombieBuddy) {
            return new PatchResult("skipped", plist, null, "exact agent argument already present");
        }

        String cleaned = PLIST_FJL_AGENT.matcher(withoutZombieBuddy).replaceAll("");
        Matcher aotStrings = PLIST_STRING.matcher(cleaned);
        StringBuffer withoutAot = new StringBuffer();
        while (aotStrings.find()) {
            if (FJLJvmOptions.isAotOption(aotStrings.group(1).trim())) aotStrings.appendReplacement(withoutAot, "");
        }
        aotStrings.appendTail(withoutAot);
        cleaned = withoutAot.toString();
        Matcher matcher = PLIST_JVM_OPTIONS.matcher(cleaned);
        if (!matcher.find()) {
            throw new IOException("No Java/JVMOptions array found in macOS startup plist " + plist);
        }
        if (matcher.find()) {
            throw new IOException("Multiple JVMOptions arrays found in macOS startup plist " + plist);
        }

        matcher.reset();
        if (!matcher.find()) {
            throw new IOException("No JVMOptions array found in macOS startup plist " + plist);
        }
        String indentation = detectPlistIndentation(cleaned, matcher.start(3));
        String insertion = matcher.group(1) + matcher.group(2)
                + indentation + "<string>" + escapedArg + "</string>"
                + indentation + "<string>" + FJLJvmOptions.AOT_DISABLED + "</string>\n" + indentation;
        String patched = cleaned.substring(0, matcher.start()) + insertion + matcher.group(3)
                + cleaned.substring(matcher.end());

        Path backup = backup(plist);
        try {
            writeUtf8Atomically(plist, patched);
            if (binary) {
                convertPlist(plist, "binary1");
            }
        } catch (IOException | RuntimeException failure) {
            Files.copy(backup, plist, StandardCopyOption.REPLACE_EXISTING, StandardCopyOption.COPY_ATTRIBUTES);
            throw failure;
        }
        return new PatchResult("modified", plist, backup, "added javaagent to macOS JVMOptions; disabled incompatible AOT cache"
                + (replacingZombieBuddy ? "; removed conflicting ZombieBuddy startup arguments" : ""));
    }

    private PatchResult restoreOrUnpatchJson(Path json) throws IOException {
        Path backup = findLatestBackup(json);
        if (backup != null && Files.isRegularFile(backup)) {
            Files.copy(backup, json, StandardCopyOption.REPLACE_EXISTING, StandardCopyOption.COPY_ATTRIBUTES);
            return new PatchResult("restored", json, backup, "restored from backup");
        }
        String original = Files.readString(json, StandardCharsets.UTF_8);
        if (!original.contains("FadedJavaLoader")) {
            return new PatchResult("skipped", json, null, "no agent present");
        }
        JsonObject root = JsonParser.parseString(original).getAsJsonObject();
        if (root.has("vmArgs")) {
            JsonArray cleaned = new JsonArray();
            for (JsonElement el : root.getAsJsonArray("vmArgs")) {
                String s = el.getAsString();
                if (isFjlStartupArgument(s)) {
                    continue;
                }
                cleaned.add(s);
            }
            root.add("vmArgs", cleaned);
            Files.writeString(json, prettyJson(root), StandardCharsets.UTF_8);
            return new PatchResult("modified", json, null, "removed javaagent from vmArgs");
        }
        return new PatchResult("skipped", json, null, "nothing to do");
    }

    private PatchResult restoreOrUnpatchText(Path file) throws IOException {
        Path backup = findLatestBackup(file);
        if (backup != null && Files.isRegularFile(backup)) {
            Files.copy(backup, file, StandardCopyOption.REPLACE_EXISTING, StandardCopyOption.COPY_ATTRIBUTES);
            return new PatchResult("restored", file, backup, "restored from backup");
        }
        String original = Files.readString(file, StandardCharsets.UTF_8);
        if (!original.contains("FadedJavaLoader")) {
            return new PatchResult("skipped", file, null, "no agent present");
        }
        String cleaned = stripFjlStartupArguments(original);
        Files.writeString(file, cleaned, StandardCharsets.UTF_8);
        return new PatchResult("modified", file, null, "stripped javaagent argument");
    }

    private PatchResult restoreOrUnpatchPlist(Path plist) throws IOException {
        Path backup = findLatestBackup(plist);
        if (backup != null && Files.isRegularFile(backup)) {
            Files.copy(backup, plist, StandardCopyOption.REPLACE_EXISTING, StandardCopyOption.COPY_ATTRIBUTES);
            return new PatchResult("restored", plist, backup, "restored macOS Info.plist from backup");
        }
        boolean binary = isBinaryPlist(plist);
        String original = readPlistText(plist);
        String cleaned = PLIST_FJL_AGENT.matcher(original).replaceAll("");
        if (cleaned.equals(original)) {
            return new PatchResult("skipped", plist, null, "no agent present");
        }
        writeUtf8Atomically(plist, cleaned);
        if (binary) {
            convertPlist(plist, "binary1");
        }
        return new PatchResult("modified", plist, null, "removed javaagent from macOS JVMOptions");
    }

    private Path backup(Path file) throws IOException {
        String ts = DateTimeFormatter.ofPattern("yyyyMMdd-HHmmss-SSS")
                .withZone(ZoneOffset.UTC)
                .format(Instant.now());
        Path dest = backupRoot.resolve(file.getFileName().toString() + ".fjl-bak-" + ts);
        int collision = 0;
        while (Files.exists(dest)) {
            dest = backupRoot.resolve(file.getFileName().toString() + ".fjl-bak-" + ts + "-" + (++collision));
        }
        Files.copy(file, dest, StandardCopyOption.COPY_ATTRIBUTES);
        // metadata
        Path meta = backupRoot.resolve(file.getFileName().toString() + ".fjl-bak-" + ts + ".meta");
        Files.writeString(meta,
                "source=" + file.toAbsolutePath() + "\n"
                        + "timestamp=" + Instant.now() + "\n"
                        + "product=" + LoaderConstants.PRODUCT_NAME + "\n",
                StandardCharsets.UTF_8);
        return dest;
    }

    private Path backupCorrupt(Path file) throws IOException {
        String ts = DateTimeFormatter.ofPattern("yyyyMMdd-HHmmss-SSS")
                .withZone(ZoneOffset.UTC)
                .format(Instant.now());
        Path dest = backupRoot.resolve(file.getFileName().toString() + ".fjl-corrupt-" + ts);
        int collision = 0;
        while (Files.exists(dest)) {
            dest = backupRoot.resolve(file.getFileName().toString() + ".fjl-corrupt-" + ts + "-" + (++collision));
        }
        Files.copy(file, dest, StandardCopyOption.COPY_ATTRIBUTES);
        return dest;
    }

    public static IOException rollback(List<PatchResult> results) {
        IOException failure = null;
        for (int i = results.size() - 1; i >= 0; i--) {
            PatchResult result = results.get(i);
            if (result.backup() == null || !Files.isRegularFile(result.backup())) {
                continue;
            }
            try {
                Files.copy(result.backup(), result.file(),
                        StandardCopyOption.REPLACE_EXISTING, StandardCopyOption.COPY_ATTRIBUTES);
            } catch (IOException e) {
                if (failure == null) {
                    failure = new IOException("Failed to roll back startup files");
                }
                failure.addSuppressed(e);
            }
        }
        return failure;
    }

    private static void writeUtf8Atomically(Path file, String content) throws IOException {
        Set<PosixFilePermission> permissions = null;
        try {
            permissions = Files.getPosixFilePermissions(file);
        } catch (UnsupportedOperationException ignored) {
            // Windows filesystems do not expose POSIX permissions.
        }
        Path temp = Files.createTempFile(file.getParent(), file.getFileName().toString(), ".fjl-tmp");
        try {
            Files.writeString(temp, content, StandardCharsets.UTF_8);
            try {
                Files.move(temp, file, StandardCopyOption.ATOMIC_MOVE, StandardCopyOption.REPLACE_EXISTING);
            } catch (AtomicMoveNotSupportedException e) {
                Files.move(temp, file, StandardCopyOption.REPLACE_EXISTING);
            }
            if (permissions != null) {
                Files.setPosixFilePermissions(file, permissions);
            }
        } finally {
            Files.deleteIfExists(temp);
        }
    }

    private static String readStartupText(Path file) throws IOException {
        return file.getFileName().toString().equalsIgnoreCase("Info.plist")
                ? readPlistText(file) : Files.readString(file, StandardCharsets.UTF_8);
    }

    private static String readPlistText(Path plist) throws IOException {
        if (!isBinaryPlist(plist)) {
            return Files.readString(plist, StandardCharsets.UTF_8);
        }
        Process process = new ProcessBuilder(
                "/usr/bin/plutil", "-convert", "xml1", "-o", "-", plist.toString())
                .redirectErrorStream(true)
                .start();
        byte[] output = process.getInputStream().readAllBytes();
        try {
            int exit = process.waitFor();
            if (exit != 0) {
                throw new IOException("plutil could not read binary plist " + plist + ": "
                        + new String(output, StandardCharsets.UTF_8));
            }
        } catch (InterruptedException e) {
            Thread.currentThread().interrupt();
            throw new IOException("Interrupted while reading macOS plist " + plist, e);
        }
        return new String(output, StandardCharsets.UTF_8);
    }

    private static void convertPlist(Path plist, String format) throws IOException {
        Process process = new ProcessBuilder("/usr/bin/plutil", "-convert", format, plist.toString())
                .redirectErrorStream(true)
                .start();
        byte[] output = process.getInputStream().readAllBytes();
        try {
            int exit = process.waitFor();
            if (exit != 0) {
                throw new IOException("plutil failed converting " + plist + ": "
                        + new String(output, StandardCharsets.UTF_8));
            }
        } catch (InterruptedException e) {
            Thread.currentThread().interrupt();
            throw new IOException("Interrupted while converting macOS plist " + plist, e);
        }
    }

    private static boolean isBinaryPlist(Path plist) throws IOException {
        byte[] header = new byte[8];
        try (var input = Files.newInputStream(plist)) {
            int read = input.read(header);
            return read == header.length
                    && new String(header, StandardCharsets.US_ASCII).equals("bplist00");
        }
    }

    private static String detectPlistIndentation(String content, int beforeClosingArray) {
        int lineStart = content.lastIndexOf('\n', beforeClosingArray);
        if (lineStart < 0) {
            return "\n\t\t";
        }
        int cursor = lineStart + 1;
        while (cursor < content.length()) {
            char c = content.charAt(cursor);
            if (c != ' ' && c != '\t') {
                break;
            }
            cursor++;
        }
        return "\n" + content.substring(lineStart + 1, cursor) + "\t";
    }

    private static String xmlEscape(String value) {
        return value.replace("&", "&amp;")
                .replace("<", "&lt;")
                .replace(">", "&gt;")
                .replace("\"", "&quot;")
                .replace("'", "&apos;");
    }

    private static String stripAotOptions(String content) {
        return STARTUP_AOT_TOKEN.matcher(content).replaceAll("");
    }

    private static int countAotGuards(String content) {
        return countOccurrences(content, FJLJvmOptions.AOT_DISABLED);
    }

    private static boolean hasUnsafeAotOptions(String content) {
        Matcher matcher = STARTUP_AOT_TOKEN.matcher(content);
        while (matcher.find()) {
            String option = matcher.group().replace("\"", "").replace("'", "");
            if (!option.equals(FJLJvmOptions.AOT_DISABLED)) return true;
        }
        return false;
    }

    private Path findLatestBackup(Path file) throws IOException {
        if (!Files.isDirectory(backupRoot)) {
            return null;
        }
        String prefix = file.getFileName().toString() + ".fjl-bak-";
        Path best = null;
        try (var stream = Files.list(backupRoot)) {
            for (Path p : stream.toList()) {
                String n = p.getFileName().toString();
                if (n.startsWith(prefix) && !n.endsWith(".meta")) {
                    if (best == null || n.compareTo(best.getFileName().toString()) > 0) {
                        best = p;
                    }
                }
            }
        }
        return best;
    }

    private Path findLatestValidJsonBackup(Path file) throws IOException {
        if (!Files.isDirectory(backupRoot)) {
            return null;
        }
        String prefix = file.getFileName().toString() + ".fjl-bak-";
        try (var stream = Files.list(backupRoot)) {
            for (Path candidate : stream
                    .filter(Files::isRegularFile)
                    .filter(path -> {
                        String name = path.getFileName().toString();
                        return name.startsWith(prefix) && !name.endsWith(".meta");
                    })
                    .sorted((left, right) -> right.getFileName().toString()
                            .compareTo(left.getFileName().toString()))
                    .toList()) {
                try {
                    parseLauncherJson(Files.readString(candidate, StandardCharsets.UTF_8), candidate);
                    return candidate;
                } catch (IOException | RuntimeException ignored) {
                    // Malformed backups are never used as recovery sources.
                }
            }
        }
        return null;
    }

    private static String prettyJson(JsonObject root) {
        // pzexe consumes this file directly, so keep JVM option characters such as '=' literal.
        return new com.google.gson.GsonBuilder()
                .disableHtmlEscaping()
                .setPrettyPrinting()
                .create()
                .toJson(root) + "\n";
    }

    private static boolean isFjlStartupArgument(String value) {
        String lower = value.toLowerCase();
        return value.contains("FadedJavaLoader")
                && (lower.contains("-javaagent:") || lower.contains("-agentpath:") || lower.contains("-agentlib:"));
    }

    // Match official bootstrap basenames exactly. A directory called ZombieBuddy, a similarly
    // named unrelated JAR, and options passed to another Java agent must remain untouched.
    private static boolean isZombieBuddyStartupArgument(String value) {
        String token = value.trim();
        if (token.length() >= 2 && ((token.startsWith("\"") && token.endsWith("\""))
                || (token.startsWith("'") && token.endsWith("'")))) {
            token = token.substring(1, token.length() - 1);
        }
        int colon = token.indexOf(':');
        if (colon < 0) {
            return false;
        }
        String kind = token.substring(0, colon).toLowerCase(Locale.ROOT);
        String argument = token.substring(colon + 1).replace("\"", "").replace("'", "");
        int options = argument.indexOf('=');
        String path = (options < 0 ? argument : argument.substring(0, options)).replace('\\', '/');
        String basename = path.substring(path.lastIndexOf('/') + 1);
        return switch (kind) {
            case "-javaagent" -> basename.equalsIgnoreCase("ZombieBuddy.jar");
            case "-agentpath" -> basename.equalsIgnoreCase("zbNative.dll");
            case "-agentlib" -> path.equalsIgnoreCase("zbNative");
            default -> false;
        };
    }

    private static boolean containsZombieBuddyAgent(String content) {
        return !stripZombieBuddyStartupArguments(content).equals(content)
                || !stripZombieBuddyPlistArguments(content).equals(content);
    }

    private static String stripZombieBuddyStartupArguments(String content) {
        return STARTUP_AGENT_TOKEN.matcher(content).replaceAll(match ->
                isZombieBuddyStartupArgument(match.group()) ? "" : Matcher.quoteReplacement(match.group()));
    }

    private static String stripZombieBuddyPlistArguments(String content) {
        return PLIST_STRING.matcher(content).replaceAll(match ->
                isZombieBuddyStartupArgument(match.group(1)) ? "" : Matcher.quoteReplacement(match.group()));
    }

    private static String stripFjlStartupArguments(String content) {
        return content.replaceAll(
                "\\s+(?:\"-(?:javaagent|agentpath|agentlib):[^\"]*FadedJavaLoader[^\"]*\""
                        + "|'-(?:javaagent|agentpath|agentlib):[^']*FadedJavaLoader[^']*'"
                        + "|-(?:javaagent|agentpath|agentlib):(?:\"[^\"]*FadedJavaLoader[^\"]*\""
                        + "|'[^']*FadedJavaLoader[^']*'|\\S*FadedJavaLoader\\S*))",
                "");
    }

    private static int countFjlStartupArguments(String text) {
        String lower = text.toLowerCase();
        int count = 0;
        int index = 0;
        while (index < lower.length()) {
            int javaAgent = lower.indexOf("-javaagent:", index);
            int agentPath = lower.indexOf("-agentpath:", index);
            int agentLib = lower.indexOf("-agentlib:", index);
            int next = minNonNegative(javaAgent, agentPath, agentLib);
            if (next < 0) {
                break;
            }
            int end = lower.length();
            for (char stop : new char[]{'\r', '\n', '<'}) {
                int candidate = lower.indexOf(stop, next);
                if (candidate >= 0 && candidate < end) {
                    end = candidate;
                }
            }
            if (lower.substring(next, end).contains("fadedjavaloader")) {
                count++;
            }
            index = next + 1;
        }
        return count;
    }

    private static int countJavaInvocations(String text, Pattern pattern) {
        Matcher matcher = pattern.matcher(text);
        int count = 0;
        while (matcher.find()) {
            count++;
        }
        return count;
    }

    private static String insertAgentAfterJavaInvocations(String text, Pattern pattern, String agentArg) {
        Matcher matcher = pattern.matcher(text);
        StringBuffer output = new StringBuffer();
        while (matcher.find()) {
            matcher.appendReplacement(output, Matcher.quoteReplacement(matcher.group() + agentArg + " "));
        }
        matcher.appendTail(output);
        return output.toString();
    }

    private static String shellDoubleQuote(String value) {
        return value
                .replace("\\", "\\\\")
                .replace("\"", "\\\"")
                .replace("$", "\\$")
                .replace("`", "\\`");
    }

    private static int minNonNegative(int... values) {
        int best = -1;
        for (int value : values) {
            if (value >= 0 && (best < 0 || value < best)) {
                best = value;
            }
        }
        return best;
    }

    private static int countOccurrences(String text, String token) {
        int count = 0;
        int index = 0;
        while ((index = text.indexOf(token, index)) >= 0) {
            count++;
            index += token.length();
        }
        return count;
    }
}
