package zombie.core.skinnedmodel.visual;

import java.io.IOException;
import java.nio.BufferUnderflowException;
import java.nio.ByteBuffer;
import java.nio.charset.StandardCharsets;
import java.util.Objects;
import java.util.concurrent.ThreadLocalRandom;
import zombie.inventory.InventoryItem;
import zombie.core.ImmutableColor;
import zombie.core.skinnedmodel.population.ClothingItem;
import zombie.core.skinnedmodel.population.OutfitManager;
import zombie.scripting.ScriptManager;
import zombie.scripting.objects.Item;

/** The baked clothing and actual inventory item referenced by a worn slot. */
public final class ItemVisual {
    private String type;
    private String clothing;
    private String alternateModel;
    private InventoryItem item;
    private boolean liveItem;
    public static final float NULL_HUE = Float.POSITIVE_INFINITY;
    public float hue = NULL_HUE;
    public ImmutableColor tint;
    public int baseTexture = -1;
    public int textureChoice = -1;
    public String decal;
    // Stock ItemVisual stores six length-prefixed body arrays in this order.
    private final byte[][] wear = new byte[6][];

    public ItemVisual() {}
    public ItemVisual(ItemVisual source) { copyFrom(source); }

    public String getItemType() { return type; }
    public void setItemType(String value) { type = value; }
    public String getClothingItemName() { return clothing; }
    public void setClothingItemName(String value) { clothing = value; }
    public String getAlternateModelName() { return alternateModel; }
    public void setAlternateModelName(String value) { alternateModel = value; }
    public Item getScriptItem() { return ScriptManager.instance.getItem(type); }
    public ClothingItem getClothingItem() { return OutfitManager.instance.clothingItem(clothing); }
    public InventoryItem getInventoryItem() { return item; }
    public void setInventoryItem(InventoryItem value) { item = value; }
    public void bindLiveVisual(InventoryItem value) {
        item = value;
        liveItem = true;
    }

    public float getHue() { return hue; }
    public float getHue(ClothingItem asset) { return Float.isFinite(hue) ? hue : 0f; }
    public void setHue(float value) { hue = value; }
    public ImmutableColor getTint() { return tint; }
    public ImmutableColor getTint(ClothingItem asset) { return tint == null ? ImmutableColor.white : tint; }
    public void setTint(ImmutableColor color) {
        if (liveItem) item.applyClothingTint(color);
        tint = color;
    }
    public int getBaseTexture() { return baseTexture; }
    public int getTextureChoice() { return textureChoice; }
    public String getBaseTexture(ClothingItem asset) { return texture(asset.baseTextures, baseTexture); }
    public String getTextureChoice(ClothingItem asset) { return texture(asset.textureChoices, textureChoice); }
    public void setBaseTexture(int index) {
        if (liveItem) item.applyClothingTexture(index, false);
        baseTexture = index;
    }
    public void setTextureChoice(int index) {
        if (liveItem) item.applyClothingTexture(index, true);
        textureChoice = index;
    }
    public void setDecal(String value) { decal = value; }
    public String getDecal(ClothingItem asset) { return decal; }

    public void pickUninitializedValues(ClothingItem asset) {
        if (asset == null) return;
        var random = ThreadLocalRandom.current();
        if (!Float.isFinite(hue)) hue = asset.allowRandomHue ? random.nextInt(200) / 100f - 1f : 0f;
        if (tint == null) {
            if (asset.allowRandomTint) {
                int rgb = java.awt.Color.HSBtoRGB(random.nextFloat(), random.nextFloat(0.6f), random.nextFloat(0.1f, 0.9f));
                if (liveItem) setTint(readColor(rgb));
                else tint = readColor(rgb);
            } else {
                tint = ImmutableColor.white;
            }
        }
        if (baseTexture < 0 && !asset.baseTextures.isEmpty()) {
            int index = random.nextInt(Math.min(asset.baseTextures.size(), 128));
            if (liveItem && !asset.hasModel()) setBaseTexture(index);
            else baseTexture = index;
        }
        if (textureChoice < 0 && !asset.textureChoices.isEmpty()) {
            int index = random.nextInt(Math.min(asset.textureChoices.size(), 128));
            if (liveItem && asset.hasModel()) setTextureChoice(index);
            else textureChoice = index;
        }
    }

    private static String texture(java.util.List<String> choices, int index) {
        if (choices.isEmpty() || index >= choices.size()) return null;
        return choices.get(Math.max(0, index));
    }

    public void copyFrom(ItemVisual source) {
        if (liveItem) {
            if (!Objects.equals(type, source.type)) throw new IllegalArgumentException("Visual belongs to another item type");
            item.applyClothingSnapshot(source);
        }
        copyVisualFrom(source);
        if (!liveItem) item = source.item;
    }

    public void copyVisualFrom(ItemVisual source) {
        type = source.type;
        clothing = source.clothing;
        alternateModel = source.alternateModel;
        hue = source.hue;
        tint = source.tint;
        baseTexture = source.baseTexture;
        textureChoice = source.textureChoice;
        decal = source.decal;
        for (int part = 0; part < wear.length; part++)
            wear[part] = source.wear[part] == null ? null : source.wear[part].clone();
    }

    public void clear() {
        type = clothing = alternateModel = decal = null;
        item = null;
        liveItem = false;
        hue = NULL_HUE;
        tint = null;
        baseTexture = textureChoice = -1;
        java.util.Arrays.fill(wear, null);
    }

    public void save(ByteBuffer output) throws IOException {
        int flags = (tint == null ? 0 : 1) | (baseTexture == -1 ? 0 : 2) | (textureChoice == -1 ? 0 : 4) |
                (hue == NULL_HUE ? 0 : 8) | (decal == null || decal.isBlank() ? 0 : 16);
        output.put((byte) flags);
        writeString(output, type);
        writeString(output, alternateModel);
        writeString(output, clothing);
        if ((flags & 1) != 0)
            output.put((byte) (tint.r * 255f)).put((byte) (tint.g * 255f)).put((byte) (tint.b * 255f));
        if ((flags & 2) != 0) output.put((byte) baseTexture);
        if ((flags & 4) != 0) output.put((byte) textureChoice);
        if ((flags & 8) != 0) output.putFloat(hue);
        if ((flags & 16) != 0) writeString(output, decal);
        for (byte[] values : wear) {
            output.put((byte) (values == null ? 0 : values.length));
            if (values != null) output.put(values);
        }
    }

    public void load(ByteBuffer input, int worldVersion) throws IOException {
        var decoded = new ItemVisual();
        try {
            int flags = Byte.toUnsignedInt(input.get());
            if ((flags & ~31) != 0) throw new IOException("Unrecognized stock clothing visual flags");
            decoded.type = readString(input);
            decoded.alternateModel = readString(input);
            decoded.clothing = readString(input);
            if ((flags & 1) != 0)
                decoded.tint = readColor((Byte.toUnsignedInt(input.get()) << 16) |
                        (Byte.toUnsignedInt(input.get()) << 8) | Byte.toUnsignedInt(input.get()));
            if ((flags & 2) != 0) decoded.baseTexture = input.get();
            if ((flags & 4) != 0) decoded.textureChoice = input.get();
            if ((flags & 8) != 0) decoded.hue = input.getFloat();
            if ((flags & 16) != 0) decoded.decal = readString(input);
            for (int part = 0; part < decoded.wear.length; part++) {
                int count = input.get();
                if (count < 0 || count > input.remaining()) throw new IOException("Invalid stock clothing wear data");
                if (count > 0) {
                    decoded.wear[part] = new byte[count];
                    input.get(decoded.wear[part]);
                }
            }
        } catch (BufferUnderflowException failure) {
            throw new IOException("Truncated stock clothing visual", failure);
        }
        copyFrom(decoded);
    }

    private static ImmutableColor readColor(int rgb) {
        return new ImmutableColor(((rgb >>> 16) & 255) / 255f, ((rgb >>> 8) & 255) / 255f, (rgb & 255) / 255f);
    }

    private static void writeString(ByteBuffer output, String value) throws IOException {
        byte[] bytes = value == null ? new byte[0] : value.getBytes(StandardCharsets.UTF_8);
        if (bytes.length > Short.MAX_VALUE) throw new IOException("Stock clothing label is too long");
        output.putShort((short) bytes.length).put(bytes);
    }

    private static String readString(ByteBuffer input) throws IOException {
        int length = input.getShort();
        if (length < 0 || length > input.remaining()) throw new IOException("Invalid stock clothing label");
        byte[] bytes = new byte[length];
        input.get(bytes);
        return new String(bytes, StandardCharsets.UTF_8);
    }

    @Override public String toString() { return type == null ? "" : type; }

    public float getBasicPatch(zombie.characterTextures.BloodBodyPartType p0) { return 0; }
    public float getBlood(zombie.characterTextures.BloodBodyPartType p0) { return 0; }
    public float getDenimPatch(zombie.characterTextures.BloodBodyPartType p0) { return 0; }
    public float getDirt(zombie.characterTextures.BloodBodyPartType p0) { return 0; }
    public float getHole(zombie.characterTextures.BloodBodyPartType p0) { return 0; }
    public float getLeatherPatch(zombie.characterTextures.BloodBodyPartType p0) { return 0; }
}
