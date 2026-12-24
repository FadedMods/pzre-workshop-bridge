package me.zed_0xff.zombie_buddy;

import com.fadedmods.fjl.api.LoaderConstants;
import com.fadedmods.fjl.core.compat.zombiebuddy.ZombieBuddyMetadata;
import com.fadedmods.fjl.core.compat.zombiebuddy.ZombieBuddyRuntime;
import com.fadedmods.fjl.core.compat.zombiebuddy.ZombieBuddyLuaStatus;
import java.util.List;

/** Identifies FJL as the provider while honoring the supported upstream API version range. */
@Exposer.LuaClass
public final class ZombieBuddy {
    private ZombieBuddy() {}
    public static String getVersion() { return ZombieBuddyMetadata.COMPAT_VERSION; }
    public static String getFullVersionString() { return "FJL " + LoaderConstants.VERSION + " (ZombieBuddy API subset " + getVersion() + ")"; }
    public static String getProvider() { return "Faded's Java Loader"; }
    public static String getPolicy() { return "enabled-mods"; }
    public static List<String> getActiveJavaMods() { return ZombieBuddyRuntime.getActiveModIds(); }
    /** Lua binds this table-returning method to getActiveJavaMods, preserving the Java List ABI. */
    public static Object getActiveJavaModsTable() { return ZombieBuddyLuaStatus.activeMods(); }
    public static Object getJavaModStatus(String modId) { return ZombieBuddyLuaStatus.modStatus(modId); }
}
