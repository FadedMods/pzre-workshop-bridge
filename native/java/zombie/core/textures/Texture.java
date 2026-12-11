package zombie.core.textures;

import java.io.IOException;
import java.nio.file.Path;
import java.util.Optional;
import java.util.concurrent.ConcurrentHashMap;
import javax.imageio.ImageIO;
import pzre.bridge.NativePerspectiveAtlas;
import zombie.core.utils.WrappedBuffer;

/** Coordinates and dimensions for a sprite in a native town atlas page. */
public final class Texture {
    private static final ConcurrentHashMap<String, Optional<Texture>> SHARED = new ConcurrentHashMap<>();

    private final TextureID page;
    private final String name;
    private final int x;
    private final int y;
    private final int width;
    private final int height;
    private final int originalWidth;
    private final int originalHeight;
    public final float offsetX;
    public final float offsetY;

    private Texture(String name, int[] region) {
        this.name = name;
        page = TextureID.atlasPage(region[0], region[5], region[6]);
        x = region[1];
        y = region[2];
        width = region[3];
        height = region[4];
        offsetX = region[7];
        offsetY = region[8];
        originalWidth = region[9];
        originalHeight = region[10];
    }

    private Texture(String name, TextureID source) {
        this.name = name;
        page = source;
        x = y = 0;
        offsetX = offsetY = 0;
        originalWidth = width = source.atlasWidth();
        originalHeight = height = source.atlasHeight();
    }

    public static Texture townSprite(int sprite, String name) {
        int[] region = NativePerspectiveAtlas.region(sprite);
        return region == null || region.length != 11 ? null : new Texture(name, region);
    }

    public static Texture getSharedTexture(String name) {
        if (name == null || name.isEmpty()) return null;
        return SHARED.computeIfAbsent(name.replace('\\', '/'), Texture::resolve).orElse(null);
    }

    public static Texture trygetTexture(String name) { return getSharedTexture(name); }

    private static Optional<Texture> resolve(String name) {
        String asset = NativePerspectiveAtlas.mediaPath(name);
        if (asset == null) return Optional.empty();
        Path path = Path.of(asset);
        try (var input = ImageIO.createImageInputStream(path.toFile())) {
            if (input == null) return Optional.empty();
            var readers = ImageIO.getImageReaders(input);
            if (!readers.hasNext()) return Optional.empty();
            var reader = readers.next();
            try {
                reader.setInput(input, true, true);
                int width = reader.getWidth(0);
                int height = reader.getHeight(0);
                if (width <= 0 || height <= 0 || (long) width * height > Integer.MAX_VALUE / 4)
                    return Optional.empty();
                return Optional.of(new Texture(name, TextureID.looseImage(path, width, height)));
            } finally {
                reader.dispose();
            }
        } catch (IOException failure) {
            return Optional.empty();
        }
    }

    public TextureID getTextureId() { return page; }
    public WrappedBuffer getData() { return page.getData(); }
    public boolean isReady() { return true; }
    public boolean isDestroyed() { return false; }
    public String getName() { return name; }
    public int getX() { return x; }
    public int getY() { return y; }
    public int getWidth() { return width; }
    public int getHeight() { return height; }
    public int getWidthOrig() { return originalWidth; }
    public int getHeightOrig() { return originalHeight; }
    public int getWidthHW() { return page.atlasWidth(); }
    public int getHeightHW() { return page.atlasHeight(); }
    public float getOffsetX() { return offsetX; }
    public float getOffsetY() { return offsetY; }
    public float getXStart() { return (float) x / getWidthHW(); }
    public float getYStart() { return (float) y / getHeightHW(); }
    public float getXEnd() { return (float) (x + width) / getWidthHW(); }
    public float getYEnd() { return (float) (y + height) / getHeightHW(); }
}
