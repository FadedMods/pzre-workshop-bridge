package zombie.network;

import java.io.IOException;
import java.nio.BufferUnderflowException;
import se.krka.kahlua.vm.KahluaTable;
import zombie.Lua.LuaEventManager;
import zombie.Lua.LuaManager;
import zombie.core.network.ByteBufferReader;
import zombie.iso.IsoDirections;

public final class GameClient {
    private GameClient() {}

    public static final GameClient instance = new GameClient();
    public static volatile boolean client;

    /** Reflects a connection lifecycle owned by the native engine. */
    public static void setClient(boolean connected) {
        if (connected == client) return;
        if (connected) instance.init();
        else instance.doDisconnect("Native world disconnected");
    }

    public void init() { client = true; }
    public void doDisconnect(String reason) { client = false; }

    static void receiveClientCommand(ByteBufferReader reader, short packetType) {
        final String module;
        final String command;
        final KahluaTable arguments;
        try {
            module = reader.getUTF();
            command = reader.getUTF();
            arguments = reader.getBoolean() ? readCommandTable(reader, 0) : null;
        } catch (IOException | BufferUnderflowException | NegativeArraySizeException | IndexOutOfBoundsException malformed) {
            System.err.println("Invalid stock server command: " + malformed.getMessage());
            return;
        }
        LuaEventManager.triggerEvent("OnServerCommand", module, command, arguments);
    }

    private static KahluaTable readCommandTable(ByteBufferReader reader, int depth) throws IOException {
        int entries = reader.getInt();
        if (depth > 32 || entries < 0 || entries > reader.remaining() / 2)
            throw new IOException("Invalid server command table size or depth");
        KahluaTable table = LuaManager.platform.newTable();
        for (int index = 0; index < entries; index++)
            table.rawset(readCommandValue(reader, depth), readCommandValue(reader, depth));
        return table;
    }

    private static Object readCommandValue(ByteBufferReader reader, int depth) throws IOException {
        int type = reader.getByte();
        return switch (type) {
            case 0 -> reader.getUTF();
            case 1 -> reader.getDouble();
            case 2 -> readCommandTable(reader, depth + 1);
            case 3 -> reader.getBoolean();
            case 5 -> reader.getEnum(IsoDirections.class);
            default -> throw new IOException("Unsupported stock server command value type " + type);
        };
    }

    public static java.util.HashMap IDToPlayerMap = new java.util.HashMap();
    public java.util.ArrayList serverMods;
}
