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
}
