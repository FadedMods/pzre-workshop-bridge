package zombie.ui;

public final class TextManager {
    public static final TextManager instance = new TextManager();

    public void DrawString(UIFont font, double x, double y, String text,
                           double red, double green, double blue, double alpha) {
        if (text == null || text.isEmpty()) return;
        drawMenuText(font.size, x, y, text, red, green, blue, alpha);
    }

    public void DrawString(UIFont font, double x, double y, double zoom, String text,
                           double red, double green, double blue, double alpha) {
        if (text == null || text.isEmpty()) return;
        drawMenuText((int) Math.round(font.size * zoom), x, y, text, red, green, blue, alpha);
    }

    /** Approximate stock advance: the fork rasterizes text natively. */
    public int MeasureStringX(UIFont font, String text) {
        if (text == null) return 0;
        return (int) Math.ceil(text.length() * font.size * 0.52);
    }

    public int getFontHeight(UIFont font) {
        return font.size + 4;
    }

    private static native void drawMenuText(int fontSize, double x, double y, String text,
                                             double red, double green, double blue, double alpha);
}
