package zombie.core.textures;

import java.io.IOException;
import java.nio.file.Path;
import java.nio.file.Files;
import java.util.HashMap;
import java.util.Map;
import java.util.Optional;
import java.util.concurrent.ConcurrentHashMap;
import javax.imageio.ImageIO;
import pzre.bridge.NativePerspectiveAtlas;
import zombie.core.utils.WrappedBuffer;

/** Coordinates and dimensions for a sprite in a native town atlas page. */
public class Texture {
    private static final ConcurrentHashMap<String, Optional<Texture>> SHARED = new ConcurrentHashMap<>();
    private static volatile Map<String,Texture> itemTextures = Map.of();
    private static volatile Map<String,String> itemIconNames = Map.of();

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

    /** Stock no-arg constructor used by texture subclasses. */
    public Texture() {
        this("bridge", (int[]) null);
    }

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
        xStart = page.atlasWidth() > 0 ? (float) x / page.atlasWidth() : 0f;
        yStart = page.atlasHeight() > 0 ? (float) y / page.atlasHeight() : 0f;
    }

    private Texture(String name, TextureID source) {
        this.name = name;
        page = source;
        x = y = 0;
        offsetX = offsetY = 0;
        originalWidth = width = source.atlasWidth();
        originalHeight = height = source.atlasHeight();
    }

    private Texture(String name, TextureID source, int column, int row) {
        this.name = name;
        page = source;
        x = column * 32;
        y = row * 32;
        width = height = originalWidth = originalHeight = 32;
        offsetX = offsetY = 0;
    }

    /** Match LuaUiAssets' 32px cells and the selected fork catalog's fifth column. */
    public static void loadItemAtlas(Path items, Path icons, Map<String,String> aliases, Map<String,String> names) {
        var textures = new HashMap<String,Texture>();
        var labels = new HashMap<String,String>();
        names.forEach((type, icon) -> labels.put(aliases.getOrDefault(type, "Base." + type), icon));
        itemIconNames = Map.copyOf(labels);
        itemTextures = Map.of();
        if (!Files.isRegularFile(items) || !Files.isRegularFile(icons)) return;
        var source = image("items", icons).orElse(null);
        if (source == null || source.width % 32 != 0 || source.height % 32 != 0) return;
        int columns = source.width / 32;
        try (var input = Files.newBufferedReader(items)) {
            for (String line; (line = input.readLine()) != null;) {
                String[] row = line.split("\t", 6);
                if (row.length < 5 || row[0].isEmpty()) continue;
                int index;
                try { index = Integer.parseInt(row[4]); }
                catch (NumberFormatException ignored) { continue; }
                if (index < 0 || index >= columns * (source.height / 32)) continue;
                String type = aliases.getOrDefault(row[0], "Base." + row[0]);
                String icon = labels.get(type);
                if (icon != null && !icon.isEmpty())
                    textures.put(type, new Texture(index == 0 ? "Question_On" : "Item_" + icon,
                            source.page, index % columns, index / columns));
            }
            itemTextures = Map.copyOf(textures);
        } catch (IOException e) {
            System.err.println("Could not read the item icon catalog: " + e.getMessage());
        }
    }

    public static Texture itemTexture(String fullType) { return itemTextures.get(fullType); }
    public static String itemIcon(String fullType) { return itemIconNames.get(fullType); }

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
        return image(name, Path.of(asset));
    }

    private static Optional<Texture> image(String name, Path path) {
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

    public static int lastTextureID;
    public static java.util.HashSet nullTextures = new java.util.HashSet();
    public static int totalTextureID;
    public float xStart;
    public float yStart;
    public void bind() { if (page != null) page.bind(); }
    public int getID() { return page == null ? 0 : page.getID(); }
    public zombie.core.textures.Mask getMask() { return null; }
    public static zombie.core.textures.Texture getSharedTexture(java.lang.String p0, int p1) { return getSharedTexture(p0); }
    public boolean isMaskSet(int p0, int p1) { return false; }
}
