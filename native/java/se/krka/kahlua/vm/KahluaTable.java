package se.krka.kahlua.vm;

public interface KahluaTable {
    void setMetatable(KahluaTable metatable);
    KahluaTable getMetatable();
    void rawset(Object key, Object value);
    Object rawget(Object key);
    void rawset(int key, Object value);
    Object rawget(int key);
    int len();
    KahluaTableIterator iterator();
    int size();
    boolean isEmpty();
    void wipe();
}
