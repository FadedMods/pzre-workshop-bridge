package zombie.gameStates;

import zombie.core.Core;
import zombie.ui.TextManager;
import zombie.ui.UIFont;

public final class MainScreenState {
    private static final MainScreenState instance = new MainScreenState();

    public static void finishNativeBackground() {
        instance.renderBackground();
    }

    private void renderBackground() {
        // The native menu has drawn its background when this Java patch target is reached.
        // PZ:RE branding: a bloody ":RE" suffix right after the stock logo.
        try {
            Core core = Core.getInstance();
            if (core == null) return;
            double scale = core.getScreenWidth() / 1920.0;
            if (scale <= 0) return;
            TextManager text = TextManager.instance;
            double x = 756 * scale;
            double y = 196 * scale;
            double zoom = 4.4 * scale;
            double drip = 46 * zoom * 0.52;
            // Blood layer first (shifted down so it drips below), bone-white on top.
            text.DrawString(UIFont.Title, x, y + drip, zoom, ":RE", 0.62, 0.05, 0.06, 1.0);
            text.DrawString(UIFont.Title, x, y, zoom, ":RE", 0.93, 0.92, 0.88, 1.0);
        } catch (Throwable ignored) {
            // Branding must never break the menu.
        }
    }
}
