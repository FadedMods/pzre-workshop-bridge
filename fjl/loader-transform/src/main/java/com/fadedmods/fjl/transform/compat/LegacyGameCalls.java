package com.fadedmods.fjl.transform.compat;

import org.objectweb.asm.ClassReader;
import org.objectweb.asm.ClassVisitor;
import org.objectweb.asm.ClassWriter;
import org.objectweb.asm.MethodVisitor;

import java.util.HashMap;
import java.util.List;
import java.util.Map;
import java.util.Set;
import java.util.function.Consumer;

import static com.fadedmods.fjl.transform.compat.GameCompatibilityPlan.*;
import static org.objectweb.asm.Opcodes.*;

/** Rewrites verified legacy instructions in admitted mod bytecode. */
public final class LegacyGameCalls {
    public static final LegacyGameCalls NONE = new LegacyGameCalls(Set.of());

    private static final String HIT_DATA_ARGS = "(Lzombie/characters/IsoLivingCharacter;Lzombie/inventory/types/HandWeapon;Lzombie/iso/IsoMovingObject;";
    private static final String HIT_DATA_RESULT = ")L" + HIT_DATA + ";";

    enum Alias {
        LOCAL(ISO_PLAYER, "getPlayers", "()" + ARRAY_LIST, INVOKESTATIC),
        SERVER(GameCompatibilityPlan.SERVER, "getPlayers", "()" + ARRAY_LIST, INVOKESTATIC),
        SERVER_BUFFER(GameCompatibilityPlan.SERVER, "getPlayers", "(" + ARRAY_LIST + ")" + ARRAY_LIST, INVOKESTATIC),
        CLIENT(GameCompatibilityPlan.CLIENT, "getPlayers", "()" + ARRAY_LIST, INVOKEVIRTUAL),
        ONLINE(GLOBALS, "getOnlinePlayers", "()" + ARRAY_LIST, INVOKESTATIC),
        LUA_FILE(PROTOTYPE, "file", STRING, GETFIELD),
        LUA_FILENAME(PROTOTYPE, "filename", STRING, GETFIELD),
        SAVE_WORLD(CORE, "gameSaveWorld", STRING, GETSTATIC),
        CALCULATE_HIT_DATA(COMBAT_MANAGER, "calculateHitData", HIT_DATA_ARGS + "Z" + HIT_DATA_RESULT, INVOKEVIRTUAL),
        UPDATE_BUILDINGS(ISO_CHUNK, "updateBuildings", "()V", INVOKEVIRTUAL),
        CHUNK_RENDERER(PERFORMANCE_SETTINGS, "fboRenderChunk", "Z", GETSTATIC);

        private final Member old;

        Alias(String owner, String name, String descriptor, int opcode) {
            old = new Member(owner, name, descriptor, opcode);
        }

        String symbol() { return old.owner() + "#" + old.name() + " " + old.descriptor(); }
    }

    private final Map<Member, Alias> aliases;

    LegacyGameCalls(Set<Alias> available) {
        Map<Member, Alias> byMember = new HashMap<>();
        for (Alias alias : available) byMember.put(alias.old, alias);
        aliases = Map.copyOf(byMember);
    }

    public boolean isEmpty() { return aliases.isEmpty(); }

    public List<String> symbols() {
        return aliases.values().stream().map(Alias::symbol).sorted().toList();
    }

    /** The original array is returned when no instruction changed. */
    public byte[] rewrite(byte[] bytes) {
        return rewrite(bytes, null);
    }

    public byte[] rewrite(byte[] bytes, Consumer<String> onAdapted) {
        if (isEmpty()) return bytes;
        ClassReader reader = new ClassReader(bytes);
        ClassWriter writer = new ClassWriter(reader, ClassWriter.COMPUTE_MAXS);
        boolean[] changed = {false};
        reader.accept(new ClassVisitor(ASM9, writer) {
            @Override
            public MethodVisitor visitMethod(int access, String name, String descriptor, String signature, String[] exceptions) {
                var method = super.visitMethod(access, name, descriptor, signature, exceptions);
                return new MethodVisitor(ASM9, method) {
                    @Override
                    public void visitMethodInsn(int opcode, String owner, String name, String desc, boolean isInterface) {
                        Alias alias = isInterface ? null : aliases.get(new Member(owner, name, desc, opcode));
                        if (alias == null) {
                            super.visitMethodInsn(opcode, owner, name, desc, isInterface);
                            return;
                        }
                        if (alias == Alias.LOCAL) {
                            // The old method returns a fresh mutable copy including unoccupied split-screen slots.
                            method.visitTypeInsn(NEW, "java/util/ArrayList");
                            method.visitInsn(DUP);
                            method.visitFieldInsn(GETSTATIC, ISO_PLAYER, "players", PLAYER_ARRAY);
                            method.visitMethodInsn(INVOKESTATIC, "java/util/Arrays", "asList", "([Ljava/lang/Object;)" + LIST, false);
                            method.visitMethodInsn(INVOKESPECIAL, "java/util/ArrayList", "<init>", "(Ljava/util/Collection;)V", false);
                        } else if (alias == Alias.CALCULATE_HIT_DATA) {
                            // The same calculation now records isMiss. The legacy hit call has no miss flag.
                            method.visitInsn(ICONST_0);
                            method.visitMethodInsn(opcode, owner, name, HIT_DATA_ARGS + "ZZ" + HIT_DATA_RESULT, false);
                        } else if (alias == Alias.UPDATE_BUILDINGS) {
                            // The removed method on final IsoChunk was empty. Preserve the receiver's null check.
                            method.visitMethodInsn(INVOKESTATIC, "java/util/Objects", "requireNonNull",
                                    "(Ljava/lang/Object;)Ljava/lang/Object;", false);
                            method.visitInsn(POP);
                        } else {
                            // These specific verified bodies still return an ArrayList, including the original live client list.
                            method.visitMethodInsn(opcode, owner, name, desc.replace(ARRAY_LIST, LIST), false);
                            method.visitTypeInsn(CHECKCAST, "java/util/ArrayList");
                        }
                        adapted(alias);
                    }

                    @Override
                    public void visitFieldInsn(int opcode, String owner, String name, String desc) {
                        Alias alias = aliases.get(new Member(owner, name, desc, opcode));
                        if (alias == null) {
                            super.visitFieldInsn(opcode, owner, name, desc);
                            return;
                        }
                        if (alias == Alias.CHUNK_RENDERER) {
                            // Verified IsoCell.render always dispatches to the chunk framebuffer renderer.
                            method.visitInsn(ICONST_1);
                        } else if (alias == Alias.SAVE_WORLD) {
                            method.visitMethodInsn(INVOKESTATIC, CORE, name, "()" + STRING, false);
                        } else {
                            method.visitFieldInsn(GETFIELD, PROTOTYPE, "origin", ORIGIN_TYPE);
                            method.visitMethodInsn(INVOKEVIRTUAL, ORIGIN, name, "()" + STRING, false);
                        }
                        adapted(alias);
                    }

                    private void adapted(Alias alias) {
                        changed[0] = true;
                        if (onAdapted != null) onAdapted.accept(alias.symbol());
                    }
                };
            }
        }, 0);
        return changed[0] ? writer.toByteArray() : bytes;
    }
}
