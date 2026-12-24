package zombie.debug;

/** Bridge-provided stock surface for the PZ:RE fork (generated from stock signatures). */
public enum LogSeverity {
    Trace, Noise, Debug, General, Warning, Error, Off, All;
    public boolean isLogEnabled(zombie.debug.LogSeverity p0) { return false; }
    public java.util.ArrayList getValueList() { return null; }
    public boolean isName(java.lang.String p0) { return false; }
}
