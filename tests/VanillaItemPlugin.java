package bridgeprobe.vanilla;

import com.fadedmods.fjl.api.FJLContext;
import com.fadedmods.fjl.api.FJLPlugin;
import com.fadedmods.fjl.api.runtime.FJLRuntime.ValueType;
import java.util.List;
import zombie.Lua.LuaManager.GlobalObject;
import zombie.scripting.ScriptManager;
import zombie.scripting.objects.Item;

/** Compiled against vanilla Project Zomboid and FJL for the bridge regression. */
public final class VanillaItemPlugin implements FJLPlugin {
    @Override
    public void onLoad(FJLContext context) {
        ScriptManager scripts = ScriptManager.instance;
        Item hammer = scripts.FindItem("Base.Hammer", false);
        if (scripts != GlobalObject.getScriptManager() || !GlobalObject.getAllItems().contains(hammer)
                || !GlobalObject.getActivatedMods().containsAll(List.of("PZRELuaRuntimeExample", "PZREVanillaApiProbe")))
            throw new IllegalStateException("Vanilla LuaManager globals could not see the native runtime profile");
        if (hammer == null || hammer != scripts.getItem("Hammer") || !scripts.getAllItems().contains(hammer)
                || scripts.FindItem("Hammer", false) != null || scripts.getItem("BridgeMissingItem") != null
                || !hammer.getFullName().equals("Base.Hammer") || !hammer.getName().equals("Hammer")
                || !hammer.getModuleName().equals("Base") || Math.abs(hammer.getActualWeight() - 0.37f) > 0.0001f)
            throw new IllegalStateException("Vanilla ScriptManager item contract failed");
        hammer.DoParam(" weight ", "0.29");
        var runtime = context.getRuntime();
        runtime.export("echoScalar", List.of(ValueType.STRING, ValueType.BOOLEAN, ValueType.NUMBER), args -> {
            if (!Boolean.TRUE.equals(args.get(1)) || ((Number) args.get(2)).doubleValue() != 1.125)
                throw new IllegalArgumentException("Unexpected primitive values at the export boundary");
            return args.get(0);
        });
        System.out.println("FJL called vanilla ScriptManager and edited the native item");
    }
}
