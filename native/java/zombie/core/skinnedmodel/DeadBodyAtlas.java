package zombie.core.skinnedmodel;

import zombie.core.textures.Texture;

/** Bridge-provided stock dead-body atlas for the PZ:RE fork. */
public final class DeadBodyAtlas {
    public static final int ATLAS_SIZE = 2048;
    public static final DeadBodyAtlas instance = new DeadBodyAtlas();

    private DeadBodyAtlas() {
    }

    public BodyTexture getBodyTexture(BodyParams params) { return null; }

    /** Stock body render parameters. */
    public static class BodyParams {
        public BodyParams() {
        }
    
        public zombie.core.textures.ColorInfo ambient;
        public float angle;
        public java.lang.String animSetName;
        public zombie.core.skinnedmodel.visual.BaseVisual baseVisual;
        public zombie.core.skinnedmodel.animation.TwistableBoneTransform[] diedBoneTransforms;
        public boolean fallOnFront;
        public zombie.core.skinnedmodel.IGrappleable grappleable;
        public zombie.core.skinnedmodel.visual.ItemVisuals itemVisuals;
        public boolean killedByFall;
        public zombie.iso.IsoGridSquare.ResultLight[] lights;
        public java.lang.String primaryHandItem;
        public java.lang.String secondaryHandItem;
        public java.lang.String stateName;
        public float trackTime;
        public java.util.HashMap variables;
        public void init(zombie.iso.objects.IsoDeadBody p0) {  }
}

    /** Stock atlas entry handle. */
    public static class AtlasEntry {
        public AtlasEntry() {
        }
    }

    /** Stock body atlas texture result. */
    public static class BodyTexture {
        public Texture texture;
        public zombie.core.skinnedmodel.DeadBodyAtlas.AtlasEntry entry;

        public BodyTexture() {
        }
    
        public float getRenderX(float p0) { return 0; }
        public float getRenderY(float p0) { return 0; }
        public zombie.core.textures.Texture getTexture() { return null; }
}
}
