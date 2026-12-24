package zombie.core.textures;

import java.awt.image.BufferedImage;
import java.io.ByteArrayInputStream;
import java.io.IOException;
import java.nio.file.Path;
import java.util.concurrent.ConcurrentHashMap;
import javax.imageio.ImageIO;
import pzre.bridge.NativePerspectiveAtlas;
import zombie.core.utils.WrappedBuffer;

/** Identity and pixel source of a shared native town atlas page. */
public final class TextureID {
    private static final ConcurrentHashMap<Integer, TextureID> PAGES = new ConcurrentHashMap<>();

    private final int page;
    private final int width;
    private final int height;
    private final Path file;

    private TextureID(int page, int width, int height, Path file) {
        this.page = page;
        this.width = width;
        this.height = height;
        this.file = file;
    }

    static TextureID atlasPage(int page, int width, int height) {
        return PAGES.computeIfAbsent(page, id -> new TextureID(id, width, height, null));
    }

    static TextureID looseImage(Path file, int width, int height) {
        return new TextureID(-1, width, height, file);
    }

    public int forkPageId() { return page; }
    public int atlasWidth() { return width; }
    public int atlasHeight() { return height; }
    public byte[] readAtlasPng() { return page < 0 ? null : NativePerspectiveAtlas.png(page); }
    public String getPathFileName() { return file == null ? null : file.toString(); }

    public WrappedBuffer getData() {
        BufferedImage image;
        try {
            if (file == null) {
                byte[] png = readAtlasPng();
                image = png == null ? null : ImageIO.read(new ByteArrayInputStream(png));
            } else {
                image = ImageIO.read(file.toFile());
            }
        } catch (IOException failure) {
            return null;
        }
        if (image == null || image.getWidth() != width || image.getHeight() != height)
            return null;

        var result = new WrappedBuffer(Math.multiplyExact(Math.multiplyExact(width, height), 4));
        var pixels = result.getBuffer();
        int[] row = new int[width];
        for (int y = 0; y < height; y++) {
            image.getRGB(0, y, width, 1, row, 0, width);
            for (int argb : row) {
                pixels.put((byte) (argb >>> 16));
                pixels.put((byte) (argb >>> 8));
                pixels.put((byte) argb);
                pixels.put((byte) (argb >>> 24));
            }
        }
        pixels.flip();
        return result;
    }

    public static float totalMemUsed;
    public static boolean useCompression;
    private int glId;
    private boolean glUploadAttempted;

    public boolean bind() {
        int id = getID();
        if (id <= 0) return false;
        org.lwjgl.opengl.GL11.glBindTexture(org.lwjgl.opengl.GL11.GL_TEXTURE_2D, id);
        return true;
    }

    public void destroy() {
        if (glId > 0) {
            try {
                if (org.lwjgl.opengl.GL.getCapabilities() != null) {
                    org.lwjgl.opengl.GL11.glDeleteTextures(glId);
                }
            } catch (Throwable ignored) {}
            glId = 0;
        }
    }

    private static int uploadedCount;

    public int getID() {
        if (glId > 0) return glId;
        if (glUploadAttempted || width <= 0 || height <= 0) return 0;
        try {
            if (org.lwjgl.opengl.GL.getCapabilities() == null) return 0;
        } catch (Throwable ignored) {
            return 0;
        }
        glUploadAttempted = true;
        WrappedBuffer wrapped = getData();
        if (wrapped == null || wrapped.getBuffer() == null) return 0;
        int prev = org.lwjgl.opengl.GL11.glGetInteger(org.lwjgl.opengl.GL11.GL_TEXTURE_BINDING_2D);
        int id = org.lwjgl.opengl.GL11.glGenTextures();
        org.lwjgl.opengl.GL11.glBindTexture(org.lwjgl.opengl.GL11.GL_TEXTURE_2D, id);
        org.lwjgl.opengl.GL11.glPixelStorei(org.lwjgl.opengl.GL11.GL_UNPACK_ALIGNMENT, 1);
        org.lwjgl.opengl.GL11.glTexImage2D(
                org.lwjgl.opengl.GL11.GL_TEXTURE_2D, 0, org.lwjgl.opengl.GL11.GL_RGBA8,
                width, height, 0, org.lwjgl.opengl.GL11.GL_RGBA,
                org.lwjgl.opengl.GL11.GL_UNSIGNED_BYTE, wrapped.getBuffer());
        org.lwjgl.opengl.GL11.glTexParameteri(org.lwjgl.opengl.GL11.GL_TEXTURE_2D, org.lwjgl.opengl.GL11.GL_TEXTURE_MIN_FILTER, org.lwjgl.opengl.GL11.GL_LINEAR_MIPMAP_LINEAR);
        org.lwjgl.opengl.GL11.glTexParameteri(org.lwjgl.opengl.GL11.GL_TEXTURE_2D, org.lwjgl.opengl.GL11.GL_TEXTURE_MAG_FILTER, org.lwjgl.opengl.GL11.GL_LINEAR);
        org.lwjgl.opengl.GL11.glTexParameteri(org.lwjgl.opengl.GL11.GL_TEXTURE_2D, org.lwjgl.opengl.GL12.GL_TEXTURE_WRAP_S, org.lwjgl.opengl.GL12.GL_CLAMP_TO_EDGE);
        org.lwjgl.opengl.GL11.glTexParameteri(org.lwjgl.opengl.GL11.GL_TEXTURE_2D, org.lwjgl.opengl.GL12.GL_TEXTURE_WRAP_T, org.lwjgl.opengl.GL12.GL_CLAMP_TO_EDGE);
        org.lwjgl.opengl.GL30.glGenerateMipmap(org.lwjgl.opengl.GL11.GL_TEXTURE_2D);
        org.lwjgl.opengl.GL11.glBindTexture(org.lwjgl.opengl.GL11.GL_TEXTURE_2D, prev);
        glId = id;
        if (++uploadedCount <= 3) {
            System.out.println("[PZ:RE] TextureID uploaded GL tex=" + id + " page=" + page + " (" + width + "x" + height + ")");
        }
        return glId;
    }
}
