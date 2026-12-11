package zombie.world.moddata;

import java.util.Collections;
import java.util.List;
import java.util.UUID;
import pzre.bridge.NativeLua;
import se.krka.kahlua.vm.KahluaTable;
import zombie.core.network.ByteBufferReader;
import zombie.network.IConnection;

/** The named Lua tables owned by the current fork world. */
public final class GlobalModData {
    public static GlobalModData instance = new GlobalModData();

    public void collectTableNames(List<String> destination) {
        String[] names = NativeLua.globalModDataNames();
        destination.clear();
        Collections.addAll(destination, names);
    }

    public boolean exists(String tag) { return get(tag) != null; }
    public KahluaTable get(String tag) { return tag == null ? null : NativeLua.globalModData(tag); }
    public KahluaTable getOrCreate(String tag) { return NativeLua.getOrCreateGlobalModData(tag); }
    public KahluaTable create(String tag) { return NativeLua.createGlobalModData(tag); }
    public KahluaTable remove(String tag) { return tag == null ? null : NativeLua.removeGlobalModData(tag); }
    public void add(String tag, KahluaTable data) { NativeLua.addGlobalModData(tag, data); }
    public void save() throws java.io.IOException { NativeLua.saveGlobalModData(); }
    public void transmit(String tag) {}
    public void request(String tag) {}
    public void receiveRequest(ByteBufferReader reader, IConnection connection) {}

    public String create() {
        String tag = UUID.randomUUID().toString();
        create(tag);
        return tag;
    }
}
