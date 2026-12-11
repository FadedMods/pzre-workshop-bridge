"""Link the Rust weight adapter into a scratch copy of the Workshop Bridge."""

import argparse
from pathlib import Path
import shutil
import subprocess
import tempfile

import native_runtime


repo = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("rustc", type=Path)
parser.add_argument("fork", type=Path)
parser.add_argument("stock", type=Path)
parser.add_argument("java_home", type=Path)
args = parser.parse_args()
fork = args.fork.resolve()
assert fork.is_relative_to((repo / ".work").resolve()), "The Rust probe requires a disposable fork copy"
run = native_runtime.run
profile_path = fork / "workshop-bridge/runtime/profile.tsv"
profile = profile_path.read_bytes()


with tempfile.TemporaryDirectory(prefix="rust-item-", dir=repo / ".work") as directory:
    build = Path(directory)
    for folder in ("native", "src", "assets"):
        shutil.copytree(repo / folder, build / folder)
    shutil.copy2(repo / "build.ps1", build / "build.ps1")
    rust_object = build / "native/rust_item_weights.obj"
    subprocess.run([str(args.rustc), str(repo / "tests/RustItemWeightBridge.rs"), "--edition", "2021",
                    "--crate-type", "lib", "--emit", "obj", "-O", "-C", "panic=abort",
                    "-o", str(rust_object)], check=True)

    engine = build / "native/engine.cpp"
    source = engine.read_text(encoding="utf-8")
    replacements = (
        ("std::optional<float> ItemEdits::get(std::string_view id) const noexcept",
         'extern "C" float pzre_rust_read_item_weight(const float*) noexcept;\n'
         'extern "C" void pzre_rust_commit_item_weight(float*, float) noexcept;\n\n'
         'std::optional<float> ItemEdits::get(std::string_view id) const noexcept'),
        ("return edited == pending.end() ? *field : edited->second;",
         'static const bool announced = [] { log("Rust item weight adapter active"); return true; }();\n'
         '    (void)announced;\n'
         '    return pzre_rust_read_item_weight(edited == pending.end() ? field : &edited->second);'),
        ("*edit.first = edit.second;", "pzre_rust_commit_item_weight(edit.first, edit.second);"),
    )
    for original, replacement in replacements:
        assert source.count(original) == 1, original
        source = source.replace(original, replacement)
    engine.write_text(source, encoding="utf-8")
    with (build / "native/CMakeLists.txt").open("a", encoding="utf-8") as cmake:
        cmake.write('\nset(rust_object "${CMAKE_CURRENT_SOURCE_DIR}/rust_item_weights.obj")\n'
                    'set_source_files_properties("${rust_object}" PROPERTIES EXTERNAL_OBJECT TRUE GENERATED TRUE)\n'
                    'target_sources(PzreWorkshopRuntime PRIVATE "${rust_object}")\n')

    print("Building the temporary bridge with the Rust item adapter.", flush=True)
    build_log = run("pwsh", "-NoProfile", "-File", build / "build.ps1", "-JavaHome", args.java_home,
                    cwd=build, timeout=240)
    (repo / ".work/rust-item-build.log").write_text(build_log, encoding="utf-8")
    installer = build / "dist/PZRE-Workshop-Bridge.exe"
    native_runtime.INSTALLER = installer
    evidence = []

    def record_run(program, *arguments, **kwargs):
        output = run(program, *arguments, **kwargs)
        for line in output.splitlines():
            if ("Rust item weight adapter active" in line or "FJL called vanilla ScriptManager" in line or
                    "RuntimeLua example:" in line or "RuntimeJava example:" in line or
                    "harness: give 1 Hammer" in line):
                evidence.append(line)
        return output

    native_runtime.run = record_run
    try:
        native_runtime.verify(fork, build, args.java_home, args.stock)
        assert any("Rust item weight adapter active" in line for line in evidence)
        assert any("RuntimeLua example: 1.50 -> 0.75" in line for line in evidence)
        assert any("RuntimeJava example: 0.75 -> 0.60" in line for line in evidence)
        assert any("FJL called vanilla ScriptManager and edited the native item" in line for line in evidence)
        assert any("inventory 1 items, 0.29" in line for line in evidence)
        print("\n".join(dict.fromkeys(evidence)))
    finally:
        run(repo / "dist/PZRE-Workshop-Bridge.exe", "runtime-install", "--fork", fork)
        profile_path.write_bytes(profile)
