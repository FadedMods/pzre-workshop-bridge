package zombie.core.opengl;

/** The stock render signature's shader object. PZ: RE submits materials through Vulkan. */
public abstract class Shader {
    private final String name;

    protected Shader(String name) { this.name = name; }

    public String getName() { return name; }
}
