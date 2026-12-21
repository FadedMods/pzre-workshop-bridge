"""Small trace/import fixtures. No game, Steam or third-party modules required."""
import csv
import hashlib
import json
import os
from pathlib import Path
import sqlite3
import sys
from tempfile import TemporaryDirectory
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import LuaCoverage as coverage
import LuaFailureDiff as failures
import LuaPerformance as performance
from LuaBoot import verify_checks
from WorkshopRunReport import firearms_evidence, interaction_evidence


class CoverageTest(unittest.TestCase):
    def test_efz_needs_the_loader_exports_and_matching_save(self):
        phases = dict(active=["EscapeFromZomboidFirearms", "SWMG", "ProjectALifeNPCs"])
        checks = "script item key ammo magazines registration rounds parts variables stats assembly model js5 hands"
        with TemporaryDirectory() as directory:
            folder = Path(directory)
            for phase, action in (("create", "created"), ("reopen", "restored")):
                phases[phase] = dict(lua_failure_rows=0, harness_complete=True)
                log = "".join(f"PZRE-EFZ {check} ok value\n" for check in checks.split())
                log += "PZRE-EFZ java ok version=1.2.5.2 weaponDrawn=false\n"
                log += f"PZRE-EFZ inventory ok {action} gun round\n"
                (folder / (phase + ".log")).write_text(log)
                (folder / (phase + ".tsv")).write_text("java\tEscapeFromZomboidFirearms\tok\t\n")
            self.assertTrue(firearms_evidence(folder, phases, True)["same_saved_weapon_and_round"])
            created = (folder / "create.log").read_text()
            warmup = "PZRE-EFZ inventory ok created other gun\nharness: save world test\n"
            (folder / "create.log").write_text(warmup + created)
            self.assertTrue(firearms_evidence(folder, phases, True)["same_saved_weapon_and_round"])
            (folder / "create.log").write_text("PZRE-EFZ stats fail invalid\n" + warmup + created)
            with self.assertRaises(ValueError):
                firearms_evidence(folder, phases, True)
            (folder / "create.log").write_text(created)
            for bad in (log.replace("java ok", "java fail"), log.replace("js5 ok", "other ok"),
                        log.replace("1.2.5.2", "1.2.5.1"), log.replace("false", "nil"),
                        log.replace("hands ok", "hands fail"),
                        log.replace("gun round", "gun other"), log + "[TW] Java part not loaded\n",
                        log + "PZRE-EFZ java ok duplicate\n"):
                (folder / "reopen.log").write_text(bad)
                with self.assertRaises(ValueError):
                    firearms_evidence(folder, phases, True)
            (folder / "reopen.log").write_text(log)
            (folder / "reopen.tsv").write_text("java\tEscapeFromZomboidFirearms\tfail\tmissing\n")
            with self.assertRaises(ValueError):
                firearms_evidence(folder, phases, True)
            phases["active"].append("TimedActionHandsProbe")
            ready = ("Started ZombieBuddy Java mod zb.bridgeprobe.hands.owner.test\n"
                     "Lua session published after legacy Java startup\n")
            menu = "Lua executed: OnMainMenuEnter\n"
            for phase, text in (("create", created), ("reopen", log)):
                (folder / (phase + ".tsv")).write_text("java\tTimedActionHandsProbe\tok\t\n"
                                                       "java\tEscapeFromZomboidFirearms\tok\t\n")
                body = text.replace("hands ok value", "hands ok Lua and Java")
                (folder / (phase + ".log")).write_text(ready + menu + body)
            self.assertTrue(firearms_evidence(folder, phases, True)["create"]["test_plugin_started_before_menu"])
            (folder / "reopen.log").write_text(menu + ready + body)
            with self.assertRaisesRegex(ValueError, "startup-order"):
                firearms_evidence(folder, phases, True)

    def test_interaction_report_requires_projection_and_hyphenated_speech(self):
        checks = ["arrival", "prepare", "entrance", "fit", "visibility", "projection",
                  "player-speech", "conversation", "boundary", "board", "route", "exit"]
        log = "".join("PZRE-INTERACT " + key + " ok yes\n" for key in checks)
        log += ("PZRE-INTERACT strike ok 1 -> 0.5\nPZRE-INTERACT drive ok 22 at 1,2\n"
                "PZRE-INTERACT talk heard=1 answered=1\nPZRE-INTERACT speech drawn=1\n"
                "PZRE-INTERACT bubbles shown=1\n")
        phase = {"project_a_life": {"runtime_faults": 0}, "lua_failures_by_source": {}}
        phases = dict(create=phase, reopen=phase)
        with TemporaryDirectory() as tmp:
            folder = Path(tmp)
            (folder/"reopen.log").write_text(log + "PZRE-INTERACT restored ok 22\n")
            create = folder/"create.log"
            create.write_text(log)
            result = interaction_evidence(folder, phases, True)
            self.assertIn("player-speech", result["create"]["observed"])
            for bad in (log.replace("projection ok", "unrelated ok"),
                        log.replace("player-speech ok", "player-speech fail"),
                        log + "PZRE-INTERACT player-speech ok yes\n"):
                create.write_text(bad)
                with self.assertRaises(ValueError):
                    interaction_evidence(folder, phases, True)

    def test_exports_require_one_current_provider_and_no_duplicate_check(self):
        db=sqlite3.connect(":memory:")
        self.addCleanup(db.close)
        db.executescript(coverage.SCHEMA + coverage.VIEWS)
        db.executescript("""
            INSERT INTO runs VALUES('test',1,1,0,0,'boot',0,'');
            INSERT INTO mods VALUES(1,'M','local',NULL,NULL,NULL,NULL);
            INSERT INTO files(id,owner,path,module) VALUES(1,1,'a.lua','Data'),(2,1,'b.lua','data');
            INSERT INTO profile_files VALUES('test',1);
            INSERT INTO probes VALUES('test','module Data','ok','entries table');
        """)
        self.assertEqual(db.execute("SELECT file,activity,loaded FROM file_evidence ORDER BY file").fetchall(),
                         [(1,1,0),(2,0,0)])
        db.commit()
        for statement in ("INSERT INTO profile_files VALUES('test',2)",
                          "INSERT INTO excluded VALUES('test',2,'modified')",
                          "INSERT INTO probes VALUES('test','module data','fail','later')",
                          "UPDATE runs SET complete=0", "UPDATE probes SET status='fail'"):
            db.execute(statement)
            self.assertEqual(db.execute("SELECT * FROM module_exports").fetchall(),[])
            db.rollback()

    def test_failure_diff_separates_activity_from_success(self):
        with TemporaryDirectory() as root:
            old,new=(Path(root)/label for label in ("old","new"))
            for folder in (old,new):
                folder.mkdir()
                (folder/"profile.tsv").write_text("mod-root\tExample\tC:/A (B)/Mod\n",encoding="utf-8")
                (folder/"boot.log").write_text("harness: done",encoding="utf-8")
            path="C:/A (B)/Mod/file.lua"
            ready="done\tready\tok\n"
            (old/"boot.tsv").write_text(
                f"lua\t{path}\tfail\nlua\tOnTick ({path})\tfail\nlua\tOnTick ({path})\tfail\n"
                f"lua\tOnSave ({path})\tfail\n"+ready,encoding="utf-8")
            (new/"boot.tsv").write_text(f"lua\tOnTick ({path})\tok\nlua\tother.lua\tfail\n"+ready,encoding="utf-8")
            (new/"boot.trace").write_text(f"{path}\t3\treturn\tnative\tgetTime\t-\t-1\n",encoding="utf-8")
            rows=failures.compare(old,new)
            self.assertEqual([(r["mod"],r["event"],r["before_fail"],r["evidence"]) for r in rows],[
                ("Example","",1,"file activity only"),("Example","OnSave",1,"unconfirmed"),
                ("Example","OnTick",2,"explicit success"),("stock or other","",0,"new failure")])
            (new/"boot.log").write_text("harness: running",encoding="utf-8")
            with self.assertRaisesRegex(ValueError,"Incomplete"):
                failures.compare(old,new)
            (new/"profile.tsv").write_bytes(b"different")
            with self.assertRaisesRegex(ValueError,"identical profile"):
                failures.compare(old,new)

    def test_reject_mixed_builds_before_indexing(self):
        with TemporaryDirectory() as root:
            folder=Path(root)
            hashes=performance.binary_hashes(folder)
            for name in ("boot","reopen","create"):
                (folder/(name+".tsv")).touch()
                (folder/(name+".log")).touch()
            self.assertEqual(coverage.capture_builds([folder])["fully_identified_runs"],0)
            hashes.update(engine_sha256="engine",game_sha256="game",runtime_sha256="dll",launcher_sha256="exe")
            (folder/"boot.perf.json").write_text(json.dumps(hashes))
            self.assertEqual(coverage.capture_builds([folder],"exe")["fully_identified_runs"],1)
            with self.assertRaisesRegex(ValueError,"different launcher"):
                coverage.capture_builds([folder],"newer")
            for field in hashes:
                (folder/"reopen.perf.json").write_text(json.dumps({field:"different"}))
                with self.assertRaisesRegex(ValueError,field):
                    coverage.capture_builds([folder])

    def test_measurements_keep_binary_identity(self):
        with TemporaryDirectory() as root:
            fork=Path(root)
            self.assertEqual(performance.binary_hashes(fork),{})
            (fork/"pz.exe").write_bytes(b"stock")
            (fork/"PzreWorkshopRuntime.dll").write_bytes(b"runtime")
            record=performance.binary_hashes(fork)
            (fork/"PzreWorkshopRuntime.dll").write_bytes(b"replacement")
            self.assertNotEqual(record,performance.binary_hashes(fork))
            output=fork/"summary.csv"
            performance.write_table(output,[dict(group="test",profile="solo",**record)])
            with output.open(encoding="utf-8-sig") as f:
                row=next(csv.DictReader(f))
            self.assertEqual(row["engine_sha256"],hashlib.sha256(b"stock").hexdigest())
            self.assertEqual(row["runtime_sha256"],hashlib.sha256(b"runtime").hexdigest())
            self.assertEqual(row["game_sha256"],"")

    def test_summary_preserves_missing_measurements(self):
        with TemporaryDirectory() as root:
            run=Path(root)/"comparison"/"legacy"
            run.mkdir(parents=True)
            (run/"boot.log").write_text("harness: time world_data total_ms 327.9\n"
                "PZRE-COVERAGE extra test fail player busy\nPZRE-COVERAGE terrain unavailable\n"
                "PZRE-COVERAGE item ok\n",encoding="utf-8")
            (run/"boot.tsv").write_text("lua\tExample\tfail\tmessage\ndone\tready\tok\n",encoding="utf-8")
            rows=list(performance.summarize(run.parent))
            report=Path(root)/"timings.csv"
            performance.write_table(report,rows)
            with report.open(encoding="utf-8-sig") as f:
                row=next(csv.DictReader(f))
            self.assertEqual(row["world_data_ms"],"327.9")
            self.assertEqual(row["lua_failures"],"1")
            self.assertEqual(row["checks_failed"],"1")
            self.assertEqual(row["checks_unavailable"],"1")
            self.assertEqual(row["checks_passed"],"1")
            self.assertEqual(rows[0]["failed_checks"],[{"name":"extra test","detail":"player busy"}])
            self.assertEqual(row["wall_ms"],"")
            self.assertEqual(row["sampled_fps"],"")
            self.assertEqual(row["peak_working_set_bytes"],"")

    def test_timing_weights_frames_and_keeps_late_stalls(self):
        def window(frames,elapsed,cost):
            return dict(frames=frames,elapsed_ms=elapsed,p95_ms=cost,bridge_frame_ms_per_frame=cost,
                        lua_events_ms_per_frame=0,lua_ui_ms_per_frame=0)
        rows=[window(2,5000,2500),window(299,5000,25),window(99,5000,30),window(1,5000,5000)]
        sample=performance.after_warmup(rows)
        self.assertEqual(sample["sampled_frames"],100)
        self.assertEqual(sample["sampled_fps"],10)
        self.assertEqual(sample["bridge_frame_ms_per_frame"],79.7)
        self.assertEqual(sample["worst_window_p95_ms"],5000)
        self.assertFalse(performance.after_warmup(rows[:2]))

    def test_performance_export_uses_source_leaf(self):
        raw = r"OnTick E:\Private Folder\mods\Example Foo\Main.lua calls=7 total_ms=1.4 | OnLoad /home/me/test.lua calls=1 max_ms=2"
        self.assertEqual(performance.callback_labels(raw),
                         "OnTick Main.lua calls=7 total_ms=1.4 | OnLoad test.lua calls=1 max_ms=2")
        self.assertEqual(performance.callback_labels("OnTick"), "OnTick")

    def test_frame_windows_ignore_stale_pid_and_other_sessions(self):
        with TemporaryDirectory() as root:
            path=Path(root)/"frame-timing.tsv"
            old=b"pid\tframes\tp95_ms\ttop_lua_callbacks\n7\t300\t22.5\told\n"
            path.write_bytes(old+b"8\t500\t3.5\tother\n7\t301\t20.5\tOnTick\n")
            self.assertEqual(performance.frame_windows(path,len(old),7),
                             [{"frames":301, "p95_ms":20.5, "top_lua_callbacks":"OnTick"}])
            self.assertEqual(len(performance.frame_windows(path,0,7)),2)

    def test_engine_timings_do_not_assume_fps(self):
        log=("harness: time startup first_frame_ms 413.2 total_ms 450.4\n"
             "harness: time spawn own_grid ms 420.5  first_drawn ms 432.4  chunks 567\n"
             "harness: done, 61 frames, player at 1, 2, 0  (the sim waited for its chunks 2 frames)\n")
        result=performance.engine_metrics(log)
        self.assertEqual(result["startup"]["total_ms"],450.4)
        self.assertEqual(result["spawn"]["first_drawn_ms"],432.4)
        self.assertEqual(result["chunk_wait_frames"],2)
        self.assertNotIn("sampled_fps",result)

    def test_required_behavior_cannot_pass_on_boot_alone(self):
        success = "PZRE-COVERAGE actions ok completed\n"
        verify_checks(success + "PZRE-COVERAGE sprite registry ok test\n", ["actions","sprite registry"])
        for log in ("harness: done", "PZRE-COVERAGE actions fail error", success*2,
                    success+"PZRE-COVERAGE actions fail later", "PZRE-COVERAGE actions okay"):
            with self.assertRaises(RuntimeError):
                verify_checks(log, ["actions"])

    def test_lua_syntax(self):
        text = '''--[=[ ignored() ]=]
local str = "decoy()"
function MyAction:perform()
    Events.OnTick.Add(step)
    local foo = require "Hydration"
    local t = ISBaseTimedAction:derive("Drink")
    ISTimedActionQueue.add(self)
    player:getInventory():AddItem("water")
    mod[op](v)
    a["play"]()
end'''
        sites = list(coverage.sites(text))
        self.assertEqual([s[2] for s in sites], [
            "definition", "event", "require", "action", "action", "method", "method", "indirect", "indirect"])
        self.assertEqual(sites[2][3], "Hydration")
        self.assertEqual(sites[-1][3], "play")
        self.assertEqual(sites[1][:2], (4, 19))

    def test_evidence(self):
        with TemporaryDirectory() as tmp:
            root = Path(tmp)
            f = root/"client.lua"
            f.write_text("a()\nb()\nc()\nd(); d()\ne()\nrequire 'Hydration'\n"
                         "function TakeAction:perform() end\nfunction TakeAction:stop() end\n", encoding="utf-8")
            db = sqlite3.connect(":memory:")
            db.executescript(coverage.SCHEMA)
            ids = coverage.inventory(db, {"Mods":[{"Id":"Example","Folder":tmp,"Status":"ready",
                "LuaSources":[{"Path":str(f),"Phase":1,"Module":"Hydration"}]}]})
            (root/"profile.tsv").write_text(f"active\tExample\nlua\tHydration\t{f}\n", encoding="utf-8")
            (root/"create.tsv").write_text(
                f"lua\t{f}\tok\nlua\tOnTick ({f})\tfail\ndone\tready\tok\n", encoding="utf-8")
            (root/"create.log").write_text("PZRE-COVERAGE actions ok finished\nharness: done\nSaved Workshop ModData", encoding="utf-8")
            (root/"create.trace").write_text(
                "".join(f"{f}\t{n}\t{event}\t{kind}\t{name}\t-\t-1\n" for n,event,kind,name in [
                    (1,"return","native","a"), (2,"call","lua","b"), (3,"return","fallback","c"),
                    (4,"return","lua","d"), (5,"tail","lua","e")])
                +f"other.lua\t3\treturn\tlua\tcallback\t{f}\t7\n!truncated\n", encoding="utf-8")
            (root/"reopen.tsv").write_bytes((root/"create.tsv").read_bytes())
            (root/"reopen.log").write_text("harness: incomplete",encoding="utf-8")
            (root/"create.perf.json").write_text('{"wall_ms":1200.25,"frames":61}',encoding="utf-8")
            (root/"reopen.trace").write_text(f"{f}\t5\treturn\tnative\te\t-\t-1\n", encoding="utf-8")
            coverage.evidence(db, root, ids)
            db.executescript(coverage.VIEWS)
            report=coverage.report(db)
            self.assertEqual(db.execute("SELECT phase,wall_ms,frames,sampled_fps FROM performance JOIN runs USING(run)").fetchall(),
                             [("create",1200.25,61,None)])
            self.assertEqual(report["execution"],{"return observed":1,"entry observed":1,
                "fallback observed":1,"ambiguous":2,"unobserved":2})
            self.assertEqual(report["loaded"],1)
            self.assertEqual(report["path_evidence"][0]["files_selected"],1)
            self.assertEqual(report["path_evidence"][0]["files_with_activity"],1)
            self.assertEqual(report["unselected"],[])
            self.assertEqual(report["checks"][0]["name"],"actions")
            self.assertEqual(report["action_callback_candidates"],{"return observed":1,"unobserved":1})
            self.assertEqual([(r["name"],r["mods"],r["sites"]) for r in report["fallback_reach"]],
                             [("c",1,1)])
            self.assertEqual(db.execute("SELECT candidates,returned,unobserved FROM action_backlog").fetchall(),
                             [(2,1,1)])
            self.assertEqual(report["coverage"][0]["failures"],1)
            self.assertEqual(report["runs"][0]["malformed_or_truncated"],1)
            self.assertEqual(db.execute("SELECT provider FROM module_candidates").fetchone(),("Example",))
            os.utime(f,(f.stat().st_mtime+5, f.stat().st_mtime+5))
            db.execute("UPDATE runs SET run='old/'||run")
            db.execute("UPDATE performance SET run='old/'||run")
            db.execute("DELETE FROM calls")
            coverage.evidence(db,root,ids)
            self.assertEqual(db.execute("SELECT count(*) FROM calls").fetchone()[0],0)
            self.assertEqual(db.execute("SELECT count(*) FROM excluded").fetchone()[0],2)
            db.close()


if __name__=="__main__":
    unittest.main()
