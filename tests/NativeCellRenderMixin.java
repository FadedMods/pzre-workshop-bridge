package bridgeprobe.cellrender.mixins;

import bridgeprobe.cellrender.NativeCellRenderPlugin;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;
import zombie.iso.IsoCell;

@Mixin(IsoCell.class)
public abstract class NativeCellRenderMixin {
    @Inject(method = "render()V", at = @At("HEAD"), cancellable = true, require = 1)
    private void bridgeprobe$render(CallbackInfo callback) {
        if (NativeCellRenderPlugin.beforeRender((IsoCell) (Object) this))
            callback.cancel();
    }
}
