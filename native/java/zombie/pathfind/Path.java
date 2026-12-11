package zombie.pathfind;

import java.util.ArrayList;

public final class Path {
    private final ArrayList<PathNode> nodes = new ArrayList<>();

    public void clear() { nodes.clear(); }
    public boolean isEmpty() { return nodes.isEmpty(); }
    public int size() { return nodes.size(); }
    public PathNode getNode(int index) { return nodes.get(index); }
    public PathNode getLastNode() { return nodes.isEmpty() ? null : nodes.get(nodes.size() - 1); }
    public PathNode addNode(float x, float y, float z) { return addNode(x, y, z, 0); }

    public PathNode addNode(float x, float y, float z, int flags) {
        var node = new PathNode();
        node.x = x;
        node.y = y;
        node.z = z;
        node.flags = flags;
        nodes.add(node);
        return node;
    }

    public void copyFrom(Path other) {
        if (other == this) return;
        clear();
        for (var node : other.nodes) addNode(node.x, node.y, node.z, node.flags);
    }

    public float length() {
        float length = 0;
        for (int i = 1; i < nodes.size(); ++i) {
            var before = nodes.get(i - 1);
            var after = nodes.get(i);
            length += (float) Math.hypot(after.x - before.x, after.y - before.y);
        }
        return length;
    }
}
