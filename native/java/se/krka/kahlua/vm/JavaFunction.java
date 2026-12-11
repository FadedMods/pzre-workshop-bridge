package se.krka.kahlua.vm;

@FunctionalInterface
public interface JavaFunction {
    int call(LuaCallFrame frame, int argumentCount);
}
