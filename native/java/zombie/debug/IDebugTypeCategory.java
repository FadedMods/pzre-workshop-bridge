package zombie.debug;

/** Bridge-provided stock surface for the PZ:RE fork (generated from stock signatures). */
public interface IDebugTypeCategory {
    zombie.debug.DebugType getParentDebugType();
    java.lang.Class getEntryClass();
    java.lang.Object[] values();
    default java.lang.Object[] enabledValues() { return null; }
    java.lang.Object valueOf(java.lang.String p0);
    java.lang.String nameOf(java.lang.Object p0);
    void setLogEnabled(java.lang.Object p0, boolean p1);
    default void setLogEnabled(java.util.function.BiFunction p0, java.lang.Object p1, boolean p2) {  }
    default void setLogsEnabled(java.util.function.Predicate p0) {  }
    boolean isLogEnabled(java.lang.Object p0);
    default java.lang.Object tryCastToEntry(java.lang.Object p0) { return null; }
    default boolean isEntryObjectEnabled(zombie.debug.IDebugTypeCategoryEntry p0) { return false; }
    default java.lang.String nameOfEntryObject(java.lang.Object p0) { return null; }
}
