package pzre.animation;

import java.io.BufferedWriter;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.EnumSet;
import java.util.HashSet;
import java.util.List;
import java.util.Map;
import java.util.Set;
import java.util.TreeMap;
import jassimp.AiAnimation;
import jassimp.AiBuiltInWrapperProvider;
import jassimp.AiMesh;
import jassimp.AiNode;
import jassimp.AiPostProcessSteps;
import jassimp.AiScene;
import jassimp.Jassimp;
import jassimp.JassimpLibraryLoader;
import org.lwjgl.util.vector.Quaternion;
import org.lwjgl.util.vector.Vector4f;
import zombie.asset.AssetPath;
import zombie.core.skinnedmodel.animation.AnimationClip;
import zombie.core.skinnedmodel.animation.Keyframe;
import zombie.core.skinnedmodel.model.AnimationAsset;
import zombie.core.skinnedmodel.model.ModelMesh;
import zombie.core.skinnedmodel.model.SkinningData;
import zombie.core.skinnedmodel.model.jassimp.JAssImpImporter;
import zombie.core.skinnedmodel.model.jassimp.ProcessedAiScene;
import zombie.core.skinnedmodel.model.jassimp.ProcessedAiSceneParams;

/** Exports the stock animation importer's local bone tracks for the fork's X-file baker. */
public final class WorkshopAnimationImport {
    private static final int TICKS_PER_SECOND = 48_000;
    private static final Set<AiPostProcessSteps> IMPORT_FLAGS = EnumSet.of(
            AiPostProcessSteps.MAKE_LEFT_HANDED, AiPostProcessSteps.REMOVE_REDUNDANT_MATERIALS);
    private static final AiBuiltInWrapperProvider WRAPPER = new AiBuiltInWrapperProvider();

    private final AiMesh referenceMesh;
    private final SkinningData humanSkin;

    private WorkshopAnimationImport(Path humanModel) throws IOException {
        AiScene scene = Jassimp.importFile(humanModel.toString(), IMPORT_FLAGS);
        referenceMesh = meshWithBones(scene);
        if (referenceMesh == null) throw new IOException("The stock Human mesh has no skinning data.");
        var model = new ModelMesh(new AssetPath(humanModel.toString()), null, new ModelMesh.MeshAssetParams());
        skeleton(scene, null, false).applyToMesh(model, JAssImpImporter.LoadMode.AnimationOnly, false, null);
        humanSkin = model.skinningData;
        if (humanSkin == null) throw new IOException("The stock importer could not build the Human skeleton.");
    }

    public static void main(String[] arguments) throws IOException {
        if (arguments.length != 4) throw new IllegalArgumentException("Expected the Assimp library, Human mesh, job list and output folder.");
        String library = Path.of(arguments[0]).toAbsolutePath().toString();
        Jassimp.setLibraryLoader(new JassimpLibraryLoader() {
            @Override public void loadLibrary() { System.load(library); }
        });
        var importer = new WorkshopAnimationImport(Path.of(arguments[1]));
        Path output = Files.createDirectories(Path.of(arguments[3]));
        List<String> inputs = Files.readAllLines(Path.of(arguments[2]), StandardCharsets.UTF_8);
        try (var manifest = Files.newBufferedWriter(output.resolve("clips.tsv"), StandardCharsets.UTF_8)) {
            for (int job = 0; job < inputs.size(); job++) {
                try {
                    importer.convert(Path.of(inputs.get(job)), job, output, manifest);
                } catch (IOException | RuntimeException failure) {
                    String reason = failure.getMessage();
                    row(manifest, job, "error", "", reason == null ? failure.getClass().getSimpleName() : reason);
                }
            }
        }
    }

    private void convert(Path input, int job, Path output, BufferedWriter manifest) throws IOException {
        AiScene scene = Jassimp.importFile(input.toString(), IMPORT_FLAGS);
        if (scene == null || scene.getNumAnimations() == 0) throw new IOException("The file has no skeletal animations.");
        boolean borrowedMesh = meshWithBones(scene) == null;
        if (borrowedMesh) scene.getMeshes().add(referenceMesh);
        try {
            AiNode root = scene.getSceneRoot(WRAPPER);
            if (root == null) throw new IOException("The animation has no scene root.");
            boolean human = root.findNode("Dummy01") != null || root.findNode("Bip01") != null;
            var animation = new AnimationAsset(new AssetPath(input.toString()), null, new AnimationAsset.AnimationAssetParams());
            skeleton(scene, human ? humanSkin : null, true).applyToAnimation(animation);
            Set<String> emitted = new HashSet<>();
            int outputCount = 0;
            for (AiAnimation source : scene.getAnimations()) {
                String name = clipName(source.getName());
                AnimationClip clip = animation.animationClips.get(name);
                if (clip == null || !emitted.add(name)) continue;
                String file = job + "-" + outputCount + ".x";
                Path target = output.resolve(file);
                try {
                    writeClip(clip, target);
                    row(manifest, job, "clip", file, name);
                    outputCount++;
                } catch (IOException | IllegalArgumentException failure) {
                    Files.deleteIfExists(target);
                    row(manifest, job, "clip-error", name, failure.getMessage());
                }
            }
            if (outputCount == 0) throw new IOException("The stock importer produced no writable bone tracks.");
        } finally {
            if (borrowedMesh) scene.getMeshes().remove(referenceMesh);
            JAssImpImporter.takeOutTheTrash(scene);
        }
    }

    private static ProcessedAiScene skeleton(AiScene scene, SkinningData skin, boolean applyModifier) {
        ProcessedAiSceneParams parameters = ProcessedAiSceneParams.create();
        parameters.scene = scene;
        parameters.mode = JAssImpImporter.LoadMode.AnimationOnly;
        parameters.skinnedTo = skin;
        parameters.animBonesScaleModifier = applyModifier ? 0.01f : 1f;
        if (applyModifier) {
            var rotation = new Quaternion();
            rotation.setFromAxisAngle(new Vector4f(1f, 0f, 0f, -(float) Math.PI / 2f));
            parameters.animBonesRotateModifier = rotation;
        }
        return ProcessedAiScene.process(parameters);
    }

    private static AiMesh meshWithBones(AiScene scene) {
        for (AiMesh mesh : scene.getMeshes()) if (mesh.hasBones()) return mesh;
        return null;
    }

    private static String clipName(String label) {
        int separator = label.indexOf('|');
        return (separator > 0 ? label.substring(separator + 1) : label).trim();
    }

    private static void row(BufferedWriter output, int job, String status, String file, String label) throws IOException {
        output.write(job + "\t" + status + "\t" + cell(file) + "\t" + cell(label));
        output.newLine();
    }

    private static String cell(String value) {
        return value == null ? "" : value.replace('\t', ' ').replace('\r', ' ').replace('\n', ' ');
    }

    private static void writeClip(AnimationClip clip, Path target) throws IOException {
        Map<String, TreeMap<Long, Keyframe>> bones = new TreeMap<>();
        for (Keyframe frame : clip.getKeyframes()) {
            if (frame.boneName == null || frame.boneName.isBlank()) continue;
            bones.computeIfAbsent(frame.boneName, name -> new TreeMap<>()).put(ticks(frame.time), frame);
        }
        if (bones.isEmpty()) throw new IOException("The clip has no keyed bones.");
        long duration = ticks(clip.getDuration());
        // The fork's X reader needs a positive end time for a static pose.
        if (duration == 0 && bones.values().stream().allMatch(keys -> keys.lastKey() == 0))
            duration = TICKS_PER_SECOND / 60;

        try (var file = Files.newBufferedWriter(target, StandardCharsets.UTF_8)) {
            file.write("xof 0303txt 0032\nAnimTicksPerSecond { 48000; }\nAnimationSet WorkshopClip {\n");
            for (var bone : bones.entrySet()) {
                var keys = bone.getValue();
                if (keys.lastKey() < duration) keys.put(duration, keys.lastEntry().getValue());
                file.write(" Animation {\n  { " + boneToken(bone.getKey()) + " }\n");
                writeTrack(file, keys, 0);
                writeTrack(file, keys, 1);
                writeTrack(file, keys, 2);
                file.write(" }\n");
            }
            file.write("}\n");
        }
    }

    private static String boneToken(String name) throws IOException {
        if (name.chars().anyMatch(c -> Character.isISOControl(c) || c == '"' || c == '\\'))
            throw new IOException("The clip contains an unsupported bone name.");
        return name.matches("[A-Za-z_0-9.:-]+") ? name : '"' + name + '"';
    }

    private static long ticks(float seconds) throws IOException {
        double samples = (double) seconds * TICKS_PER_SECOND;
        if (!Double.isFinite(samples) || samples < 0 || samples > 0xffff_ffffL)
            throw new IOException("The clip contains an invalid key time or duration.");
        return Math.round(samples);
    }

    private static void writeTrack(BufferedWriter file, TreeMap<Long, Keyframe> frames, int kind) throws IOException {
        file.write("  AnimationKey {\n   " + kind + ";\n   " + frames.size() + ";\n");
        int remaining = frames.size();
        for (var entry : frames.entrySet()) {
            Keyframe frame = entry.getValue();
            float[] values;
            if (kind == 0) {
                var q = frame.rotation;
                // The fork's X reader conjugates the scalar-first quaternion.
                values = q == null ? new float[]{1f, 0f, 0f, 0f} : new float[]{q.w, -q.x, -q.y, -q.z};
            } else if (kind == 1) {
                var s = frame.scale;
                values = s == null ? new float[]{1f, 1f, 1f} : new float[]{s.x, s.y, s.z};
            } else {
                var p = frame.position;
                values = p == null ? new float[3] : new float[]{p.x, p.y, p.z};
            }
            var line = new StringBuilder().append("   ").append(entry.getKey()).append(';').append(values.length).append(';');
            for (int component = 0; component < values.length; component++) {
                if (!Float.isFinite(values[component])) throw new IOException("The clip contains a non-finite bone transform.");
                if (component > 0) line.append(',');
                line.append(values[component]);
            }
            file.write(line.append(--remaining == 0 ? ";;;\n" : ";;,\n").toString());
        }
        file.write("  }\n");
    }
}
