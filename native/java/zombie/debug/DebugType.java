package zombie.debug;

/** Bridge-provided stock surface for the PZ:RE fork (generated from stock signatures). */
public enum DebugType {
    General, Packet, NetworkFileDebug, Network, ZNet, DetailedInfo, Lua, LuaObject, GameOption, Mod, Sound, Zombie, Combat, Objects, Fireplace, Radio, MapLoading, Clothing, Animation, AnimationDetailed, AnimationLayers, Asset, Script, Shader, Sprite, Input, Recipe, ActionSystem, ActionSystemEvents, IsoRegion, FileIO, Multiplayer, Damage, Death, Discord, Statistic, Vehicle, VehicleHit, Voice, Checksum, Animal, ItemPicker, CraftLogic, Action, Entity, Lightning, Grapple, ExitDebug, BodyDamage, Xml, Physics, Ballistics, Ragdoll, PZBullet, ModelManager, LoadAnimation, Zone, WorldGen, Foraging, Saving, Fluid, Energy, Translation, Moveable, Basement, FallDamage, ImGui, CharacterTrait, ISUI, ISUIStackTrace, FaceLocationFix, Context, ClientCommand, VehicleClientCommand, Helicopter, AnimationRecorder, Default;
    public void setOrWith(zombie.debug.DebugType p0) {  }
    public zombie.debug.DebugType getOrWith() { return null; }
    public zombie.debug.IDebugTypeCategory getSubCategory() { return null; }
    public zombie.debug.DebugType getCategoryEntryParentDebugType(java.lang.Class p0) { return null; }
    public boolean isSubEnabled(zombie.debug.IDebugTypeCategoryEntry p0) { return false; }
    public boolean isEnabled() { return false; }
    public boolean isEnabled(zombie.debug.LogSeverity p0) { return false; }
    public boolean isLogToOutEnabled(zombie.debug.LogSeverity p0) { return false; }
    public boolean isLogToLogFilesEnabled(zombie.debug.LogSeverity p0) { return false; }
    public boolean isLogToARFEnabled(zombie.debug.LogSeverity p0) { return false; }
    public boolean isLogEnabledBase(zombie.debug.LogSeverity p0) { return false; }
    public boolean isLogEnabledOrWith(zombie.debug.LogSeverity p0) { return false; }
    public zombie.debug.DebugLogStream getLogStream() { return null; }
    public java.lang.String formatLogStringForConsole(zombie.debug.DebugType p0, zombie.debug.LogSeverity p1, java.lang.String p2, java.lang.Object p3) { return null; }
    public void setLogSeverity(zombie.debug.LogSeverity p0) {  }
    public zombie.debug.LogSeverity getLogSeverity() { return null; }
    public zombie.debug.IDebugLogFormatter getFormatter() { return null; }
    public void print(boolean p0) {  }
    public void print(char p0) {  }
    public void print(int p0) {  }
    public void print(long p0) {  }
    public void print(float p0) {  }
    public void print(double p0) {  }
    public void print(java.lang.String p0) {  }
    public void print(java.lang.Object p0) {  }
    public java.io.PrintStream printf(java.lang.String p0, java.lang.Object[] p1) { return null; }
    public void println() {  }
    public void println(boolean p0) {  }
    public void println(char p0) {  }
    public void println(int p0) {  }
    public void println(long p0) {  }
    public void println(float p0) {  }
    public void println(double p0) {  }
    public void println(char[] p0) {  }
    public void println(java.lang.String p0) {  }
    public void println(java.lang.Object p0) {  }
    public void println(java.lang.String p0, java.lang.Object[] p1) {  }
    public void trace(java.lang.Object p0) {  }
    public void trace(java.lang.String p0, java.lang.Object[] p1) {  }
    public void debugln(java.util.function.Supplier p0) {  }
    public void debugln(java.lang.Object p0) {  }
    public void debugln(java.lang.String p0, java.lang.Object[] p1) {  }
    public void debugOnceln(java.lang.Object p0) {  }
    public void debugOnceln(java.lang.String p0, java.lang.Object[] p1) {  }
    public void noise(java.lang.Object p0) {  }
    public void noise(java.lang.String p0, java.lang.Object[] p1) {  }
    public void warn(java.lang.Object p0) {  }
    public void warn(java.lang.String p0, java.lang.Object[] p1) {  }
    public void warnOnce(java.lang.Object p0) {  }
    public void warnOnce(java.lang.String p0, java.lang.Object[] p1) {  }
    public void error(java.lang.Object p0) {  }
    public void error(java.lang.String p0, java.lang.Object[] p1) {  }
    public void write(zombie.debug.LogSeverity p0, java.lang.String p1) {  }
    public void routedWrite(int p0, zombie.debug.LogSeverity p1, java.lang.String p2) {  }
    public void printException(java.lang.Throwable p0, zombie.debug.LogSeverity p1) {  }
    public void printException(java.lang.Throwable p0, java.lang.String p1, zombie.debug.LogSeverity p2) {  }
    public void printException(java.lang.Throwable p0, zombie.debug.LogSeverity p1, java.lang.String p2, java.lang.Object[] p3) {  }
    public void printStackTrace() {  }
    public void printStackTrace(java.lang.String p0) {  }
    public void printStackTrace(zombie.debug.LogSeverity p0, int p1, java.lang.String p2, java.lang.Object[] p3) {  }
}
