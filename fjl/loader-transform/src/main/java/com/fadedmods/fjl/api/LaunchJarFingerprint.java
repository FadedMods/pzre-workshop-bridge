package com.fadedmods.fjl.api;

import java.lang.foreign.Arena;
import java.lang.foreign.FunctionDescriptor;
import java.lang.foreign.Linker;
import java.lang.foreign.MemorySegment;
import java.lang.foreign.SymbolLookup;
import java.lang.invoke.MethodHandle;
import java.nio.charset.StandardCharsets;
import java.nio.file.Path;
import java.security.MessageDigest;
import java.security.NoSuchAlgorithmException;
import java.util.HexFormat;
import java.util.Locale;

import static java.lang.foreign.ValueLayout.ADDRESS;
import static java.lang.foreign.ValueLayout.JAVA_INT;
import static java.lang.foreign.ValueLayout.JAVA_LONG;

/**
 * Optional startup sharing for the Windows game JAR hash. This Java 25 class lives
 * in the runtime, under the package used by the published 0.6.11 companions.
 */
public final class LaunchJarFingerprint {
    public static final long MAX_GAME_JAR = 512L * 1024 * 1024;

    private static WindowsFile active;
    private static MemorySegment pinned = MemorySegment.NULL;
    private static Identity identity;
    private static String fingerprint;
    private static int reads;
    private static int reused;

    private LaunchJarFingerprint() {}

    public static synchronized void begin() {
        if (active != null || !Boolean.getBoolean("fjl.startup.sharedChecks")
                || !System.getProperty("os.name", "").toLowerCase(Locale.ROOT).startsWith("windows")) return;
        try {
            active = new WindowsFile();
        } catch (RuntimeException | LinkageError unavailable) {
            active = null;
        }
    }

    public static synchronized void end() {
        if (active != null) {
            if (pinned.address() != 0) active.close(pinned);
            System.out.println("[FJL_STARTUP_CHECKS] gameJarReads=" + reads + " gameJarReused=" + reused);
        }
        active = null;
        pinned = MemorySegment.NULL;
        identity = null;
        fingerprint = null;
        reads = 0;
        reused = 0;
    }

    /** Returns null when the caller should perform its normal independent check. */
    public static synchronized String tryHash(Path path, long limit) {
        WindowsFile file = active;
        if (file == null || path == null || path.getFileName() == null
                || !path.getFileName().toString().equalsIgnoreCase("projectzomboid.jar")) return null;
        try (Arena arena = Arena.ofConfined()) {
            String absolute = path.toAbsolutePath().normalize().toString();
            if (absolute.length() < 3 || absolute.charAt(1) != ':' || absolute.charAt(2) != '\\') return null;
            MemorySegment handle = file.open(arena, absolute);
            if (handle.address() == 0 || handle.address() == -1) return null;
            boolean keepHandle = false;
            try {
                long size = file.size(arena, handle);
                if (size < 0 || size > limit || size > MAX_GAME_JAR) return null;
                Identity candidate = file.identity(arena, handle);
                if (candidate == null) return null;
                if (candidate.equals(identity)) {
                    reused++;
                    return fingerprint;
                }
                if (pinned.address() != 0) return null;
                String hash = file.hash(arena, handle, size);
                if (hash == null) return null;
                pinned = handle;
                identity = candidate;
                fingerprint = hash;
                keepHandle = true;
                reads++;
                return hash;
            } finally {
                if (!keepHandle) file.close(handle);
            }
        } catch (Exception | LinkageError unavailable) {
            return null;
        }
    }

    private record Identity(long volume, long idLow, long idHigh) {}

    private static final class WindowsFile {
        private static final int GENERIC_READ = 0x80000000;
        private static final int FILE_SHARE_READ = 1;
        private static final int OPEN_EXISTING = 3;
        private static final int FILE_FLAG_OPEN_REPARSE_POINT = 0x00200000;
        private static final int FILE_FLAG_SEQUENTIAL_SCAN = 0x08000000;
        private static final int FILE_BASIC_INFO = 0;
        private static final int FILE_ID_INFO = 18;
        private static final int FILE_ATTRIBUTE_DIRECTORY = 0x10;
        private static final int FILE_ATTRIBUTE_REPARSE_POINT = 0x400;
        private static final int BLOCK_BYTES = 64 * 1024;

        private final Linker linker = Linker.nativeLinker();
        private final SymbolLookup kernel = SymbolLookup.libraryLookup("Kernel32.dll", Arena.global());
        private final MethodHandle open = bind("CreateFileW",
                FunctionDescriptor.of(ADDRESS, ADDRESS, JAVA_INT, JAVA_INT, ADDRESS, JAVA_INT, JAVA_INT, ADDRESS));
        private final MethodHandle information = bind("GetFileInformationByHandleEx",
                FunctionDescriptor.of(JAVA_INT, ADDRESS, JAVA_INT, ADDRESS, JAVA_INT));
        private final MethodHandle size = bind("GetFileSizeEx", FunctionDescriptor.of(JAVA_INT, ADDRESS, ADDRESS));
        private final MethodHandle read = bind("ReadFile",
                FunctionDescriptor.of(JAVA_INT, ADDRESS, ADDRESS, JAVA_INT, ADDRESS, ADDRESS));
        private final MethodHandle close = bind("CloseHandle", FunctionDescriptor.of(JAVA_INT, ADDRESS));

        private MethodHandle bind(String name, FunctionDescriptor descriptor) {
            return linker.downcallHandle(kernel.findOrThrow(name), descriptor);
        }

        MemorySegment open(Arena arena, String path) {
            try {
                MemorySegment widePath = arena.allocateFrom("\\\\?\\" + path, StandardCharsets.UTF_16LE);
                // Keep the file readable by PZ and refuse concurrent writes or replacement while hashing.
                return (MemorySegment) open.invokeExact(widePath, GENERIC_READ, FILE_SHARE_READ,
                        MemorySegment.NULL, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_SEQUENTIAL_SCAN,
                        MemorySegment.NULL);
            } catch (Throwable unavailable) {
                return MemorySegment.NULL;
            }
        }

        long size(Arena arena, MemorySegment handle) {
            MemorySegment result = arena.allocate(JAVA_LONG);
            try {
                return (int) size.invokeExact(handle, result) == 0 ? -1 : result.get(JAVA_LONG, 0);
            } catch (Throwable unavailable) {
                return -1;
            }
        }

        Identity identity(Arena arena, MemorySegment handle) {
            // Windows FILE_BASIC_INFO and FILE_ID_INFO structures are 40 and 24 bytes.
            MemorySegment basicInfo = arena.allocate(40, 8);
            MemorySegment fileId = arena.allocate(24, 8);
            try {
                if ((int) information.invokeExact(handle, FILE_BASIC_INFO, basicInfo, 40) == 0
                        || (basicInfo.get(JAVA_INT, 32) & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) != 0
                        || (int) information.invokeExact(handle, FILE_ID_INFO, fileId, 24) == 0) return null;
                long idLow = fileId.get(JAVA_LONG, 8);
                long idHigh = fileId.get(JAVA_LONG, 16);
                return idLow == 0 && idHigh == 0 ? null : new Identity(fileId.get(JAVA_LONG, 0), idLow, idHigh);
            } catch (Throwable unavailable) {
                return null;
            }
        }

        String hash(Arena arena, MemorySegment handle, long size) throws NoSuchAlgorithmException {
            MessageDigest digest = MessageDigest.getInstance("SHA-256");
            MemorySegment block = arena.allocate(BLOCK_BYTES, 8);
            MemorySegment readSize = arena.allocate(JAVA_INT);
            var buffer = block.asByteBuffer();
            try {
                long readBytes = 0;
                while (readBytes < size) {
                    int requested = (int) Math.min(size - readBytes, BLOCK_BYTES);
                    if ((int) read.invokeExact(handle, block, requested, readSize, MemorySegment.NULL) == 0) return null;
                    int count = readSize.get(JAVA_INT, 0);
                    if (count <= 0 || count > requested) return null;
                    buffer.clear().limit(count);
                    digest.update(buffer);
                    readBytes += count;
                }
                return HexFormat.of().formatHex(digest.digest());
            } catch (Throwable unavailable) {
                return null;
            }
        }

        void close(MemorySegment handle) {
            try {
                int result = (int) close.invokeExact(handle);
            } catch (Throwable unavailable) {
                // The optional sharing scope must end even if the native call fails.
            }
        }
    }
}
