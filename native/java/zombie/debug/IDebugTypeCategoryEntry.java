package zombie.debug;

/** Bridge-provided stock surface for the PZ:RE fork (generated from stock signatures). */
public interface IDebugTypeCategoryEntry {
    void setLogEnabled(boolean p0);
    boolean isLogEnabled();
    zombie.debug.DebugType getParentDebugType();
    java.lang.String getPrefixedFormat(java.lang.Object p0);
    zombie.debug.DebugLogStream getLogStream();
    void println(java.lang.Object p0);
    void println(java.lang.String p0, java.lang.Object[] p1);
    void trace(java.lang.Object p0);
    void trace(java.lang.String p0, java.lang.Object[] p1);
    void debugln(java.lang.Object p0);
    void debugln(java.lang.String p0, java.lang.Object[] p1);
    void noise(java.lang.Object p0);
    void noise(java.lang.String p0, java.lang.Object[] p1);
    void warn(java.lang.Object p0);
    void warn(java.lang.String p0, java.lang.Object[] p1);
    void error(java.lang.Object p0);
    void error(java.lang.String p0, java.lang.Object[] p1);
}
