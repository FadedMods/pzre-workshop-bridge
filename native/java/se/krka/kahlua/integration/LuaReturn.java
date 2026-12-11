package se.krka.kahlua.integration;

public final class LuaReturn {
    private final Object[] result;

    public LuaReturn(Object[] result) {
        this.result = result;
    }

    public boolean isSuccess() {
        return Boolean.TRUE.equals(result[0]);
    }

    public Object getFirst() {
        return get(0);
    }

    public Object get(int index) {
        return isSuccess() && index >= 0 && index < result.length - 1 ? result[index + 1] : null;
    }

    public String getErrorString() {
        return isSuccess() ? null : String.valueOf(result[1]);
    }
}
