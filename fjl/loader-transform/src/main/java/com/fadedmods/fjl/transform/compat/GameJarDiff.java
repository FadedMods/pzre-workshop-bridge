package com.fadedmods.fjl.transform.compat;

import org.objectweb.asm.ClassReader;
import org.objectweb.asm.tree.ClassNode;

import java.io.IOException;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;
import java.util.Map;
import java.util.TreeMap;
import java.util.TreeSet;
import java.util.jar.JarFile;

/** Static comparison of the classes that supply PZ and Kahlua references. */
public final class GameJarDiff {
    public record Change(String className, List<String> removedMembers, List<String> addedMembers,
                         List<String> changedMemberFlags, boolean hierarchyChanged, boolean classFlagsChanged) {}

    public record Report(int baselineClasses, int currentClasses, List<String> addedClasses,
                         List<String> removedClasses, List<String> changedClasses, List<Change> structuralChanges) {}

    private GameJarDiff() {}

    public static Report compare(Path baseline, Path current) throws IOException {
        try (var before = new JarFile(baseline.toFile(), false); var after = new JarFile(current.toFile(), false)) {
            var oldClasses = classNames(before);
            var newClasses = classNames(after);
            List<String> changed = new ArrayList<>();
            List<Change> structural = new ArrayList<>();
            for (String name : oldClasses) {
                if (!newClasses.contains(name)) {
                    continue;
                }
                byte[] oldBytes = read(before, name);
                byte[] newBytes = read(after, name);
                if (!Arrays.equals(oldBytes, newBytes)) {
                    changed.add(name);
                    compareClass(name, classNode(oldBytes), classNode(newBytes), structural);
                }
            }
            return new Report(oldClasses.size(), newClasses.size(),
                    newClasses.stream().filter(name -> !oldClasses.contains(name)).toList(),
                    oldClasses.stream().filter(name -> !newClasses.contains(name)).toList(),
                    List.copyOf(changed), List.copyOf(structural));
        }
    }

    private static TreeSet<String> classNames(JarFile jar) {
        TreeSet<String> names = new TreeSet<>();
        jar.stream().map(entry -> entry.getName())
                .filter(name -> (name.startsWith("zombie/") || name.startsWith("se/krka/")) && name.endsWith(".class"))
                .map(name -> name.substring(0, name.length() - ".class".length()))
                .forEach(names::add);
        return names;
    }

    private static byte[] read(JarFile jar, String name) throws IOException {
        try (var stream = jar.getInputStream(jar.getJarEntry(name + ".class"))) {
            return stream.readAllBytes();
        }
    }

    private static ClassNode classNode(byte[] bytes) {
        ClassNode node = new ClassNode();
        new ClassReader(bytes).accept(node, ClassReader.SKIP_CODE | ClassReader.SKIP_DEBUG | ClassReader.SKIP_FRAMES);
        return node;
    }

    private static void compareClass(String name, ClassNode before, ClassNode after, List<Change> structural) {
        Map<String, Integer> oldMembers = members(before);
        Map<String, Integer> newMembers = members(after);
        var removed = oldMembers.keySet().stream().filter(key -> !newMembers.containsKey(key)).toList();
        var added = newMembers.keySet().stream().filter(key -> !oldMembers.containsKey(key)).toList();
        var flags = oldMembers.keySet().stream().filter(key ->
                newMembers.containsKey(key) && !newMembers.get(key).equals(oldMembers.get(key))).toList();
        boolean hierarchyChanged = !java.util.Objects.equals(before.superName, after.superName)
                || !before.interfaces.equals(after.interfaces);
        boolean classFlagsChanged = before.access != after.access;
        if (!removed.isEmpty() || !added.isEmpty() || !flags.isEmpty() || hierarchyChanged || classFlagsChanged) {
            structural.add(new Change(name, removed, added, flags, hierarchyChanged, classFlagsChanged));
        }
    }

    private static Map<String, Integer> members(ClassNode node) {
        Map<String, Integer> members = new TreeMap<>();
        node.fields.forEach(field -> members.put(field.name + ":" + field.desc, field.access));
        node.methods.forEach(method -> members.put(method.name + method.desc, method.access));
        return members;
    }
}
