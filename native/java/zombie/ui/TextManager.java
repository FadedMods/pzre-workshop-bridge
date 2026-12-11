package zombie.ui;

public final class TextManager {
    public static final TextManager instance = new TextManager();

    public void DrawString(UIFont font, double x, double y, String text,
                           double red, double green, double blue, double alpha) {
        if (text == null || text.isEmpty()) return;
        drawMenuText(font.size, x, y, text, red, green, blue, alpha);
    }

    private static native void drawMenuText(int fontSize, double x, double y, String text,
                                             double red, double green, double blue, double alpha);
}
