package pzre.bridge;

import java.lang.reflect.Field;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import org.lwjgl.opengl.GL;
import org.lwjgl.opengl.GLCapabilities;
import zombie.core.Core;
import zombie.core.opengl.RenderThread;
import zombie.core.textures.TextureDraw;

import static org.lwjgl.glfw.GLFW.*;
import static org.lwjgl.opengl.GL30.*;

/**
 * Presentation bridge for Viewpoint on PZ:RE:
 * runs Viewpoint's OpenGL GenericDrawer passes in a hidden offscreen GL 4.6 context,
 * reads back the FBO into a reused direct buffer, and submits it to the native
 * PzreModDraw layered overlay.
 */
public final class ViewpointRenderBridge {
    private static volatile boolean nativeBound;
    private static boolean glAttempted;
    private static boolean glReady;
    private static boolean glFailed;
    private static long glfwWindow;
    private static long glfwHwnd;
    private static GLCapabilities glCaps;
    private static int fbo;
    private static int colorTex;
    private static int depthRbo;
    private static int fboWidth;
    private static int fboHeight;
    private static ByteBuffer readback;
    private static boolean frameDirty;
    private static boolean frameCleared;
    private static boolean submitted;
    private static boolean loggedRenderError;

    private ViewpointRenderBridge() {}

    static void markBound() { nativeBound = true; }

    private static boolean loggedFirstFrame;
    private static boolean loggedSceneDrawer;
    private static boolean readDefaultFb;

    public static void beginFrame() {
        frameDirty = false;
        frameCleared = false;
        readDefaultFb = false;
        if (!ensureGl()) return;
        int w = Math.max(64, Core.getInstance().getScreenWidth());
        int h = Math.max(64, Core.getInstance().getScreenHeight());
        ensureFbo(w, h);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glViewport(0, 0, fboWidth, fboHeight);
        glClearColor(0f, 0f, 0f, 0f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
        frameCleared = true;
    }

    public static boolean captureDrawer(TextureDraw.GenericDrawer drawer) {
        if (drawer == null) return false;
        String name = drawer.getClass().getName();
        if (!name.startsWith("viewpoint.")) return false;
        if (!ensureGl()) return true; // Intercepted, degraded gracefully while GL unavailable
        try {
            int w = Math.max(64, Core.getInstance().getScreenWidth());
            int h = Math.max(64, Core.getInstance().getScreenHeight());
            ensureFbo(w, h);
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            glViewport(0, 0, fboWidth, fboHeight);
            if (!frameCleared) {
                glClearColor(0f, 0f, 0f, 0f);
                glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
                frameCleared = true;
            }
            if (!loggedSceneDrawer && name.contains("SceneDrawer")) {
                loggedSceneDrawer = true;
                System.out.println("[PZ:RE] Viewpoint SceneDrawer.render() executing (" + fboWidth + "x" + fboHeight + ")");
            }
            drawer.render();
            frameDirty = true;
            readDefaultFb = true;
        } catch (Throwable failure) {
            if (!loggedRenderError) {
                loggedRenderError = true;
                System.err.println("[PZ:RE] Viewpoint GL drawer failed (" + name + "): " + failure);
                failure.printStackTrace(System.err);
            }
        } finally {
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
        }
        return true;
    }

    private static boolean imguiIoResolved;
    private static java.lang.reflect.Method imguiGetIo;
    private static java.lang.reflect.Method imguiSetMousePos;
    private static java.lang.reflect.Method imguiSetMouseDown;

    private static void syncImguiMouse() {
        if (!imguiIoResolved) {
            imguiIoResolved = true;
            try {
                ClassLoader cl = ClassLoader.getSystemClassLoader();
                Class<?> imgui = Class.forName("imgui.ImGui", false, cl);
                Class<?> io = Class.forName("imgui.ImGuiIO", false, cl);
                imguiGetIo = imgui.getMethod("getIO");
                imguiSetMousePos = io.getMethod("setMousePos", float.class, float.class);
                imguiSetMouseDown = io.getMethod("setMouseDown", int.class, boolean.class);
            } catch (Throwable ignored) {}
        }
        if (imguiGetIo == null || imguiSetMousePos == null || imguiSetMouseDown == null) return;
        try {
            Object io = imguiGetIo.invoke(null);
            if (io != null) {
                imguiSetMousePos.invoke(io, (float) NativeInput.mouseX(), (float) NativeInput.mouseY());
                imguiSetMouseDown.invoke(io, 0, NativeInput.mouseButtonDown(0));
                imguiSetMouseDown.invoke(io, 1, NativeInput.mouseButtonDown(1));
                imguiSetMouseDown.invoke(io, 2, NativeInput.mouseButtonDown(2));
            }
        } catch (Throwable ignored) {}
    }

    public static void beginOverlayPass(boolean syncMouse) {
        if (!ensureGl()) return;
        NativeInput.syncHiddenGlfwWindow(glfwHwnd, syncMouse);
        glfwPollEvents();
        if (syncMouse) syncImguiMouse();
        int w = Math.max(64, Core.getInstance().getScreenWidth());
        int h = Math.max(64, Core.getInstance().getScreenHeight());
        ensureFbo(w, h);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glViewport(0, 0, fboWidth, fboHeight);
        if (!frameCleared) {
            glClearColor(0f, 0f, 0f, 0f);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
            frameCleared = true;
        }
    }

    public static void endOverlayPass(boolean drewOverlay) {
        if (glReady && drewOverlay) {
            frameDirty = true;
            readDefaultFb = true;
        }
    }

    public static void endFrame() {
        if (frameDirty && glReady && readback != null && fboWidth > 0 && fboHeight > 0) {
            try {
                if (readDefaultFb) {
                    glBindFramebuffer(GL_FRAMEBUFFER, 0);
                    glReadBuffer(GL_FRONT);
                } else {
                    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
                }
                // Reset pixel-pack state before glReadPixels: if Viewpoint left a PBO bound or
                // changed pack row length, glReadPixels into a direct ByteBuffer segfaults the driver.
                glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
                glPixelStorei(GL_PACK_ALIGNMENT, 1);
                glPixelStorei(GL_PACK_ROW_LENGTH, 0);
                glPixelStorei(GL_PACK_SKIP_ROWS, 0);
                glPixelStorei(GL_PACK_SKIP_PIXELS, 0);
                int needed = fboWidth * fboHeight * 4;
                if (readback.capacity() < needed) {
                    readback = ByteBuffer.allocateDirect(needed).order(ByteOrder.nativeOrder());
                }
                readback.clear();
                glReadPixels(0, 0, fboWidth, fboHeight, GL_RGBA, GL_UNSIGNED_BYTE, readback);
                glBindFramebuffer(GL_FRAMEBUFFER, 0);
                if (!loggedFirstFrame) {
                    int nonZero = 0;
                    for (int i = 3; i < readback.capacity(); i += 16) {
                        if (readback.get(i) != 0) nonZero++;
                    }
                    if (nonZero > 0) {
                        loggedFirstFrame = true;
                        System.out.println("[PZ:RE] ViewpointRenderBridge submitted frame " + fboWidth + "x" + fboHeight
                                + " (defaultFb=" + readDefaultFb + " sampledOpaque=" + nonZero + ")");
                    }
                }
                if (nativeBound) {
                    submitFrame(readback, fboWidth, fboHeight, StockGameLoopDriver.isViewpointActive());
                }
                submitted = true;
            } catch (Throwable failure) {
                if (!loggedRenderError) {
                    loggedRenderError = true;
                    System.err.println("[PZ:RE] Viewpoint GL readback failed: " + failure);
                }
            }
            frameDirty = false;
            readDefaultFb = false;
        } else if (submitted && !frameDirty) {
            if (nativeBound) clearFrame();
            submitted = false;
        }
    }

    public static void onWorldClosed() {
        frameDirty = false;
        frameCleared = false;
        if (submitted) {
            if (nativeBound) clearFrame();
            submitted = false;
        }
    }

    private static boolean ensureGl() {
        if (glReady) {
            glfwMakeContextCurrent(glfwWindow);
            GL.setCapabilities(glCaps);
            return true;
        }
        if (glAttempted || glFailed) return false;
        glAttempted = true;
        try {
            if (!glfwInit()) {
                glFailed = true;
                System.err.println("[PZ:RE] ViewpointRenderBridge: glfwInit failed");
                return false;
            }
            int initW = Math.max(64, Core.getInstance().getScreenWidth());
            int initH = Math.max(64, Core.getInstance().getScreenHeight());
            int[][] glVersions = { {4, 6}, {4, 5}, {4, 3}, {3, 3} };
            for (int[] ver : glVersions) {
                glfwDefaultWindowHints();
                glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
                glfwWindowHint(GLFW_TRANSPARENT_FRAMEBUFFER, GLFW_TRUE);
                glfwWindowHint(GLFW_ALPHA_BITS, 8);
                glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, ver[0]);
                glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, ver[1]);
                glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_COMPAT_PROFILE);
                glfwWindow = glfwCreateWindow(initW, initH, "PZ:RE Viewpoint Offscreen", 0, 0);
                if (glfwWindow != 0) break;
            }
            if (glfwWindow == 0) {
                glFailed = true;
                System.err.println("[PZ:RE] ViewpointRenderBridge: glfwCreateWindow failed (tried GL 4.6/4.5/4.3/3.3)");
                return false;
            }
            glfwMakeContextCurrent(glfwWindow);
            try {
                glfwHwnd = org.lwjgl.glfw.GLFWNativeWin32.glfwGetWin32Window(glfwWindow);
            } catch (Throwable ignored) {}
            glCaps = GL.createCapabilities();
            publishGlCapabilities(glCaps);
            glReady = true;
            System.out.println("[PZ:RE] Viewpoint offscreen OpenGL ready: "
                    + glGetString(GL_VERSION) + " / " + glGetString(GL_RENDERER));
            return true;
        } catch (Throwable failure) {
            glFailed = true;
            System.err.println("[PZ:RE] ViewpointRenderBridge GL init failed: " + failure);
            failure.printStackTrace(System.err);
            return false;
        }
    }

    private static void publishGlCapabilities(GLCapabilities caps) {
        try {
            Field f = org.lwjglx.opengl.Display.class.getDeclaredField("capabilities");
            f.setAccessible(true);
            f.set(null, caps);
        } catch (Throwable ignored) {}
        try {
            Class<?> winClass = Class.forName("org.lwjglx.opengl.Display$Window");
            Field handle = winClass.getDeclaredField("handle");
            handle.setAccessible(true);
            handle.setLong(null, glfwWindow);
        } catch (Throwable ignored) {}
        try {
            Field f = RenderThread.class.getDeclaredField("contextThread");
            f.setAccessible(true);
            f.set(null, Thread.currentThread());
        } catch (Throwable ignored) {}
        try {
            Field f = RenderThread.class.getDeclaredField("RenderThread");
            f.setAccessible(true);
            f.set(null, Thread.currentThread());
        } catch (Throwable ignored) {}
    }

    private static void ensureFbo(int w, int h) {
        if (fbo != 0 && fboWidth == w && fboHeight == h) return;
        if (glfwWindow != 0) {
            glfwSetWindowSize(glfwWindow, w, h);
        }
        if (fbo != 0) {
            glDeleteFramebuffers(fbo);
            glDeleteTextures(colorTex);
            glDeleteRenderbuffers(depthRbo);
            fbo = 0;
            colorTex = 0;
            depthRbo = 0;
        }
        fbo = glGenFramebuffers();
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);

        colorTex = glGenTextures();
        glBindTexture(GL_TEXTURE_2D, colorTex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, (ByteBuffer) null);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, colorTex, 0);

        depthRbo = glGenRenderbuffers();
        glBindRenderbuffer(GL_RENDERBUFFER, depthRbo);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, w, h);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, depthRbo);

        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        fboWidth = w;
        fboHeight = h;
        readback = ByteBuffer.allocateDirect(w * h * 4).order(ByteOrder.nativeOrder());
    }

    private static native void submitFrame(ByteBuffer rgba, int width, int height, boolean opaque3d);
    private static native void clearFrame();
}
