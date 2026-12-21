package pzre.bridge;

import java.io.IOException;
import java.lang.ref.Cleaner;
import java.util.Map;
import java.util.Objects;
import se.krka.kahlua.j2se.KahluaTableImpl;
import se.krka.kahlua.stdlib.BaseLib;
import se.krka.kahlua.stdlib.StringLib;
import se.krka.kahlua.stdlib.TableLib;
import se.krka.kahlua.vm.JavaFunction;
import se.krka.kahlua.vm.KahluaTable;
import se.krka.kahlua.vm.KahluaTableIterator;
import se.krka.kahlua.vm.LuaCallFrame;
import se.krka.kahlua.vm.LuaClosure;
import zombie.Lua.LuaManager;
import zombie.ai.states.animals.AnimalWalkState;
import zombie.characters.animals.IsoAnimal;
import zombie.iso.IsoCell;
import zombie.iso.IsoGridSquare;

/** Access to Lua values during the native Lua call or current world callback. */
public final class NativeLua {
    private static void playerButtons(int mask) {
        var player = NativeActors.playerInstance();
        if (player != null) player.getCharacterInputComponent().sample(mask);
    }
    private NativeLua() {}

    /** An explicit Java export that accepts typed live game objects from Lua. */
    public interface ExportedFunction extends JavaFunction {}

    private static JavaFunction findObjectMethod(Object receiver, String name) {
        return LuaManager.exposer.findInstanceMethod(receiver, name);
    }

    private static Object liveSquare(long world, int x, int y, int z) {
        var cell = IsoCell.getInstance();
        var square = cell == null ? null : cell.getGridSquare(x, y, z);
        return square != null && square.nativeWorldRevision() == world ? square : null;
    }

    private static int[] squareCoordinates(long world, Object value) {
        if (!(value instanceof IsoGridSquare square) || square.nativeWorldRevision() != world || square.getCell() == null)
            return null;
        return new int[] {square.getX(), square.getY(), square.getZ()};
    }

    public record AnimalState(int id, String type, String name, int age, int stageAge,
            float x, float y, float z, float health, float size, float forwardX, float forwardY, float weight, float stress,
            float trailerBaseSize,
            boolean active, boolean moving, boolean running, boolean wild, boolean female, boolean baby,
            boolean movementBlocked, boolean pathQueued, boolean pathFailed, boolean fleeZombies) {}

    private record ReleasedReference(long token) implements Runnable {
        private static final Cleaner cleaner = Cleaner.create();
        @Override public void run() { releaseWorldReference(token); }
    }

    public static class Reference {
        private final long token;

        private Reference() {
            token = createTableReference(this);
            retainUntilCollected();
        }

        protected Reference(long token) {
            this.token = token;
            retainUntilCollected();
        }

        private void retainUntilCollected() {
            if (token >= 0)
                return;
            try {
                ReleasedReference.cleaner.register(this, new ReleasedReference(token));
            } catch (RuntimeException | Error failure) {
                releaseWorldReference(token);
                throw failure;
            }
        }
    }

    /** The symbol of an original function in the native Lua standard library. */
    public abstract static class StockFunction implements JavaFunction {
        private final String symbol;

        protected StockFunction(String symbol) {
            this.symbol = symbol;
        }

        @Override
        public final int call(LuaCallFrame frame, int argumentCount) {
            Object[] arguments = new Object[argumentCount];
            for (int index = 0; index < argumentCount; index++) {
                arguments[index] = frame.get(index);
            }
            Object[] result = protectedCall(frame.getEnvironment(), this, arguments);
            if (!Boolean.TRUE.equals(result[0]))
                throw new IllegalStateException(String.valueOf(result[1]));
            for (int index = 1; index < result.length; index++) {
                frame.push(result[index]);
            }
            return result.length - 1;
        }
    }

    private static JavaFunction stockFunction(String symbol) {
        return switch (symbol) {
            case "pairs" -> TableLib.bridgePairs();
            case "tonumber", "tostring" -> BaseLib.bridgeFunction(symbol);
            case "string.match", "string.find" -> StringLib.bridgeFunction(symbol.substring("string.".length()));
            default -> throw new IllegalArgumentException("Unknown Lua library function " + symbol);
        };
    }

    public abstract static class Table extends Reference implements KahluaTable {
        protected Table(long token) {
            super(token);
        }

        protected Table(Map<Object, Object> entries) {
            super();
            Objects.requireNonNull(entries, "entries").forEach((key, value) -> write(this, key, value));
        }

        protected final KahluaTableImpl rewrite() { return getRewrite(this); }
        protected final void rewrite(KahluaTableImpl replacement) { setRewrite(this, replacement); }

        @Override public Object rawget(Object key) { return read(this, key); }
        @Override public KahluaTable getMetatable() { return NativeLua.getMetatable(this); }
        @Override public void setMetatable(KahluaTable table) { NativeLua.setMetatable(this, table); }
        @Override public void rawset(Object key, Object value) { write(this, key, value); }
        @Override public Object rawget(int key) { return rawget(Integer.valueOf(key)); }
        @Override public void rawset(int key, Object value) { rawset(Integer.valueOf(key), value); }
        @Override public int len() { return length(this); }
        @Override public int size() { return NativeLua.size(this, false); }
        @Override public boolean isEmpty() { return NativeLua.size(this, true) == 0; }
        @Override public void wipe() { NativeLua.wipe(this); }
        @Override public KahluaTableIterator iterator() { return new TableIterator(this, snapshotKeys(this)); }
    }

    private static final class TableIterator implements KahluaTableIterator {
        private final Table source;
        private final Table keys;
        private final Object[] entry = new Object[2];
        private int index;

        TableIterator(Table source, Table keys) {
            this.source = source;
            this.keys = keys;
        }

        @Override
        public boolean advance() {
            if (index < 0)
                return false;
            index = NativeLua.advance(source, keys, index, entry);
            if (index < 0) {
                entry[0] = null;
                entry[1] = null;
                return false;
            }
            return true;
        }

        @Override public Object getKey() { return entry[0]; }
        @Override public Object getValue() { return entry[1]; }

        @Override
        public int call(LuaCallFrame frame, int argumentCount) {
            return advance() ? frame.push(getKey(), getValue()) : 0;
        }
    }

    private static void initialize() {
        LuaManager.init();
    }

    private static Object load(String path) {
        return LuaManager.RunLua(path);
    }

    private static Object[] invoke(JavaFunction function, Object[] arguments) {
        var frame = new LuaCallFrame(arguments);
        return frame.results(function.call(frame, arguments.length));
    }

    private static void walkAnimal(IsoAnimal animal) {
        animal.getBehavior().update();
        animal.update();
        AnimalWalkState.instance().execute(animal);
    }

    public static native Object evaluate(String path);
    public static native LuaClosure compile(String source, String chunkName, KahluaTable environment) throws IOException;
    public static native AnimalState animalState(Reference animal);
    public static native KahluaTable animalModData(Reference animal);
    public static native void setAnimalDirection(Reference animal, float x, float y);
    public static native void setAnimalPath(Reference animal, int x, int y, int z);
    public static native void setAnimalMovementBlocked(Reference animal, boolean blocked);
    public static native void setAnimalRunning(Reference animal, boolean running);
    public static native void advanceAnimalWalk(Reference animal);
    public static native void stepAnimalPath(Reference animal);
    public static native Object[] protectedCall(KahluaTable environment, Object function, Object[] arguments);
    public static native KahluaTable globals();
    public static native KahluaTable newTable();
    public static native KahluaTable playerModData(long revision);
    public static native Object[] playerActionHands(long revision);
    public static native KahluaTable survivorModData(long revision, long id);
    public static native void adoptSurvivorModData(long revision, long id, KahluaTable table);
    public static native KahluaTable itemModData(long revision, int item);
    public static native boolean hasItemModData(long revision, int item);
    public static native void adoptItemModData(long revision, int item, KahluaTable table);
    public static native KahluaTable tileObjectModData(long revision, int x, int y, int z, int sprite,
                                                     int occurrence, String name, boolean create);
    static native KahluaTable zombieModData(long revision, int id);
    static native void restoreZombieModData(long revision, int id, byte[] saved);
    static native void forgetZombieModData(long revision, int id);
    public static native byte[] saveObjectModData(KahluaTable table);
    public static native KahluaTable loadObjectModData(byte[] payload);

    public static KahluaTable globalModData(String name) { return accessGlobalModData(name, 0); }
    public static KahluaTable getOrCreateGlobalModData(String name) { return accessGlobalModData(name, 1); }
    public static KahluaTable createGlobalModData(String name) { return accessGlobalModData(name, 2); }
    public static KahluaTable removeGlobalModData(String name) { return accessGlobalModData(name, 3); }
    public static void addGlobalModData(String name, KahluaTable table) {
        if (!(table instanceof Table nativeTable))
            throw new IllegalArgumentException("GlobalModData requires a live native Lua table");
        putGlobalModData(name, nativeTable);
    }

    public static native String[] globalModDataNames();
    public static native void saveGlobalModData() throws java.io.IOException;
    private static native KahluaTable accessGlobalModData(String name, int operation);
    private static native void putGlobalModData(String name, Table table);
    private static native long createTableReference(Reference table);
    private static native void releaseWorldReference(long token);
    private static native Object read(Reference table, Object key);
    private static native KahluaTableImpl getRewrite(Reference table);
    private static native void setRewrite(Reference table, KahluaTableImpl replacement);
    private static native KahluaTable getMetatable(Reference table);
    private static native void setMetatable(Reference table, KahluaTable metatable);
    private static native void write(Reference table, Object key, Object value);
    private static native int length(Reference table);
    private static native int size(Reference table, boolean checkEmpty);
    private static native void wipe(Reference table);
    private static native Table snapshotKeys(Reference table);
    private static native int advance(Reference table, Reference keys, int previous, Object[] entry);
}
