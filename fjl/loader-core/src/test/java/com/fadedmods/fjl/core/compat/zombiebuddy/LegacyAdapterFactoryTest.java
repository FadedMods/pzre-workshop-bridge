package com.fadedmods.fjl.core.compat.zombiebuddy;

import me.zed_0xff.zombie_buddy.AdapterFactory;
import me.zed_0xff.zombie_buddy.annotations.Patch;
import org.junit.jupiter.api.Test;

import java.util.HashMap;
import java.util.Map;

import static org.junit.jupiter.api.Assertions.*;

public class LegacyAdapterFactoryTest {
    public static class ParentTarget {
        private int oldCounter = 7;
        private boolean isNPC() { return true; }
        private static String staticLabel = "first";
        private static String staticEcho(String value) { return value; }
    }
    public static final class Target extends ParentTarget {
        private int sum;
        private void add(int amount) { sum += amount; }
    }
    public interface TargetAdapter extends AdapterFactory.ClassAdapter<Target> {
        @Patch.Field({"counter", "oldCounter"}) RO<Integer> counter();
        @Patch.FieldRW(name = "oldCounter") RW<Integer> writable();
        @Patch.Field("staticLabel") RO<String> label();
        @Patch.Method({"isNpc", "isNPC"}) boolean isNpc();
        @Patch.Method void add(int amount);
        @Patch.Method("staticEcho") String echo(String value);
    }
    public interface MissingAdapter extends AdapterFactory.ClassAdapter<Target> {
        @Patch.Method("absent") void missing();
    }

    @Test
    void adaptsLegacyAliasesPrivateSuperclassAndStaticMembers() {
        Target target = new Target();
        TargetAdapter adapter = AdapterFactory.create(target, TargetAdapter.class);
        assertNotNull(adapter);
        assertSame(target, adapter.unwrap());
        assertEquals(7, adapter.counter().get());
        adapter.writable().set(11);
        assertEquals(11, adapter.counter().get());
        assertTrue(adapter.isNpc());
        adapter.add(5);
        assertEquals(5, target.sum);
        adapter.label().set("changed");
        assertEquals("changed", adapter.label().get());
        assertEquals("echoed", adapter.echo("echoed"));
        assertNotNull(AdapterFactory.create(new Target(), TargetAdapter.class), "cached implementation must be reusable");
    }

    @Test
    void missingBindingsAndNullTargetsReturnNullAsUpstreamDoes() {
        assertNull(AdapterFactory.create(null, TargetAdapter.class));
        assertNull(AdapterFactory.create(new Target(), MissingAdapter.class));
    }

    @Test
    void nameStoreKeepsAnImmutableResolutionSnapshot() {
        Map<String, String> names = new HashMap<>(Map.of("counter", "oldCounter"));
        Patch.NameStore.put("test.names", names);
        names.put("counter", "changed");
        assertEquals("oldCounter", Patch.NameStore.get("test.names").get("counter"));
        assertThrows(UnsupportedOperationException.class,
                () -> Patch.NameStore.get("test.names").put("new", "value"));
    }
}
