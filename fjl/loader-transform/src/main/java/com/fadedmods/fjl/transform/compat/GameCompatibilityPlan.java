package com.fadedmods.fjl.transform.compat;

import com.fadedmods.fjl.api.FJLLogger;
import com.fadedmods.fjl.api.game.FJLGameCompatibility.PlayerScope;
import com.fadedmods.fjl.transform.InstalledClassOverrideStage;
import org.objectweb.asm.ClassReader;
import org.objectweb.asm.Opcodes;
import org.objectweb.asm.tree.ClassNode;

import java.io.IOException;
import java.nio.file.Path;
import java.security.MessageDigest;
import java.security.NoSuchAlgorithmException;
import java.util.EnumMap;
import java.util.EnumSet;
import java.util.HashMap;
import java.util.HashSet;
import java.util.HexFormat;
import java.util.Map;
import java.util.jar.JarFile;

/** Resolves game bindings against effective bytecode without defining any game classes. */
public final class GameCompatibilityPlan {
    static final String ISO_PLAYER = "zombie/characters/IsoPlayer";
    static final String SERVER = "zombie/network/GameServer";
    static final String CLIENT = "zombie/network/GameClient";
    static final String GLOBALS = "zombie/Lua/LuaManager$GlobalObject";
    static final String PROTOTYPE = "se/krka/kahlua/vm/Prototype";
    static final String ORIGIN = "se/krka/kahlua/vm/ChunkOrigin";
    static final String COMBAT_MANAGER = "zombie/CombatManager";
    static final String HIT_DATA = COMBAT_MANAGER + "$HitData";
    static final String ISO_CHUNK = "zombie/iso/IsoChunk";
    static final String PERFORMANCE_SETTINGS = "zombie/core/PerformanceSettings";
    static final String CORE = "zombie/core/Core";
    private static final String ISO_CELL = "zombie/iso/IsoCell";
    private static final String FBO_RENDER_CELL = "zombie/iso/fboRenderChunk/FBORenderCell";
    private static final String CHOOSE_GAME_INFO = "zombie/gameStates/ChooseGameInfo";
    static final String ORIGIN_TYPE = "L" + ORIGIN + ";";
    static final String PLAYER_ARRAY = "[L" + ISO_PLAYER + ";";
    static final String STRING = "Ljava/lang/String;";
    static final String ARRAY_LIST = "Ljava/util/ArrayList;";
    static final String LIST = "Ljava/util/List;";

    // Verified target classes from B42.23.0-RC1 (1abdfefce2). A matching name or version
    // cannot establish ArrayList identity, slot semantics, or source-field equivalence.
    private static final Map<String, String> VERIFIED_RC1 = Map.ofEntries(
            Map.entry(ISO_PLAYER, "a0eac6432d3d8a434e27d447f43e4ebf6045e340a0979f379b86d794b6563ac5"),
            Map.entry(SERVER, "4463d6f068aa0482e0fc95ca5cefac1e35fe11df6c3d6d799bfc4189014d6cf6"),
            Map.entry(CLIENT, "0cb94490d2f60da261bf7f66a14e758e85d1e85d4ff95a0ae110d8ea56494ac0"),
            Map.entry(GLOBALS, "5b56a01680090b248726fbe31132a38852dcd1877d6f0ddf84993ce4c817f3ee"),
            Map.entry(PROTOTYPE, "39f1ccecc16a616978e64ecc349592c21f313ad4008a24de3748eb0a82ba402d"),
            Map.entry(ORIGIN, "386c773344de55edb4cef643e5132c66673a4e626c1ec6fbbce367f69016629b"),
            Map.entry(COMBAT_MANAGER, "8d6dbc031fa2cd22fdce734f0de0f3b934f0b49d6972aed5cb951637ad6fff28"),
            Map.entry(HIT_DATA, "5f37a0d14f975eddbf7d23e30df68783f583ce5c4c39600d35248aa6895d74fa"),
            Map.entry(ISO_CHUNK, "257abf277d84885a96ed6afba03788fa4743ff7088a984d996bef2eacac76bad"),
            Map.entry(ISO_CELL, "46d715e0ae656a2d5f7f6e36fadf8d3a538a9dc57c2555c534e66b7e17256a0f"),
            Map.entry(FBO_RENDER_CELL, "b119aee7b0850a2d9d711c65e778b64fdf1be036aa4d3d153ebee05de32c2a33"),
            Map.entry(PERFORMANCE_SETTINGS, "1c98ea6009874d272473092ff9c0780af06f392e5cfa9e42a3443048bdf57408"));

    // B42.23.0-RC2 (a394c913e1) retains the player-list semantics and exposes the save name through a getter.
    private static final Map<String, String> VERIFIED_RC2_CHANGES = Map.of(
            SERVER, "b2da26440612b5c0217df68b966ae325fb8f499897c1e56532d8c15e3d023f52",
            CLIENT, "08c052bf05be12d688eab22215ce0d10514296a5e76c0a553e7975f717cd5ec1",
            GLOBALS, "068701720ef65d3c14ffe8cf5bfc829cf52e60b260181bc5ecbf19b070bcaeea",
            CORE, "04d0efbe87d41510129f6d80baa21c5014926b0b56879c9d11e78b94ac01dbac");

    // PZ Optimized 0.4.7 retains the local player slots, final IsoChunk and
    // mandatory chunk framebuffer renderer. These class files match on RC1 and RC2.
    private static final Map<String, String> VERIFIED_PZ_OPTIMIZED_047 = Map.of(
            ISO_PLAYER, "ab316205a44cb21d69c5100e082ebf2648970de52ee1bc6d5aee649dfa942751",
            ISO_CHUNK, "109b906cde7aa6fae4599e69aba566984f2b3108f671b2af2d9d8d01f1f6527a",
            FBO_RENDER_CELL, "f66dcbc8d2a384a8a16d5fbe5708dce06e4229e50e6e5817b45e09fa9320622c",
            PERFORMANCE_SETTINGS, "11090e6ddf5692ac07e3f2593286f3c95647d05d5550722fd85112d8a88818c2");

    public record Member(String owner, String name, String descriptor, int opcode) {}
    public record LuaSource(Member origin, Member file, Member filename) {}
    private record GameClass(ClassNode header, boolean verified) {}

    public static final GameCompatibilityPlan EMPTY = new GameCompatibilityPlan(
            Map.of(), null, LegacyGameCalls.NONE, false);

    private final Map<PlayerScope, Member> players;
    private final LuaSource luaSource;
    private final LegacyGameCalls legacy;
    private final boolean renamedModIds;

    private GameCompatibilityPlan(Map<PlayerScope, Member> players, LuaSource luaSource, LegacyGameCalls legacy,
                                  boolean renamedModIds) {
        this.players = Map.copyOf(players);
        this.luaSource = luaSource;
        this.legacy = legacy;
        this.renamedModIds = renamedModIds;
    }

    public Map<PlayerScope, Member> players() { return players; }
    public LuaSource luaSource() { return luaSource; }
    public LegacyGameCalls legacy() { return legacy; }
    public boolean supportsRenamedModIds() { return renamedModIds; }

    public static GameCompatibilityPlan inspect(Path gameJar, InstalledClassOverrideStage overrides, FJLLogger logger) {
        if (gameJar == null) return EMPTY;
        Map<String, GameClass> classes = new HashMap<>();
        var owners = new HashSet<>(VERIFIED_RC1.keySet());
        owners.addAll(VERIFIED_RC2_CHANGES.keySet());
        owners.add(CHOOSE_GAME_INFO);
        try (var jar = new JarFile(gameJar.toFile(), false)) {
            for (String owner : owners) {
                try {
                    byte[] bytes = overrides.readTarget(owner, jar);
                    ClassNode header = new ClassNode();
                    new ClassReader(bytes).accept(header, ClassReader.SKIP_CODE | ClassReader.SKIP_DEBUG | ClassReader.SKIP_FRAMES);
                    if (header.name.equals(owner) && (header.access & Opcodes.ACC_PUBLIC) != 0) {
                        String fingerprint = sha256(bytes);
                        boolean verified = fingerprint.equals(VERIFIED_RC1.get(owner))
                                || fingerprint.equals(VERIFIED_RC2_CHANGES.get(owner))
                                || fingerprint.equals(VERIFIED_PZ_OPTIMIZED_047.get(owner));
                        classes.put(owner, new GameClass(header, verified));
                    }
                } catch (IOException | RuntimeException failure) {
                    logger.debug("Optional game compatibility class unavailable: " + owner + " (" + failure + ")");
                }
            }
        } catch (IOException failure) {
            logger.warn("Could not inspect game compatibility bindings in " + gameJar, failure);
            return EMPTY;
        }
        Map<PlayerScope, Member> players = new EnumMap<>(PlayerScope.class);
        bindPlayers(classes, players, PlayerScope.LOCAL, ISO_PLAYER, "getPlayers");
        bindPlayers(classes, players, PlayerScope.ONLINE, GLOBALS, "getOnlinePlayers");
        bindPlayers(classes, players, PlayerScope.SERVER, SERVER, "getPlayers");

        Member file = new Member(PROTOTYPE, "file", STRING, Opcodes.GETFIELD);
        Member filename = new Member(PROTOTYPE, "filename", STRING, Opcodes.GETFIELD);
        Member origin = null;
        if (!exists(classes, file) || !exists(classes, filename)) {
            origin = new Member(PROTOTYPE, "origin", ORIGIN_TYPE, Opcodes.GETFIELD);
            file = new Member(ORIGIN, "file", "()" + STRING, Opcodes.INVOKEVIRTUAL);
            filename = new Member(ORIGIN, "filename", "()" + STRING, Opcodes.INVOKEVIRTUAL);
        }
        LuaSource source = exists(classes, file) && exists(classes, filename)
                && (origin == null || exists(classes, origin)) ? new LuaSource(origin, file, filename) : null;

        EnumSet<LegacyGameCalls.Alias> aliases = EnumSet.noneOf(LegacyGameCalls.Alias.class);
        if (verified(classes, ISO_PLAYER)) aliases.add(LegacyGameCalls.Alias.LOCAL);
        if (verified(classes, SERVER)) aliases.addAll(EnumSet.of(LegacyGameCalls.Alias.SERVER, LegacyGameCalls.Alias.SERVER_BUFFER));
        if (verified(classes, CLIENT)) aliases.add(LegacyGameCalls.Alias.CLIENT);
        if (verified(classes, GLOBALS) && verified(classes, SERVER) && verified(classes, CLIENT)) {
            aliases.add(LegacyGameCalls.Alias.ONLINE);
        }
        if (verified(classes, PROTOTYPE) && verified(classes, ORIGIN)) {
            aliases.addAll(EnumSet.of(LegacyGameCalls.Alias.LUA_FILE, LegacyGameCalls.Alias.LUA_FILENAME));
        }
        if (verified(classes, COMBAT_MANAGER) && verified(classes, HIT_DATA)) {
            aliases.add(LegacyGameCalls.Alias.CALCULATE_HIT_DATA);
        }
        if (verified(classes, ISO_CHUNK)) aliases.add(LegacyGameCalls.Alias.UPDATE_BUILDINGS);
        if (verified(classes, PERFORMANCE_SETTINGS) && verified(classes, ISO_CELL) && verified(classes, FBO_RENDER_CELL)) {
            aliases.add(LegacyGameCalls.Alias.CHUNK_RENDERER);
        }
        if (verified(classes, CORE) && exists(classes, new Member(CORE, "gameSaveWorld", "()" + STRING, Opcodes.INVOKESTATIC))) {
            aliases.add(LegacyGameCalls.Alias.SAVE_WORLD);
        }
        LegacyGameCalls legacy = Boolean.parseBoolean(System.getProperty("fjl.legacyGameCalls", "true"))
                ? new LegacyGameCalls(aliases) : LegacyGameCalls.NONE;
        boolean renamedModIds = exists(classes, new Member(CHOOSE_GAME_INFO, "resolveModId",
                "(" + STRING + ")" + STRING, Opcodes.INVOKESTATIC));
        return new GameCompatibilityPlan(players, source, legacy, renamedModIds);
    }

    private static void bindPlayers(Map<String, GameClass> classes, Map<PlayerScope, Member> bindings,
                                    PlayerScope scope, String owner, String name) {
        for (String result : new String[]{LIST, ARRAY_LIST}) {
            var member = new Member(owner, name, "()" + result, Opcodes.INVOKESTATIC);
            if (exists(classes, member)) {
                bindings.put(scope, member);
                return;
            }
        }
    }

    private static boolean exists(Map<String, GameClass> classes, Member member) {
        GameClass target = classes.get(member.owner());
        if (target == null) return false;
        if (member.opcode() == Opcodes.GETFIELD) {
            return target.header().fields.stream().anyMatch(field -> field.name.equals(member.name())
                    && field.desc.equals(member.descriptor()) && isPublic(field.access, false));
        }
        return target.header().methods.stream().anyMatch(method -> method.name.equals(member.name())
                && method.desc.equals(member.descriptor()) && isPublic(method.access, member.opcode() == Opcodes.INVOKESTATIC));
    }

    private static boolean isPublic(int access, boolean expectStatic) {
        return (access & Opcodes.ACC_PUBLIC) != 0 && ((access & Opcodes.ACC_STATIC) != 0) == expectStatic;
    }

    private static boolean verified(Map<String, GameClass> classes, String owner) {
        GameClass gameClass = classes.get(owner);
        return gameClass != null && gameClass.verified();
    }

    private static String sha256(byte[] bytes) {
        try {
            return HexFormat.of().formatHex(MessageDigest.getInstance("SHA-256").digest(bytes));
        } catch (NoSuchAlgorithmException impossible) {
            throw new AssertionError(impossible);
        }
    }
}
