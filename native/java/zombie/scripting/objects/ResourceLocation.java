package zombie.scripting.objects;

import java.util.Locale;

/** Namespaced Build 42 registry key. Only an omitted namespace defaults to base. */
public final class ResourceLocation {
    public static final String DEFAULT_NAMESPACE = "base";
    private final String namespace;
    private final String path;
    private final String id;

    public ResourceLocation(String namespace, String path) {
        if (namespace == null || namespace.isEmpty() || path == null || path.isEmpty())
            throw new IllegalArgumentException("Resource namespace and path are required");
        this.namespace = namespace.toLowerCase(Locale.ENGLISH);
        this.path = path.toLowerCase(Locale.ENGLISH);
        id = this.namespace + ":" + this.path;
    }

    public static ResourceLocation of(String id) {
        if (id == null) throw new IllegalArgumentException("Missing resource identifier");
        int colon = id.indexOf(':');
        return colon < 0 ? new ResourceLocation(DEFAULT_NAMESPACE, id)
                : new ResourceLocation(id.substring(0, colon), id.substring(colon + 1));
    }

    public String getNamespace() { return namespace; }
    public String getPath() { return path; }
    @Override public String toString() { return id; }
    @Override public boolean equals(Object other) {
        return other instanceof ResourceLocation key && namespace.equals(key.namespace) && path.equals(key.path);
    }
    @Override public int hashCode() { return id.hashCode(); }
}
