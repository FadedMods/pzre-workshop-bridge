package pzre.bridge;

import java.util.List;
import java.util.function.Function;
import se.krka.kahlua.vm.JavaFunction;
import se.krka.kahlua.vm.KahluaTable;
import se.krka.kahlua.vm.LuaCallFrame;
import zombie.Lua.LuaManager;
import zombie.iso.areas.SafeHouse;
import zombie.network.ServerOptions;

/** Exposes the same vanilla claim registry and server options to game Lua. */
final class SafeHouseLua {
    private SafeHouseLua() {}

    static void publish() {
        var env = LuaManager.env;
        if (env == null) return;
        var safeHouse = NativeLua.newTable();
        safeHouse.rawset("getSafehouseList", (JavaFunction) (frame, count) ->
            frame.push(list(SafeHouse.getSafehouseList(), SafeHouseLua::claim)));
        safeHouse.rawset("getSafeHouse", (JavaFunction) (frame, count) -> frame.push(claim(SafeHouse.getSafeHouse(
            integer(frame, 0), integer(frame, 1), integer(frame, 2), integer(frame, 3)))));
        safeHouse.rawset("addSafeHouse", (JavaFunction) (frame, count) -> frame.push(claim(SafeHouse.addSafeHouse(
            integer(frame, 0), integer(frame, 1), integer(frame, 2), integer(frame, 3), string(frame, 4)))));
        safeHouse.rawset("allowLootAt", (JavaFunction) (frame, count) -> frame.push(NativeTransactions.allowLootAt(
            integer(frame, 0), integer(frame, 1), integer(frame, 2))));
        env.rawset("SafeHouse", safeHouse);

        env.rawset("getServerOptions", (JavaFunction) (frame, count) -> {
            var options = NativeLua.newTable();
            options.rawset("getBoolean", (JavaFunction) (call, arguments) ->
                call.push(ServerOptions.getInstance().getBoolean(string(call, 1))));
            options.rawset("putOption", (JavaFunction) (call, arguments) -> {
                ServerOptions.getInstance().putOption(string(call, 1), string(call, 2));
                return 0;
            });
            return frame.push(options);
        });
    }

    private static <T> KahluaTable list(List<T> values, Function<T, Object> convert) {
        var result = NativeLua.newTable();
        result.rawset("size", (JavaFunction) (frame, count) -> frame.push(values.size()));
        result.rawset("isEmpty", (JavaFunction) (frame, count) -> frame.push(values.isEmpty()));
        result.rawset("get", (JavaFunction) (frame, count) -> frame.push(convert.apply(values.get(integer(frame, 1)))));
        return result;
    }

    private static KahluaTable claim(SafeHouse house) {
        if (house == null) return null;
        var result = NativeLua.newTable();
        result.rawset("getX", (JavaFunction) (frame, count) -> frame.push(house.getX()));
        result.rawset("getY", (JavaFunction) (frame, count) -> frame.push(house.getY()));
        result.rawset("getW", (JavaFunction) (frame, count) -> frame.push(house.getW()));
        result.rawset("getH", (JavaFunction) (frame, count) -> frame.push(house.getH()));
        result.rawset("getOwner", (JavaFunction) (frame, count) -> frame.push(house.getOwner()));
        result.rawset("getTitle", (JavaFunction) (frame, count) -> frame.push(house.getTitle()));
        result.rawset("getPlayers", (JavaFunction) (frame, count) -> frame.push(list(house.getPlayers(), name -> name)));
        result.rawset("addPlayer", (JavaFunction) (frame, count) -> {
            house.addPlayer(string(frame, 1));
            return 0;
        });
        result.rawset("removePlayer", (JavaFunction) (frame, count) -> {
            house.removePlayer(string(frame, 1));
            return 0;
        });
        result.rawset("setTitle", (JavaFunction) (frame, count) -> {
            house.setTitle(string(frame, 1));
            return 0;
        });
        result.rawset("remove", (JavaFunction) (frame, count) -> {
            SafeHouse.removeSafeHouse(house);
            return 0;
        });
        return result;
    }

    private static int integer(LuaCallFrame frame, int index) {
        Object value = frame.get(index);
        if (value instanceof Number number && number.doubleValue() == number.intValue()) return number.intValue();
        throw new IllegalArgumentException("Expected an integer");
    }

    private static String string(LuaCallFrame frame, int index) {
        if (frame.get(index) instanceof String value) return value;
        throw new IllegalArgumentException("Expected a string");
    }
}
