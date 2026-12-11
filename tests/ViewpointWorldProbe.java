package viewpoint.world;

import java.io.BufferedInputStream;
import java.io.ByteArrayInputStream;
import java.io.IOException;
import java.lang.reflect.Method;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.HashMap;
import java.util.HashSet;
import java.util.List;
import java.util.Map;
import java.util.Set;
import org.lwjgl.BufferUtils;
import org.lwjgl.opengl.GL;
import viewpoint.render.FloorArt;
import viewpoint.render.FloorPage;
import zombie.core.opengl.RenderThread;
import zombie.core.textures.Texture;
import zombie.core.textures.TextureID;
import zombie.iso.IsoCell;
import zombie.iso.IsoChunk;
import zombie.iso.IsoGridSquare;
import zombie.iso.IsoObject;
import zombie.iso.sprite.IsoSprite;

import static org.lwjgl.glfw.GLFW.*;
import static org.lwjgl.opengl.GL45.*;
import static zombie.core.textures.TexturePackPage.ReadString;
import static zombie.core.textures.TexturePackPage.readInt;

/** Off-screen component check for the first street chunk exported by NativeWorldProbe. */
public final class ViewpointWorldProbe {
    private record Tile(int x, int y, int z, String sprite) {}
    private record Region(String name, int x, int y, int width, int height, int offsetX, int offsetY) {}

    public static void main(String[] args) throws Exception {
        var source = WorldMesher.class.getProtectionDomain().getCodeSource().getLocation();
        if (!Path.of(source.toURI()).toRealPath().equals(Path.of(args[2]).toRealPath()))
            throw new IllegalStateException("The mesher did not load from the original Workshop JAR");

        var lines = Files.readAllLines(Path.of(args[0]));
        String[] address = lines.get(0).split("\t");
        var tiles = new ArrayList<Tile>();
        var names = new HashSet<String>();
        for (String row : lines.subList(1, lines.size())) {
            String[] f = row.split("\t");
            tiles.add(new Tile(Integer.parseInt(f[0]), Integer.parseInt(f[1]), Integer.parseInt(f[2]), f[3]));
            names.add(f[3]);
        }

        if (!glfwInit()) throw new IllegalStateException("GLFW could not initialize");
        long window = 0;
        try {
            glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
            glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
            glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 6);
            glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_COMPAT_PROFILE);
            window = glfwCreateWindow(32, 32, "Viewpoint chunk probe", 0, 0);
            if (window == 0) throw new IllegalStateException("OpenGL context failed");
            glfwMakeContextCurrent(window);
            var capabilities = org.lwjglx.opengl.Display.class.getDeclaredField("capabilities");
            capabilities.setAccessible(true);
            capabilities.set(null, GL.createCapabilities());
            var thread = RenderThread.class.getDeclaredField("contextThread");
            thread.setAccessible(true);
            thread.set(null, Thread.currentThread());

            var textures = new HashMap<String, Texture>();
            Path packs = Path.of(args[1], "media", "texturepacks");
            for (String pack : List.of("Tiles2x.floor", "Tiles2x", "Overlays2x")) {
                loadTextures(packs.resolve(pack + ".pack"), names, textures);
                if (names.isEmpty()) break;
            }
            if (!names.isEmpty()) throw new IllegalStateException("Missing stock textures " + names);
            var cell = new IsoCell(8, 8);
            var chunk = new IsoChunk(cell);
            chunk.wx = Integer.parseInt(address[0]);
            chunk.wy = Integer.parseInt(address[1]);
            var sprites = new HashMap<String, IsoSprite>();
            for (Tile tile : tiles) {
                var square = chunk.getGridSquare(tile.x, tile.y, tile.z);
                if (square == null) {
                    square = new IsoGridSquare(cell, null, chunk.wx * 8 + tile.x, chunk.wy * 8 + tile.y, tile.z);
                    chunk.setSquare(tile.x, tile.y, tile.z, square);
                }
                var sprite = sprites.computeIfAbsent(tile.sprite, name -> {
                    var result = new IsoSprite();
                    result.setName(name);
                    result.texture = textures.get(name);
                    result.solidfloor = true;
                    return result;
                });
                square.getObjects().add(new IsoObject(cell, square, sprite));
            }

            var recipe = WorldMesher.gather(chunk, 0, 0, false, false, false);
            var mesh = Cook.vertices(recipe);
            if (recipe.floor == null || recipe.floor.layers() != tiles.size() || !mesh.verts().hasRemaining())
                throw new IllegalStateException("Original Viewpoint mesher did not consume the street chunk");
            int pixels = bake(new FloorPage(chunk.wx, chunk.wy, 0, recipe.floor,
                new FloorArt[FloorPage.NEIGHBOURS.length]));
            System.out.println("Original Viewpoint rendered " + recipe.floor.layers()
                + " captured street layers into " + pixels + " nontransparent pixels");
        } finally {
            if (window != 0) glfwDestroyWindow(window);
            glfwTerminate();
        }
    }

    private static void loadTextures(Path pack, Set<String> names, Map<String, Texture> textures) throws Exception {
        try (var file = new BufferedInputStream(Files.newInputStream(pack))) {
            if (!Arrays.equals(file.readNBytes(4), new byte[] {'P', 'Z', 'P', 'K'}) || readInt(file) != 1)
                throw new IOException("Unexpected stock texture pack format");
            int pages = readInt(file);
            for (int page = 0; page < pages && !names.isEmpty(); page++) {
                String pageName = ReadString(file);
                int entries = readInt(file);
                readInt(file); // Alpha mask flag.
                var used = new ArrayList<Region>();
                for (int i = 0; i < entries; i++) {
                    String name = ReadString(file);
                    if (names.contains(name)) {
                        used.add(new Region(name, readInt(file), readInt(file), readInt(file), readInt(file),
                            readInt(file), readInt(file)));
                        file.skipNBytes(8);
                    } else {
                        file.skipNBytes(32);
                    }
                }
                int bytes = readInt(file);
                if (used.isEmpty()) {
                    file.skipNBytes(bytes);
                    continue;
                }
                try (var image = new BufferedInputStream(new ByteArrayInputStream(file.readNBytes(bytes)))) {
                    var atlas = new TextureID(image, pageName, false);
                    for (Region r : used) {
                        var texture = new Texture(atlas, r.name, r.x, r.y, r.width, r.height);
                        texture.setOffsetX(r.offsetX);
                        texture.setOffsetY(r.offsetY);
                        textures.put(r.name, texture);
                        names.remove(r.name);
                    }
                }
            }
        }
    }

    private static int bake(FloorPage page) throws Exception {
        int size = 160;
        var slicer = Class.forName("viewpoint.render.FloorSlices");
        var slicesConstructor = slicer.getDeclaredConstructor(int.class, int.class, int.class, boolean.class);
        slicesConstructor.setAccessible(true);
        Object slices = slicesConstructor.newInstance(size, 1, 1, false);
        var bakerClass = Class.forName("viewpoint.render.FloorBaker");
        var bakerConstructor = bakerClass.getDeclaredConstructor();
        bakerConstructor.setAccessible(true);
        Object baker = bakerConstructor.newInstance();

        int slot = (int) method(slicer, "take", long.class).invoke(slices, page.key());
        method(bakerClass, "bake", Class.forName("viewpoint.render.FloorBakeSource"), slicer,
            int.class, int.class, int.class).invoke(baker, page, slices, slot, page.wx * 8 - 1, page.wy * 8 - 1);
        int texture = (int) method(slicer, "texture", int.class).invoke(slices, slot);
        int layer = (int) method(slicer, "layer", int.class).invoke(null, slot);
        var pixels = BufferUtils.createByteBuffer(size * size * 4);
        glGetTextureSubImage(texture, 0, 0, 0, layer, size, size, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
        int count = 0;
        for (int i = 3; i < pixels.capacity(); i += 4) {
            if (pixels.get(i) != 0) count++;
        }
        if (count == 0 || glGetError() != GL_NO_ERROR)
            throw new IllegalStateException("Original Viewpoint shaders did not produce a valid floor texture");
        return count;
    }

    private static Method method(Class<?> type, String name, Class<?>... parameters) throws Exception {
        Method method = type.getDeclaredMethod(name, parameters);
        method.setAccessible(true);
        return method;
    }
}
