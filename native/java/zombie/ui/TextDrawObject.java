package zombie.ui;

import java.util.ArrayList;

/** Bridge-provided stock batched text draw object for the PZ:RE fork. */
public final class TextDrawObject {
    private final ArrayList<String> lines = new ArrayList<>();
    private int width;
    private int height;
    private int maxCharsLine = 60;
    private UIFont defaultFontEnum = UIFont.Small;
    private String original = "";
    private boolean enabled = true;

    public TextDrawObject() {
    }

    public TextDrawObject(int width, int height, int maxCharsLine, boolean equalizeLineHeights) {
        this.width = width;
        this.height = height;
        this.maxCharsLine = maxCharsLine;
    }

    public TextDrawObject(int width, int height, int maxCharsLine, boolean equalizeLineHeights,
                          boolean allowImages, boolean allowColors, boolean allowFonts,
                          boolean allowBbcode, boolean allowLineBreaks) {
        this(width, height, maxCharsLine, equalizeLineHeights);
    }

    public void setEnabled(boolean enabled) { this.enabled = enabled; }
    public boolean getEnabled() { return enabled; }
    public void setMaxCharsLine(int maxCharsLine) { this.maxCharsLine = maxCharsLine; }
    public void setText(String text) {
        original = text == null ? "" : text;
        lines.clear();
        if (!original.isEmpty()) lines.add(original);
    }
    public String getText() { return original; }
    public void AddBatchedDraw(double x, double y, boolean centered, float alpha) { }
    public int getHeight() { return height; }
    public int getWidth() { return width; }
    public void setWidth(int width) { this.width = width; }
    public void setHeight(int height) { this.height = height; }
}
