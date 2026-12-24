package zombie.ui;

import java.util.HashMap;
import java.util.Map;
import zombie.core.textures.Texture;
import zombie.scripting.objects.MoodleType;

/** Bridge-provided stock moodle texture set for the PZ:RE fork. */
public final class MoodleTextureSet {
    private final int size;
    private final Map<MoodleType, Texture> moodleTextures = new HashMap<>();

    public MoodleTextureSet(int size) {
        this.size = size;
    }

    public Texture getTexture(MoodleType type) {
        return moodleTextures.get(type);
    }
    public void setTexture(MoodleType type, Texture texture) {
        if (texture == null) moodleTextures.remove(type);
        else moodleTextures.put(type, texture);
    }
    public Texture getBorder() { return null; }
    public Texture getBackground() { return null; }
    public int getSize() { return size; }
}
