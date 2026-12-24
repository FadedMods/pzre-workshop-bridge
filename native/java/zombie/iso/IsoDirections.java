package zombie.iso;

public enum IsoDirections {
    N(0, -1), NW(-1, -1), W(-1, 0), SW(-1, 1), S(0, 1), SE(1, 1), E(1, 0), NE(1, -1);

    private static final IsoDirections[] DIRECTIONS = values();
    private final float x;
    private final float y;

    IsoDirections(int dx, int dy) {
        float length = (float) Math.hypot(dx, dy);
        x = dx / length;
        y = dy / length;
    }

    public static IsoDirections fromIndex(int index) { return DIRECTIONS[index & 7]; }

    public static IsoDirections fromAngle(float x, float y) {
        if (x == 0 && y == 0) return S;
        float best = Float.NEGATIVE_INFINITY;
        IsoDirections result = S;
        for (IsoDirections direction : DIRECTIONS) {
            float dot = x * direction.x + y * direction.y;
            if (dot > best) {
                best = dot;
                result = direction;
            }
        }
        return result;
    }

    public Vector2 ToVector() {
        return new Vector2(x, y);
    }

    public int dx() { return 0; }
    public int dy() { return 0; }
}
