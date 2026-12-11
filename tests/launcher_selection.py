"""Check the WinForms Launch selection on a disposable install with a probe executable."""

import argparse
from pathlib import Path
import os
import shutil
import subprocess
import tempfile


REPO = Path(__file__).resolve().parents[1]
RUNTIME = Path("workshop-bridge/runtime")
HEADER = "pzre-workshop-runtime\t1\n"
CHILD = r"""
using System;
using System.Diagnostics;
using System.IO;

static class LaunchProbe {
    static void Main() {
        string file = Environment.GetEnvironmentVariable("PZRE_WORKSHOP_PROFILE");
        string runtime = Path.Combine("workshop-bridge", "runtime");
        File.Copy(Path.Combine(runtime, file), "received.tsv");
        File.Delete(Path.Combine(runtime, file));
        File.WriteAllText(Path.Combine(runtime, "loaded.tsv"),
            "session\t" + Process.GetCurrentProcess().Id + "\tok\tstarted\n" +
            "done\tready\tok\tok\n");
    }
}
"""
DRIVER = r"""
using System;
using System.Diagnostics;
using System.IO;
using System.Reflection;
using System.Threading;
using System.Threading.Tasks;
using System.Windows.Forms;

static class WindowProbe {
    static readonly BindingFlags Private = BindingFlags.Instance | BindingFlags.NonPublic;

    [STAThread]
    static void Main(string[] args) {
        AppContext.SetSwitch("Switch.System.IO.UseLegacyPathHandling", false);
        AppContext.SetSwitch("Switch.System.IO.BlockLongPaths", false);
        SynchronizationContext.SetSynchronizationContext(new WindowsFormsSynchronizationContext());
        var type = Assembly.LoadFrom(args[0]).GetType("PzreWorkshopBridge.BridgeWindow", true);
        using (var window = (Form)Activator.CreateInstance(type, true)) {
            var grid = (DataGridView)type.GetField("grid", Private).GetValue(window);
            var fork = (TextBox)type.GetField("fork", Private).GetValue(window);
            var status = (Label)type.GetField("status", Private).GetValue(window);
            fork.Text = args[1];
            Wait((Task)type.GetMethod("RefreshList", Private).Invoke(window, null));
            if (args.Length > 5 && args[5] == "mod") {
                var replace = (CheckBox)type.GetField("replaceNativeUi", Private).GetValue(window);
                if (replace.Checked) throw new Exception("An older profile enabled UI replacement by default.");
                replace.Checked = true;
            }
            bool foundOld = false, foundWorkshop = false, foundFjl = false;
            foreach (DataGridViewRow row in grid.Rows) {
                var mod = row.Tag;
                string id = (string)mod.GetType().GetProperty("Id").GetValue(mod);
                bool wasChecked = Equals(row.Cells[0].Value, true);
                if (wasChecked != (id == args[2]))
                    throw new Exception("The launcher did not restore the saved selection for " + id);
                if (id == args[2]) foundOld = true;
                if (id == args[3]) {
                    if (mod.GetType().GetProperty("WorkshopId").GetValue(mod) == null)
                        throw new Exception("The Workshop check requires a Steam copy of " + id);
                    foundWorkshop = true;
                }
                if (id == args[4]) {
                    var jars = (string[])mod.GetType().GetProperty("FjlJavaArchives").GetValue(mod);
                    if (jars.Length == 0) throw new Exception("No FJL JAR for " + id);
                    foundFjl = true;
                }
                row.Cells[0].Value = id == args[3] || id == args[4];
            }
            if (!(foundOld && foundWorkshop && foundFjl)) throw new Exception("Test mods are missing. " + status.Text);
            Wait((Task)type.GetMethod("PrepareSelection", Private).Invoke(window, new object[] { true }));
            if (!status.Text.StartsWith("Started PZ: RE.", StringComparison.Ordinal))
                throw new Exception(status.Text);
            string receipt = Path.Combine(args[1], "received.tsv");
            string report = Path.Combine(args[1], "workshop-bridge", "runtime", "loaded.tsv");
            var clock = Stopwatch.StartNew();
            while (!File.Exists(report) && clock.ElapsedMilliseconds < 10000) {
                Application.DoEvents();
                Thread.Sleep(20);
            }
            if (!File.Exists(receipt) || !File.Exists(report))
                throw new Exception("The probe did not receive its launch selection. " + status.Text);
        }
    }

    static void Wait(Task task) {
        while (!task.IsCompleted) {
            Application.DoEvents();
            Thread.Sleep(20);
        }
        task.GetAwaiter().GetResult();
    }
}
"""


def run(*arguments):
    return subprocess.run(
        list(map(str, arguments)), check=True, timeout=300, capture_output=True, text=True
    )


def compile_probe(work, name, source, references=()):
    framework = Path(os.environ["WINDIR"]) / "Microsoft.NET/Framework64/v4.0.30319"
    code, exe = work / (name + ".cs"), work / (name + ".exe")
    code.write_text(source, encoding="utf-8")
    run(framework / "csc.exe", "/nologo", "/platform:x64", f"/out:{exe}",
        *(f"/reference:{framework / ref}" for ref in references), code)
    return exe


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("fork", type=Path, help="Read the engine image from this installation")
    parser.add_argument("--installer", type=Path, default=REPO / "dist/PZRE-Workshop-Bridge.exe")
    parser.add_argument("--old-mod", default="RaxBuildMode")
    parser.add_argument("--workshop-mod", default="JomAgeZombies")
    parser.add_argument("--fjl-mod", default="PZOptimized")
    parser.add_argument("--replace-ui", action="store_true", help="Check the launcher's UI replacement option on deb8f98f7")
    args = parser.parse_args()
    installer = args.installer.resolve(strict=True)
    scratch = REPO / ".work"
    scratch.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="launcher-selection-", dir=scratch) as directory:
        work = Path(directory)
        fork = work / "fork"
        (fork / "pzre").mkdir(parents=True)
        shutil.copyfile(args.fork / "pz.exe", fork / "pz.exe")
        run(installer, "runtime-install", "--fork", fork)
        probe = compile_probe(work, "LaunchProbe", CHILD)
        # Exercise the real launcher with a child that only receives the profile and reports its PID.
        shutil.copyfile(probe, fork / "pz-workshop.exe")
        profile = fork / RUNTIME / "profile.tsv"
        profile.write_text(HEADER + f"mod\t{args.old_mod}\n", encoding="ascii")
        driver = compile_probe(work, "WindowProbe", DRIVER, ("System.Drawing.dll", "System.Windows.Forms.dll"))
        try:
            run(driver, installer, fork, args.old_mod, args.workshop_mod, args.fjl_mod, "mod" if args.replace_ui else "fork")
        except subprocess.CalledProcessError as error:
            raise AssertionError(error.stderr or error.stdout) from error
        received = (fork / "received.tsv").read_bytes()
        assert received == profile.read_bytes()
        rows = received.decode("utf-8").splitlines()
        assert {row.split("\t")[1] for row in rows if row.startswith("mod\t")} == {args.workshop_mod, args.fjl_mod}
        assert any(row.startswith("lua\t") and args.workshop_mod in row for row in rows)
        assert any(row.startswith(f"fjl\t{args.fjl_mod}\t") for row in rows)
        assert ("ui\tmod" in rows) == args.replace_ui
    print("WinForms Launch passed the current Steam and FJL selection to the probe process.")


if __name__ == "__main__":
    main()
