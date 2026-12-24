package pzre.bridge;

import org.lwjglx.opengl.Display;
import zombie.GameWindow;
import zombie.core.Core;
import zombie.core.SpriteRenderer;
import zombie.gameStates.GameLoadingState;
import zombie.gameStates.IngameState;
import zombie.input.ControllerStateCache;
import zombie.input.GameKeyboard;
import zombie.input.KeyboardStateCache;
import zombie.input.Mouse;
import zombie.input.MouseStateCache;
import zombie.iso.IsoCell;
import zombie.iso.IsoWorld;

/**
 * Per-frame Java game-loop driver for ZombieBuddy mods (such as Viewpoint) on PZ:RE.
 * Runs in stock order on the fork's simulation thread with per-stage dormant-on-failure
 * so a misbehaving patch can never stall or crash the native frame.
 */
public final class StockGameLoopDriver {
    private static final int STAGE_GAME_LOADED = 0;
    private static final int STAGE_PLAY_STARTED = 1;
    private static final int STAGE_NATIVE_INPUT = 2;
    private static final int STAGE_KEYS_POLL = 3;
    private static final int STAGE_MOUSE_POLL = 4;
    private static final int STAGE_PADS_POLL = 5;
    private static final int STAGE_MOUSE_UPDATE = 6;
    private static final int STAGE_WORLD_UPDATE = 7;
    private static final int STAGE_INGAME_UPDATE = 8;
    private static final int STAGE_CELL_RENDER = 9;
    private static final int STAGE_INGAME_UI = 10;
    private static final int STAGE_FRAME_READY = 11;
    private static final int STAGE_POST_RENDER = 12;
    private static final int STAGE_DISPLAY_UI = 13;
    private static final int STAGE_DISPLAY_SWAP = 14;
    private static final int STAGE_COUNT = 15;

    private static volatile boolean enabled;
    private static boolean inWorld;
    private static long currentWorld;
    private static final boolean[] dormant = new boolean[STAGE_COUNT];

    private static KeyboardStateCache keyCache;
    private static MouseStateCache mouseCache;
    private static ControllerStateCache padCache;

    private StockGameLoopDriver() {}

    public static void enable() {
        enabled = true;
    }

    public static boolean isEnabled() {
        return enabled;
    }

    public static void frame(boolean playerReady, boolean playing, long world) {
        if (!enabled) return;
        if (!playerReady || !playing || world <= 0) {
            if (inWorld) {
                inWorld = false;
                currentWorld = 0;
                NativeInput.setMouseCapture(false);
                ViewpointRenderBridge.onWorldClosed();
            }
            return;
        }

        GameWindow.gameThread = Thread.currentThread();
        if (IngameState.instance == null) {
            IngameState.instance = new IngameState();
        }
        if (GameWindow.states != null) {
            GameWindow.states.current = IngameState.instance;
        }
        if (keyCache == null) {
            keyCache = new KeyboardStateCache();
            mouseCache = new MouseStateCache();
            padCache = new ControllerStateCache();
        }

        IsoCell.enterWorld(world);
        NativeActors.syncRenderCamera(world);

        if (!inWorld || currentWorld != world) {
            inWorld = true;
            currentWorld = world;
            // Reset per-stage dormancy on a new world entry so transient init issues can recover.
            java.util.Arrays.fill(dormant, false);
            runStage(STAGE_GAME_LOADED, "GameLoadingState.enter", () -> new GameLoadingState().enter());
            runStage(STAGE_PLAY_STARTED, "IngameState.enter", () -> IngameState.instance.enter());
        }

        // 1. Poll native SDL2 input into LWJGLX Keyboard + zombie.input caches
        runStage(STAGE_NATIVE_INPUT, "NativeInput.poll", NativeInput::poll);
        runStage(STAGE_KEYS_POLL, "KeyboardStateCache.poll", () -> keyCache.poll());
        runStage(STAGE_MOUSE_POLL, "MouseStateCache.poll", () -> mouseCache.poll());
        runStage(STAGE_PADS_POLL, "ControllerStateCache.poll", () -> padCache.poll());
        runStage(STAGE_MOUSE_UPDATE, "Mouse.update", () -> {
            Mouse.update();
            GameKeyboard.update();
        });
        logViewpointKeyTransitions();
        feedViewpointMouseLook();

        // 2. Stock simulation/update order
        runStage(STAGE_WORLD_UPDATE, "IsoWorld.update", () -> IsoWorld.instance.update());
        runStage(STAGE_INGAME_UPDATE, "IngameState.update", () -> IngameState.instance.update());

        // 3. Stock world/UI render order
        ViewpointRenderBridge.beginFrame();
        runStage(STAGE_CELL_RENDER, "IsoCell.render", () -> {
            IsoCell cell = IsoCell.getInstance();
            if (cell != null) cell.render();
        });
        runStage(STAGE_INGAME_UI, "IngameState.renderframeui", () -> IngameState.instance.renderframeui());
        runStage(STAGE_FRAME_READY, "Core.DoFrameReady", () -> {
            Core.getInstance().DoFrameReady();
            Core.getInstance().EndFrame();
        });
        runStage(STAGE_POST_RENDER, "SpriteRenderer.postRender", () -> SpriteRenderer.instance.postRender());
        runStage(STAGE_DISPLAY_UI, "Display.imguiEndFrame", Display::imguiEndFrame);
        runStage(STAGE_DISPLAY_SWAP, "Display.update", () -> {
            boolean uiOpen = isViewpointSettingsShown() || isViewpointOnboardingShown();
            ViewpointRenderBridge.beginOverlayPass(uiOpen);
            boolean drewUi = false;
            try {
                Display.update(false);
                drewUi = uiOpen || isViewpointOverlayShown();
            } finally {
                ViewpointRenderBridge.endOverlayPass(drewUi);
            }
        });
        ViewpointRenderBridge.endFrame();
        tickFps();
    }

    private static java.lang.reflect.Method settingsShownMethod;
    private static java.lang.reflect.Method onboardingShownMethod;
    private static java.lang.reflect.Method overlaysAnyMethod;
    private static java.lang.reflect.Method perfOverlayModeMethod;
    private static java.lang.reflect.Field lookWantCaptureField;
    private static java.lang.reflect.Field lookYawField;
    private static java.lang.reflect.Field lookPitchField;
    private static java.lang.reflect.Field viewEnabledField;
    private static boolean settingsShownResolved;
    private static boolean lastViewEnabled;
    private static boolean lastSettingsShown;
    private static boolean lastOnboardingShown;
    private static boolean nativeUiCursorFree;
    private static String lastPerfMode = "";

    private static void logViewpointKeyTransitions() {
        if (GameKeyboard.isKeyPressed(org.lwjglx.input.Keyboard.KEY_O)) {
            System.out.println("[PZ:RE] Key pressed: O (shift=" + GameKeyboard.isKeyDown(org.lwjglx.input.Keyboard.KEY_LSHIFT) + ")");
        }
        if (GameKeyboard.isKeyPressed(org.lwjglx.input.Keyboard.KEY_DELETE)) {
            System.out.println("[PZ:RE] Key pressed: DELETE");
        }
        if (GameKeyboard.isKeyPressed(org.lwjglx.input.Keyboard.KEY_APOSTROPHE)) {
            System.out.println("[PZ:RE] Key pressed: APOSTROPHE");
        }
        boolean sShown = isViewpointSettingsShown();
        if (sShown != lastSettingsShown) {
            lastSettingsShown = sShown;
            System.out.println("[PZ:RE] Viewpoint SettingsWindow.shown=" + sShown);
        }
        boolean oShown = isViewpointOnboardingShown();
        if (oShown != lastOnboardingShown) {
            lastOnboardingShown = oShown;
            System.out.println("[PZ:RE] Viewpoint Onboarding.shown=" + oShown);
        }
        boolean vOn = isViewpointEnabled();
        if (vOn != lastViewEnabled) {
            lastViewEnabled = vOn;
            System.out.println("[PZ:RE] Viewpoint View.enabled=" + vOn);
        }
        String pMode = getPerfOverlayMode();
        if (!pMode.equals(lastPerfMode)) {
            lastPerfMode = pMode;
            System.out.println("[PZ:RE] Viewpoint PerformanceOverlay.mode=" + pMode);
        }
    }

    public static boolean isViewpointActive() {
        return isViewpointEnabled();
    }

    private static boolean isViewpointEnabled() {
        resolveViewpointState();
        if (viewEnabledField == null) return false;
        try { return viewEnabledField.getBoolean(null); } catch (Throwable ignored) { return false; }
    }

    private static void resolveViewpointState() {
        if (settingsShownResolved) return;
        settingsShownResolved = true;
        ClassLoader cl = ClassLoader.getSystemClassLoader();
        try {
            settingsShownMethod = Class.forName("viewpoint.platform.SettingsWindow", false, cl).getMethod("shown");
        } catch (Throwable ignored) {}
        try {
            onboardingShownMethod = Class.forName("viewpoint.platform.Onboarding", false, cl).getMethod("shown");
        } catch (Throwable ignored) {}
        try {
            overlaysAnyMethod = Class.forName("viewpoint.platform.Overlays", false, cl).getDeclaredMethod("any");
            overlaysAnyMethod.setAccessible(true);
        } catch (Throwable ignored) {}
        try {
            perfOverlayModeMethod = Class.forName("viewpoint.platform.PerformanceOverlay", false, cl).getDeclaredMethod("mode");
            perfOverlayModeMethod.setAccessible(true);
        } catch (Throwable ignored) {}
        try {
            viewEnabledField = Class.forName("viewpoint.core.View", false, cl).getField("enabled");
        } catch (Throwable ignored) {}
        try {
            Class<?> lookClass = Class.forName("viewpoint.input.Look", false, cl);
            lookWantCaptureField = lookClass.getField("wantCapture");
            lookYawField = lookClass.getField("yaw");
            lookPitchField = lookClass.getField("pitch");
        } catch (Throwable ignored) {}
    }

    private static void feedViewpointMouseLook() {
        resolveViewpointState();
        boolean vpOn = isViewpointEnabled();
        if (!vpOn) {
            nativeUiCursorFree = false;
        } else {
            // Release Viewpoint mouse capture whenever the user opens a PZ:RE native UI
            // panel (Inventory I/Tab, Crafting B, Health H, Map M) or toggles free cursor (LAlt).
            if (GameKeyboard.isKeyPressed(org.lwjglx.input.Keyboard.KEY_I)
                    || GameKeyboard.isKeyPressed(org.lwjglx.input.Keyboard.KEY_TAB)
                    || GameKeyboard.isKeyPressed(org.lwjglx.input.Keyboard.KEY_B)
                    || GameKeyboard.isKeyPressed(org.lwjglx.input.Keyboard.KEY_H)
                    || GameKeyboard.isKeyPressed(org.lwjglx.input.Keyboard.KEY_M)
                    || GameKeyboard.isKeyPressed(org.lwjglx.input.Keyboard.KEY_LMENU)) {
                nativeUiCursorFree = !nativeUiCursorFree;
                System.out.println("[PZ:RE] Viewpoint native UI cursorFree=" + nativeUiCursorFree);
            } else if (GameKeyboard.isKeyPressed(org.lwjglx.input.Keyboard.KEY_ESCAPE) && nativeUiCursorFree) {
                nativeUiCursorFree = false;
            }
        }
        boolean wantCapture = false;
        if (vpOn && !nativeUiCursorFree
                && !isViewpointSettingsShown() && !isViewpointOnboardingShown()) {
            try {
                wantCapture = lookWantCaptureField == null || lookWantCaptureField.getBoolean(null);
            } catch (Throwable ignored) {
                wantCapture = true;
            }
        }
        NativeInput.setMouseCapture(wantCapture);
        if (wantCapture && lookYawField != null && lookPitchField != null) {
            int dx = NativeInput.mouseDeltaX();
            int dy = NativeInput.mouseDeltaY();
            if (dx != 0 || dy != 0) {
                try {
                    float yaw = lookYawField.getFloat(null) + dx * 0.0025f;
                    float pitch = lookPitchField.getFloat(null) - dy * 0.0025f;
                    if (pitch > 1.45f) pitch = 1.45f;
                    if (pitch < -1.45f) pitch = -1.45f;
                    lookYawField.setFloat(null, yaw);
                    lookPitchField.setFloat(null, pitch);
                } catch (Throwable ignored) {}
            }
        }
    }

    private static String getPerfOverlayMode() {
        resolveViewpointState();
        if (perfOverlayModeMethod == null) return "";
        try {
            Object m = perfOverlayModeMethod.invoke(null);
            return m != null ? m.toString() : "";
        } catch (Throwable ignored) {
            return "";
        }
    }

    private static boolean isViewpointOverlayShown() {
        resolveViewpointState();
        if (overlaysAnyMethod != null) {
            try {
                if (Boolean.TRUE.equals(overlaysAnyMethod.invoke(null))) return true;
            } catch (Throwable ignored) {}
        }
        String mode = getPerfOverlayMode();
        return !mode.isEmpty() && !"OFF".equalsIgnoreCase(mode);
    }

    private static boolean isViewpointSettingsShown() {
        resolveViewpointState();
        if (settingsShownMethod == null) return false;
        try {
            return Boolean.TRUE.equals(settingsShownMethod.invoke(null));
        } catch (Throwable ignored) {
            return false;
        }
    }

    private static boolean isViewpointOnboardingShown() {
        resolveViewpointState();
        if (onboardingShownMethod == null) return false;
        try {
            return Boolean.TRUE.equals(onboardingShownMethod.invoke(null));
        } catch (Throwable ignored) {
            return false;
        }
    }

    private static long fpsWindowStart;
    private static int fpsFrameCount;

    private static void runStage(int stage, String label, Runnable action) {
        if (dormant[stage]) return;
        long t0 = System.nanoTime();
        try {
            action.run();
        } catch (Throwable failure) {
            dormant[stage] = true;
            System.err.println("[PZ:RE] StockGameLoopDriver stage '" + label + "' failed and is now dormant: " + failure);
            failure.printStackTrace(System.err);
        } finally {
            long ms = (System.nanoTime() - t0) / 1_000_000L;
            if (ms >= 500) {
                System.out.println("[PZ:RE] StockGameLoopDriver slow stage '" + label + "': " + ms + " ms");
            }
        }
    }

    private static void tickFps() {
        long now = System.nanoTime();
        if (fpsWindowStart == 0) {
            fpsWindowStart = now;
            fpsFrameCount = 0;
            return;
        }
        fpsFrameCount++;
        long elapsed = now - fpsWindowStart;
        if (elapsed >= 2_000_000_000L) {
            double fps = fpsFrameCount * 1e9 / elapsed;
            System.out.printf("[PZ:RE] GameLoop FPS=%.1f (frames=%d)%n", fps, fpsFrameCount);
            fpsWindowStart = now;
            fpsFrameCount = 0;
        }
    }
}
