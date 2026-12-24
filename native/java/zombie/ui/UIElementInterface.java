package zombie.ui;

/** Stock UI element contract, provided by the bridge for the PZ:RE fork. */
public interface UIElementInterface {
    Boolean isIgnoreLossControl();
    Boolean isFollowGameWorld();
    Boolean isDefaultDraw();
    void render();
    Boolean isVisible();
    Boolean isCapture();
    boolean isModalVisible();
    Double getMaxDrawHeight();
    Double getX();
    Double getY();
    Double getWidth();
    Double getHeight();
    boolean isOverElement(double x, double y);
    UIElementInterface getParent();
    boolean onConsumeMouseButtonDown(int button, double x, double y);
    boolean onConsumeMouseButtonUp(int button, double x, double y);
    void onMouseButtonDownOutside(int button, double x, double y);
    void onMouseButtonUpOutside(int button, double x, double y);
    Boolean onConsumeMouseWheel(double amount, double x, double y);
    Boolean isPointOver(double x, double y);
    Boolean onConsumeMouseMove(double dx, double dy, double x, double y);
    void onExtendMouseMoveOutside(double dx, double dy, double x, double y);
    void update();
    Boolean isMouseOver();
    boolean isWantKeyEvents();
    boolean onConsumeKeyPress(int key);
    boolean onConsumeKeyRepeat(int key);
    boolean onConsumeKeyRelease(int key);
    boolean isForceCursorVisible();
    int getRenderThisPlayerOnly();
    boolean isAlwaysOnTop();
    boolean isBackMost();
}
