package zombie.core.skinnedmodel.visual;

import java.io.IOException;
import java.nio.ByteBuffer;
import java.util.ArrayList;

public final class ItemVisuals extends ArrayList<ItemVisual> {
    private static final long serialVersionUID = 1L;

    public void save(ByteBuffer output) throws IOException {
        if (size() > Short.MAX_VALUE) throw new IOException("Too many item visuals to save");
        output.putShort((short) size());
        for (ItemVisual visual : this) visual.save(output);
    }

    public void load(ByteBuffer input, int version) throws IOException {
        int count = input.getShort();
        if (count < 0) throw new IOException("Invalid item visual count");
        var loaded = new ArrayList<ItemVisual>(count);
        for (int index = 0; index < count; index++) {
            var visual = new ItemVisual();
            visual.load(input, version);
            loaded.add(visual);
        }
        clear();
        addAll(loaded);
    }
}
