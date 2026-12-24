package zombie.core.textures;

/** Command passed to a generic drawer during the native render pass. */
public final class TextureDraw {
    public abstract static class GenericDrawer {
        public abstract void render();

        public void render(TextureDraw command) { render(); }

        public void postRender() {}
    }

    public enum Type {
        glDraw, glBuffer, glStencilFunc, glAlphaFunc, glStencilOp, glEnable, glDisable, glColorMask, glStencilMask, glClear, glBindFramebuffer, glBlendFunc, glDoStartFrame, glDoStartFrameText, glDoEndFrame, glTexParameteri, StartShader, glLoadIdentity, glGenerateMipMaps, glBind, glViewport, DrawModel, DrawSkyBox, DrawWater, DrawPuddles, DrawParticles, ShaderUpdate, BindActiveTexture, glBlendEquation, glDoStartFrameFx, glDoEndFrameFx, glIgnoreStyles, glClearColor, glBlendFuncSeparate, glDepthMask, doCoreIntParam, drawTerrain, pushIsoView, popIsoView, FBORenderChunkEnd, FBORenderChunkStart, glDoStartFrameNoZoom, glDoStartFrameFlipY, releaseFBORenderChunkLock, glDepthFunc, glClearDepth, NewFrame, DrawQueued, RenderQueued, DrawImGui, BeginProfile, EndProfile;
    }

    public zombie.core.textures.TextureDraw.GenericDrawer drawer;
    public zombie.core.textures.TextureDraw.Type type;
}
