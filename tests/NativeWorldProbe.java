import java.nio.file.Files;
import java.nio.file.Path;
import java.security.MessageDigest;
import java.util.ArrayList;
import java.util.HexFormat;
import java.util.Locale;

import pzre.bridge.Mod;
import pzre.bridge.NativeWorld;
import pzre.bridge.TownSprites;

public final class NativeWorldProbe implements Mod {
    @Override
    public void onGameBoot() {
        Thread worker = new Thread(this::verify, "PZ RE world probe");
        worker.setDaemon(true);
        worker.start();
    }

    private void verify() {
        try {
            MessageDigest digest = MessageDigest.getInstance("SHA-256");
            TownSprites sprites = TownSprites.load(Path.of("data", "town", "catalog.twnc.cbor"));
            double[][] positions = {{8066.5, 11711.5}, {8180.5, 11690.5}};
            String[] expected = {
                "8d927e6620b7de62c4c0e24f0af4b3d16fe6364424cb6fc377cb3df19ee1e894",
                "afb2b7eb60cf0fd80713e83068c8eb2f856a05d2eee7c8998c004b4bb5ab6c91"
            };
            String[] firstSprites = {"blends_street_01_96", "floors_exterior_tilesandstone_01_5"};
            long frame = 0;
            long deadline = System.nanoTime() + 30_000_000_000L;
            for (int i = 0; i < positions.length; i++) {
                double x = positions[i][0];
                double y = positions[i][1];
                int chunkX = (int) Math.floor(x / NativeWorld.TILES_PER_CHUNK);
                int chunkY = (int) Math.floor(y / NativeWorld.TILES_PER_CHUNK);
                boolean matched = false;
                while (!matched && System.nanoTime() < deadline) {
                    Thread.sleep(25);
                    NativeWorld.Snapshot sample = NativeWorld.captureAfter(frame);
                    if (sample == null)
                        continue;
                    if (sample.sequence() <= frame || !Float.isFinite(sample.zoom()) || sample.zoom() <= 0)
                        throw new AssertionError("Invalid frame sequence or camera zoom");
                    frame = sample.sequence();
                    if (Math.abs(x - sample.cameraX()) > 0.1 || Math.abs(y - sample.cameraY()) > 0.1)
                        continue;
                    for (NativeWorld.Chunk chunk : sample.chunks()) {
                        if (Math.abs(chunk.x() - chunkX) > 8 || Math.abs(chunk.y() - chunkY) > 8)
                            throw new AssertionError("Chunk is outside the requested camera radius");
                        if (chunk.x() != chunkX || chunk.y() != chunkY)
                            continue;
                        var records = chunk.records();
                        if (!records.isReadOnly() || Short.toUnsignedInt(records.getShort(0)) != 64)
                            throw new AssertionError("Invalid TWK4 tile payload");
                        var tiles = chunk.tiles();
                        if (tiles.size() < 64 || tiles.get(0).localX() != 0 || tiles.get(0).localY() != 0)
                            throw new AssertionError("Invalid decoded TWK4 tile list");
                        for (var tile : tiles)
                            for (int spriteId : tile.spriteIds())
                                sprites.name(spriteId);
                        String firstSprite = sprites.name(tiles.get(0).spriteIds().get(0));
                        if (!firstSprites[i].equals(firstSprite))
                            throw new AssertionError("Unexpected first sprite " + firstSprite);
                        digest.update(records);
                        String hash = HexFormat.of().formatHex(digest.digest());
                        if (!hash.equals(expected[i]))
                            throw new AssertionError("Unexpected chunk at " + chunkX + ", " + chunkY + " SHA-256 " + hash);
                        if (i == 0) {
                            var rows = new ArrayList<String>();
                            rows.add(chunkX + "\t" + chunkY);
                            for (var tile : tiles) {
                                for (int spriteId : tile.spriteIds())
                                    rows.add(tile.localX() + "\t" + tile.localY() + "\t" + tile.z()
                                        + "\t" + sprites.name(spriteId));
                            }
                            Files.write(Path.of("workshop-bridge", "runtime", "world-probe-tiles.tsv"), rows);
                        }
                        System.out.println("World probe decoded " + tiles.size() + " tile floors starting with " + firstSprite);
                        matched = true;
                    }
                }
                if (!matched)
                    throw new AssertionError("Timed out waiting for world frame around " + x + ", " + y);
                System.out.println(String.format(Locale.ROOT,
                    "World probe verified camera %.2f, %.2f and chunk %d, %d at frame %d", x, y, chunkX, chunkY, frame));
            }
            System.out.println("World probe verified both camera positions and streamed tile stacks");
        } catch (Exception | AssertionError error) {
            error.printStackTrace();
        }
    }
}
