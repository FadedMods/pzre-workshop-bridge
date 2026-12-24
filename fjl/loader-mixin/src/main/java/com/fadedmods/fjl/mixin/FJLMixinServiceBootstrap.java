package com.fadedmods.fjl.mixin;

import org.spongepowered.asm.service.IMixinServiceBootstrap;

/** Makes the FJL instrumentation service discoverable before Mixin initializes. */
public final class FJLMixinServiceBootstrap implements IMixinServiceBootstrap {

    @Override
    public String getName() {
        return "FJL";
    }

    @Override
    public String getServiceClassName() {
        return FJLMixinService.class.getName();
    }

    @Override
    public void bootstrap() {
    }
}
