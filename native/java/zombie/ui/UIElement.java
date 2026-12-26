package zombie.ui;

import java.util.ArrayList;
import se.krka.kahlua.vm.KahluaTable;
import zombie.core.Color;
import zombie.core.textures.Texture;

/**
 * Bridge-provided stock UI element for the PZ:RE fork. Geometry and
 * visibility behave like stock; drawing calls are accepted and dropped
 * because the fork renders UI natively.
 */
public class UIElement implements UIElementInterface {
    public boolean capture;
    public boolean ignoreLossControl;
    public String clickedValue;
    public final ArrayList<UIElement> controls = new ArrayList<>();
    public boolean defaultDraw = true;
    public boolean followGameWorld;
    public float height;
    public UIElement parent;
    public boolean visible = true;
    public float width;
    public double x;
    public double y;
    public KahluaTable table;
    public boolean alwaysBack;
    public boolean scrollChildren;
    public boolean scrollWithParent;
    public boolean anchorTop = true;
    public boolean anchorLeft = true;
    public boolean anchorRight;
    public boolean anchorBottom;
    public int playerContext;
    public boolean alwaysOnTop;
    public int maxDrawHeight;
    private Double xScroll = 0.0;
    private Double yScroll = 0.0;
    private boolean enabled = true;

    public UIElement() {
    }

    public UIElement(double x, double y, double width, double height) {
        this.x = x;
        this.y = y;
        this.width = (float) width;
        this.height = (float) height;
    }

    public void setX(double x) { this.x = x; }
    public void setY(double y) { this.y = y; }
    public void setWidth(double width) { this.width = (float) width; }
    public void setHeight(double height) { this.height = (float) height; }
    public void setVisible(boolean visible) { this.visible = visible; }
    public void setEnabled(boolean enabled) { this.enabled = enabled; }
    public boolean isEnabled() { return enabled; }
    public boolean isReallyVisible() {
        return visible && (parent == null || parent.isReallyVisible());
    }
    public Double getAbsoluteX() {
        return x + (parent == null ? 0.0 : parent.getAbsoluteX());
    }
    public Double getAbsoluteY() {
        return y + (parent == null ? 0.0 : parent.getAbsoluteY());
    }
    public Double getXScroll() { return xScroll; }
    public Double getYScroll() { return yScroll; }
    public void setXScroll(double value) { xScroll = value; }
    public void setYScroll(double value) { yScroll = value; }
    public KahluaTable getTable() { return table; }
    public void setTable(KahluaTable table) { this.table = table; }
    public UIElement getParentElement() { return parent; }
    public void setParent(UIElement parent) { this.parent = parent; }
    public void AddControl(UIElement control) {
        controls.add(control);
        control.parent = this;
    }
    public void RemoveControl(UIElement control) {
        if (controls.remove(control) && control.parent == this) control.parent = null;
    }
    public void clearControls() {
        for (UIElement control : controls) if (control.parent == this) control.parent = null;
        controls.clear();
    }

    /** Unified Bridge UI draw entry points wired directly into PZ:RE's Vulkan UI compositor. */
    public void DrawTexture(Texture texture, double x, double y, double alpha) {
        if (texture == null || alpha <= 0.0) return;
        UIManager.nativeDrawTexture(texture.getName(), getAbsoluteX() + x, getAbsoluteY() + y,
            texture.getWidth(), texture.getHeight(), 1.0, 1.0, 1.0, alpha);
    }
    public void DrawTextureScaled(Texture texture, double x, double y, double width, double height, double alpha) {
        if (texture == null || width <= 0.0 || height <= 0.0 || alpha <= 0.0) return;
        UIManager.nativeDrawTexture(texture.getName(), getAbsoluteX() + x, getAbsoluteY() + y,
            width, height, 1.0, 1.0, 1.0, alpha);
    }
    public void DrawUVSliceTexture(Texture texture, double x, double y, double width, double height,
                                   Color color, double u1, double v1, double u2, double v2) {
        if (texture == null || width <= 0.0 || height <= 0.0) return;
        double r = color != null ? color.r : 1.0;
        double g = color != null ? color.g : 1.0;
        double b = color != null ? color.b : 1.0;
        double a = color != null ? color.a : 1.0;
        if (a <= 0.0) return;
        UIManager.nativeDrawTexture(texture.getName(), getAbsoluteX() + x, getAbsoluteY() + y,
            width, height, r, g, b, a);
    }
    public void DrawTextureScaledColor(Texture texture, double x, double y, double width, double height,
                                       double red, double green, double blue, double alpha) {
        if (width <= 0.0 || height <= 0.0 || alpha <= 0.0) return;
        if (texture == null) {
            UIManager.nativeDrawRect(getAbsoluteX() + x, getAbsoluteY() + y, width, height, red, green, blue, alpha);
            return;
        }
        UIManager.nativeDrawTexture(texture.getName(), getAbsoluteX() + x, getAbsoluteY() + y,
            width, height, red, green, blue, alpha);
    }
    public void DrawRect(double x, double y, double width, double height, double alpha,
                         double red, double green, double blue) {
        if (width <= 0.0 || height <= 0.0 || alpha <= 0.0) return;
        UIManager.nativeDrawRect(getAbsoluteX() + x, getAbsoluteY() + y, width, height, red, green, blue, alpha);
    }
    public void DrawText(UIFont font, String text, double x, double y,
                         double red, double green, double blue, double alpha) {
        if (text == null || text.isEmpty() || alpha <= 0.0) return;
        int sz = font != null ? font.size : 14;
        UIManager.nativeDrawText(sz, getAbsoluteX() + x, getAbsoluteY() + y, text, red, green, blue, alpha);
    }
    public void DrawTextCentre(UIFont font, String text, double x, double y,
                               double red, double green, double blue, double alpha) {
        if (text == null || text.isEmpty() || alpha <= 0.0) return;
        int sz = font != null ? font.size : 14;
        int w = TextManager.instance.MeasureStringX(font != null ? font : UIFont.Small, text);
        UIManager.nativeDrawText(sz, getAbsoluteX() + x - w * 0.5, getAbsoluteY() + y, text, red, green, blue, alpha);
    }
    public void DrawTextRight(UIFont font, String text, double x, double y,
                              double red, double green, double blue, double alpha) {
        if (text == null || text.isEmpty() || alpha <= 0.0) return;
        int sz = font != null ? font.size : 14;
        int w = TextManager.instance.MeasureStringX(font != null ? font : UIFont.Small, text);
        UIManager.nativeDrawText(sz, getAbsoluteX() + x - w, getAbsoluteY() + y, text, red, green, blue, alpha);
    }

    @Override public Boolean isIgnoreLossControl() { return ignoreLossControl; }
    @Override public Boolean isFollowGameWorld() { return followGameWorld; }
    @Override public Boolean isDefaultDraw() { return defaultDraw; }
    @Override public void render() { }
    @Override public Boolean isVisible() { return visible; }
    @Override public Boolean isCapture() { return capture; }
    @Override public boolean isModalVisible() { return false; }
    @Override public Double getMaxDrawHeight() { return (double) maxDrawHeight; }
    @Override public Double getX() { return x; }
    @Override public Double getY() { return y; }
    @Override public Double getWidth() { return (double) width; }
    @Override public Double getHeight() { return (double) height; }
    @Override public boolean isOverElement(double px, double py) {
        return px >= getAbsoluteX() && px < getAbsoluteX() + width
            && py >= getAbsoluteY() && py < getAbsoluteY() + height;
    }
    @Override public UIElementInterface getParent() { return parent; }
    @Override public boolean onConsumeMouseButtonDown(int button, double px, double py) { return false; }
    @Override public boolean onConsumeMouseButtonUp(int button, double px, double py) { return false; }
    @Override public void onMouseButtonDownOutside(int button, double px, double py) { }
    @Override public void onMouseButtonUpOutside(int button, double px, double py) { }
    @Override public Boolean onConsumeMouseWheel(double amount, double px, double py) { return false; }
    @Override public Boolean isPointOver(double px, double py) { return isOverElement(px, py); }
    @Override public Boolean onConsumeMouseMove(double dx, double dy, double px, double py) { return false; }
    @Override public void onExtendMouseMoveOutside(double dx, double dy, double px, double py) { }
    @Override public void update() { }
    @Override public Boolean isMouseOver() { return false; }
    @Override public boolean isWantKeyEvents() { return false; }
    @Override public boolean onConsumeKeyPress(int key) { return false; }
    @Override public boolean onConsumeKeyRepeat(int key) { return false; }
    @Override public boolean onConsumeKeyRelease(int key) { return false; }
    @Override public boolean isForceCursorVisible() { return false; }
    @Override public int getRenderThisPlayerOnly() { return -1; }
    @Override public boolean isAlwaysOnTop() { return alwaysOnTop; }
    @Override public boolean isBackMost() { return alwaysBack; }
}
