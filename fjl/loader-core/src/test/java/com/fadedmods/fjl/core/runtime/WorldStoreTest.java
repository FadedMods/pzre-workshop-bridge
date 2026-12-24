package com.fadedmods.fjl.core.runtime;
import org.junit.jupiter.api.*;
import org.junit.jupiter.api.io.TempDir;
import java.nio.file.*;
import java.io.IOException;
import java.util.*;
import static org.junit.jupiter.api.Assertions.*;
class WorldStoreTest {
    @TempDir Path directory;
    @Test void recoveryAllowsNewCommitAndKeepsGoodBackup() throws Exception {
        var store=new VersionedDataStore(directory,()->{});
        store.write("state",1,new byte[]{1}); store.write("state",1,new byte[]{2});
        Files.write(directory.resolve("state.fjl"),new byte[]{0});
        assertArrayEquals(new byte[]{1},store.read("state",1,Map.of()).orElseThrow());
        store.write("state",1,new byte[]{3});
        assertArrayEquals(new byte[]{3},store.read("state",1,Map.of()).orElseThrow());
        Files.delete(directory.resolve("state.fjl"));
        assertArrayEquals(new byte[]{1},store.read("state",1,Map.of()).orElseThrow());
    }
    @Test void migrationFailureAndNewerSchemaPreserveStoredBytes() throws Exception {
        var store=new VersionedDataStore(directory,()->{}); store.write("state",1,new byte[]{1});
        byte[] before=Files.readAllBytes(directory.resolve("state.fjl"));
        assertArrayEquals(new byte[]{2},store.read("state",2,Map.of(1, bytes -> new byte[]{2})).orElseThrow());
        assertThrows(IOException.class,()->store.read("state",2,Map.of(1,bytes -> {throw new IllegalStateException();})));
        assertThrows(IOException.class,()->store.read("state",2,Map.of()));
        assertArrayEquals(before,Files.readAllBytes(directory.resolve("state.fjl")));
        store.write("state",3,new byte[]{3}); assertThrows(IOException.class,()->store.read("state",1,Map.of()));
        assertThrows(IOException.class, () -> store.write("state", 1, new byte[]{4}));
        assertArrayEquals(new byte[]{3}, store.read("state", 3, Map.of()).orElseThrow());
    }
    @Test void corruptAndOversizedDataAreRefused() throws Exception {
        var store=new VersionedDataStore(directory,()->{});
        assertThrows(IllegalArgumentException.class,()->store.write("../escape",1,new byte[0]));
        assertThrows(IllegalArgumentException.class,()->store.write("big",1,new byte[VersionedDataStore.MAX_BYTES+1]));
        store.write("state",1,new byte[]{1}); byte[] bytes=Files.readAllBytes(directory.resolve("state.fjl")); bytes[bytes.length-1]^=1;
        Files.write(directory.resolve("state.fjl"),bytes);
        assertThrows(IOException.class,()->store.read("state",1,Map.of()));
        assertThrows(IOException.class,()->store.write("state",1,new byte[]{2}));
        assertArrayEquals(bytes,Files.readAllBytes(directory.resolve("state.fjl")));
    }

    @Test void legacyImportRetainsSourceAndDoesNotReplaceExistingOrRecoverableData() throws Exception {
        Path legacy = directory.resolve("legacy.cfg");
        Files.write(legacy, new byte[]{8});
        var store = new VersionedDataStore(directory.resolve("fjl-store"), () -> {});
        assertTrue(store.importLegacy("config", 1, legacy));
        assertArrayEquals(new byte[]{8}, store.read("config", 1, Map.of()).orElseThrow());
        store.write("config", 2, new byte[]{9});
        assertFalse(store.importLegacy("config", 1, legacy));
        Files.delete(directory.resolve("fjl-store/config.fjl"));
        assertFalse(store.importLegacy("config", 1, legacy));
        assertArrayEquals(new byte[]{8}, Files.readAllBytes(legacy));
        assertArrayEquals(new byte[]{8}, store.read("config", 1, Map.of()).orElseThrow());
    }

    @Test void concurrentImportsOfTheSameKeyHaveOneWinner() throws Exception {
        Path legacy = directory.resolve("legacy.cfg");
        Files.write(legacy, new byte[]{8});
        Path storeDir = directory.resolve("fjl-store");
        var first = new VersionedDataStore(storeDir, () -> {});
        var second = new VersionedDataStore(storeDir, () -> {});
        try (var workers = java.util.concurrent.Executors.newFixedThreadPool(2)) {
            var a = workers.submit(() -> first.importLegacy("config", 1, legacy));
            var b = workers.submit(() -> second.importLegacy("config", 1, legacy));
            assertNotEquals(a.get(), b.get());
        }
        assertArrayEquals(new byte[]{8}, first.read("config", 1, Map.of()).orElseThrow());
    }
}
