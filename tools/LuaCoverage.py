"""Index launcher-selected Lua sources and join opt-in runtime evidence. No mod code is executed."""
import argparse
from bisect import bisect_right
import csv
from hashlib import sha256
import json
from pathlib import Path
import re
import sqlite3

from StockCallInventory import TOKEN, IDENTIFIER
from LuaPerformance import after_warmup, probe_results

SCHEMA = """
CREATE TABLE mods(id INTEGER PRIMARY KEY, mod TEXT, source TEXT, package TEXT, version TEXT, status TEXT, blocker TEXT);
CREATE TABLE files(id INTEGER PRIMARY KEY, owner INTEGER REFERENCES mods, path TEXT, module TEXT, phase INTEGER,
                   digest TEXT, lines INTEGER, error TEXT);
CREATE TABLE sites(file INTEGER REFERENCES files, line INTEGER, col INTEGER, kind TEXT, symbol TEXT, name TEXT);
CREATE TABLE catalog(kind TEXT, owner TEXT, name TEXT, result TEXT);
CREATE TABLE bindings(run TEXT, kind TEXT, owner TEXT, name TEXT, binding TEXT);
CREATE TABLE events(run TEXT, file INTEGER REFERENCES files, event TEXT, status TEXT);
CREATE TABLE calls(run TEXT, file INTEGER REFERENCES files, line INTEGER, event TEXT, binding TEXT, name TEXT,
                   target INTEGER REFERENCES files, defined INTEGER);
CREATE TABLE runs(run TEXT PRIMARY KEY, complete INTEGER, trace INTEGER, truncated INTEGER, rows INTEGER,
                  phase TEXT, saved INTEGER, profile_sha256 TEXT);
CREATE TABLE performance(run TEXT PRIMARY KEY REFERENCES runs(run), started_utc TEXT,
                  wall_ms REAL, kernel_cpu_ms REAL, user_cpu_ms REAL, peak_working_set_bytes INTEGER,
                  peak_commit_bytes INTEGER, startup_ms REAL, world_data_ms REAL, frames INTEGER, chunk_wait_frames INTEGER,
                  sampled_frames INTEGER, sampled_fps REAL, worst_window_p95_ms REAL, lua_events_ms_per_frame REAL,
                  lua_ui_ms_per_frame REAL);
CREATE TABLE selection(run TEXT, mod TEXT);
CREATE TABLE profile_files(run TEXT, file INTEGER REFERENCES files, PRIMARY KEY(run,file));
CREATE TABLE excluded(run TEXT, file INTEGER REFERENCES files, reason TEXT, PRIMARY KEY(run,file));
CREATE TABLE fallbacks(run TEXT, api TEXT, result TEXT);
CREATE TABLE probes(run TEXT, name TEXT, status TEXT, detail TEXT);
CREATE TABLE failures(run TEXT, subsystem TEXT, source TEXT, location TEXT);
"""
VIEWS = r"""
CREATE INDEX sites_at ON sites(file,line,name);
CREATE INDEX modules_no_case ON files(module COLLATE NOCASE);
CREATE INDEX calls_at ON calls(file,line,name);
CREATE INDEX target_at ON calls(target,defined);
CREATE INDEX file_events ON events(file);
CREATE INDEX stock_name ON catalog(name);
CREATE INDEX bound_name ON bindings(name);
CREATE INDEX catalog_binding ON catalog(kind,owner,name);
CREATE INDEX bindings_by_run ON bindings(run,kind,owner,name);
CREATE VIEW api_map AS
    SELECT c.kind,c.owner,c.name,c.result,b.run,b.binding FROM catalog c
    LEFT JOIN bindings b ON b.kind=c.kind AND b.owner=c.owner AND b.name=c.name;
CREATE VIEW ambiguous AS SELECT file,line,name FROM sites WHERE kind!='definition'
    GROUP BY file,line,name HAVING count(*)>1;
CREATE VIEW execution AS
    SELECT file,line,name, max(binding='fallback') AS fallback,
           max(event='return' AND binding!='fallback') AS returned, max(event='call') AS entered
    FROM calls JOIN runs USING(run) WHERE complete AND file IS NOT NULL
    AND event IN ('call','return') GROUP BY file,line,name;
CREATE VIEW file_map AS
    SELECT f.id AS file, m.mod,m.source,m.package,f.path,f.module,f.phase,f.digest,f.lines,f.error,
           coalesce(e.loaded,0) AS loaded,coalesce(e.failed,0) AS failures
    FROM files f JOIN mods m ON m.id=f.owner LEFT JOIN
        (SELECT file,max(event='chunk' AND status='ok') AS loaded,sum(status='fail') AS failed
         FROM events JOIN runs USING(run) WHERE complete GROUP BY file) e ON f.id=e.file;
CREATE VIEW call_map AS
    SELECT s.file,f.mod,f.source,f.path,s.line,s.col,s.kind,s.symbol,s.name,
        CASE WHEN a.name IS NOT NULL AND e.name IS NOT NULL THEN 'ambiguous'
             WHEN e.fallback THEN 'fallback observed'
             WHEN e.returned THEN 'return observed'
             WHEN e.entered THEN 'entry observed'
             ELSE 'unobserved' END AS evidence
    FROM sites s JOIN file_map f ON f.file=s.file
    LEFT JOIN execution e ON s.file=e.file AND s.line=e.line AND s.name=e.name
    LEFT JOIN ambiguous a ON s.file=a.file AND s.line=a.line AND s.name=a.name
    WHERE s.kind!='definition';
CREATE VIEW callback_map AS
    SELECT f.mod,f.source,f.path,e.run,e.event,e.status
    FROM events e JOIN file_map f ON f.file=e.file JOIN runs r USING(run) WHERE e.event!='chunk' AND r.complete;
-- A data-only module may not call anything. Attribute an explicit require
-- check only to a unique, current provider in the same complete run.
CREATE VIEW module_exports AS
    WITH providers AS (
        SELECT run,file,1 AS current FROM profile_files
        UNION ALL SELECT run,file,0 FROM excluded
    )
    SELECT p.run, f.id AS file, f.module, p.detail
    FROM probes p JOIN runs r USING(run)
    JOIN files f ON f.module=substr(p.name,8) COLLATE NOCASE
    JOIN providers s ON s.run=p.run AND s.file=f.id
    WHERE r.complete AND substr(p.name,1,7)='module '
    GROUP BY p.run,p.name COLLATE NOCASE
    HAVING count(*)=1 AND min(s.current)=1 AND min(p.status='ok')=1;
CREATE VIEW file_evidence AS
    WITH selected AS (SELECT DISTINCT file FROM profile_files JOIN runs USING(run) WHERE complete),
    active AS (
        SELECT file FROM calls JOIN runs USING(run) WHERE complete AND file IS NOT NULL
        UNION SELECT target FROM calls JOIN runs USING(run) WHERE complete AND target IS NOT NULL
        UNION SELECT file FROM events JOIN runs USING(run) WHERE complete AND status='ok'
        UNION SELECT file FROM module_exports
    )
    SELECT f.*,selected.file IS NOT NULL AS in_profile,active.file IS NOT NULL AS activity
    FROM file_map f LEFT JOIN selected USING(file) LEFT JOIN active USING(file);
CREATE VIEW unresolved AS SELECT * FROM call_map WHERE evidence!='return observed';
-- Rank by independent packages first. Repeated calls and repeat captures
-- of the same file must not push a single busy mod to the top.
CREATE VIEW fallback_reach AS
    SELECT name, count(DISTINCT mod) AS mods,
           count(DISTINCT CASE WHEN source='local' THEN mod END) AS local_mods,
           count(DISTINCT CASE WHEN source='steam' THEN mod END) AS steam_mods,
           count(DISTINCT file) AS files, count(*) AS sites
    FROM call_map WHERE evidence='fallback observed' AND kind!='definition'
    GROUP BY name;
CREATE VIEW action_map AS SELECT * FROM call_map WHERE kind='action' OR
    symbol LIKE '%TimedAction%' OR symbol LIKE '%ActionQueue%';
CREATE VIEW routine_map AS
    WITH targets AS (
        SELECT target,defined,max(event='return') AS returned,max(event IN ('call','tail')) AS entered
        FROM calls JOIN runs USING(run) WHERE complete AND target IS NOT NULL AND binding='lua'
        GROUP BY target,defined
    )
    SELECT f.mod,f.source,f.path,s.line,s.col,s.symbol,s.name,
        CASE WHEN count(*) OVER (PARTITION BY s.file,s.line)>1 THEN 'ambiguous'
             WHEN t.returned THEN 'return observed'
             WHEN t.entered THEN 'entry observed' ELSE 'unobserved' END AS evidence
    FROM sites s JOIN file_map f ON s.file=f.file LEFT JOIN targets t ON t.target=s.file AND t.defined=s.line
    WHERE s.kind='definition';
CREATE VIEW action_callbacks AS SELECT * FROM routine_map WHERE
    name IN ('isValid','isValidStart','waitToStart','interruptWaitToStart','start','stop',
             'animEvent','update','perform','complete','getDuration') AND
    (lower(path) LIKE '%timedaction%' OR lower(symbol) LIKE '%action%');
CREATE VIEW probe_results AS
    SELECT p.run,p.name,p.status,p.detail,r.complete FROM probes p JOIN runs r USING(run);
CREATE VIEW action_backlog AS
    SELECT source,mod,path,COUNT(*) AS candidates,
           SUM(evidence='return observed') AS returned,
           SUM(evidence='entry observed') AS entered,
           SUM(evidence='ambiguous') AS ambiguous,
           SUM(evidence='unobserved') AS unobserved
    FROM action_callbacks GROUP BY source,mod,path
    HAVING SUM(evidence!='return observed')>0;
CREATE VIEW module_candidates AS
    SELECT f.mod,f.source,f.path,s.line,s.symbol,t.mod AS provider,t.path AS target
    FROM sites s JOIN file_map f ON f.file=s.file LEFT JOIN file_map t
      ON t.module=replace(s.symbol,'\','/') COLLATE NOCASE WHERE s.kind='require';
"""
KEYWORDS = set("if then do else elseif end for while in break return until repeat and or not local function true false nil goto".split())


def norm(s):
    return str(s).replace("/", "\\").casefold()


def lex(source):
    # Keep exact offsets. Skip comments and treat quoted and long literals as atomic.
    return [(m[0], m.start()) for m in TOKEN.finditer(source) if not m[0].startswith("--")]


def sites(source):
    starts = [0] + [m.end() for m in re.finditer("\n", source)]
    tokens = lex(source)
    def tok(i):
        return tokens[i][0] if 0 <= i < len(tokens) else ""
    def literal(s):
        if s.startswith(("'", '"')):
            return s[1:-1]
        if re.match(r"\[=*\[", s):
            n = s.index("[", 1) + 1
            return s[n:-n]
        return None
    for i, (word, pos) in enumerate(tokens):
        prev, nxt = tok(i-1), tok(i+1)
        line = bisect_right(starts, pos)
        location = (line, pos - starts[line-1] + 1)
        if word in (")", "]") and (nxt in ("(", "{") or literal(nxt) is not None):
            key = literal(prev) if word == "]" else None
            yield *location, "indirect", key or "<dynamic>", key or "<dynamic>"
            continue
        if not IDENTIFIER.fullmatch(word) or word in KEYWORDS:
            continue
        if nxt not in ("(", "{") and literal(nxt) is None:
            continue
        j = i
        while tok(j-1) in (".", ":") and IDENTIFIER.fullmatch(tok(j-2)):
            j -= 2
        symbol = "".join(t[0] for t in tokens[j:i+1])
        arg = tok(i+2) if nxt == "(" else nxt
        if tok(j-1) == "function":
            kind = "definition"
        elif word == "require" and j == i:
            kind, symbol = "require", literal(arg) or "<dynamic>"
        elif symbol.startswith("Events.") and word in ("Add", "Remove"):
            kind = "event"
        elif word == "derive" and literal(arg):
            kind, symbol = ("action" if "TimedAction" in symbol else "class"), literal(arg)
        elif "TimedActionQueue." in symbol or "TimedActionQueue:" in symbol:
            kind = "action"
        elif word in ("sendClientCommand","sendServerCommand","triggerEvent"):
            kind = "command"
        elif prev == ":":
            kind = "method"
        elif prev == ".":
            kind = "member"
        else:
            kind = "call"
        yield *location, kind, symbol, word


def stock(db, path):
    owners = {}
    rows = []
    for line in path.read_text(encoding="utf-8-sig").splitlines():
        t = line.split("\t")
        if t[0] == "C":
            for n in t[2].split(","):
                owners.setdefault(n, []).append(t[1])
        elif t[0] == "G":
            rows.append(("global","",t[1],t[2]))
        elif t[0] == "M":
            for owner in owners.get(t[1], []):
                rows.append(("static" if t[4]=="1" else "class",owner,t[2],t[3]))
    db.executemany("INSERT INTO catalog VALUES(?,?,?,?)", rows)


def inventory(db, catalog):
    ids = {}
    for idx, mod in enumerate(catalog["Mods"], 1):
        source = "steam" if mod.get("WorkshopId") else "local"
        db.execute("INSERT INTO mods VALUES(?,?,?,?,?,?,?)", (idx,mod["Id"],source,mod.get("WorkshopId"),
                   mod.get("ContentVersion"),mod["Status"],mod.get("RuntimeBlocker")))
        for lua in mod["LuaSources"]:
            path = Path(lua["Path"])
            relative = path.relative_to(mod["Folder"]).as_posix()
            error = digest = None
            source_text = ""
            try:
                raw = path.read_bytes()
                digest = sha256(raw).hexdigest()
                source_text = raw.decode("utf-8-sig")
            except UnicodeDecodeError:
                source_text = raw.decode("utf-8-sig", errors="replace")
                error = "non-UTF8"
            except OSError as exc:
                error = type(exc).__name__
            fid = db.execute("INSERT INTO files(owner,path,module,phase,digest,lines,error) VALUES(?,?,?,?,?,?,?)",
                             (idx,relative,lua["Module"],lua["Phase"],digest,len(source_text.splitlines()),error)).lastrowid
            ids[norm(path)] = fid
            db.executemany("INSERT INTO sites VALUES(?,?,?,?,?,?)", ((fid,*r) for r in sites(source_text)))
    return ids


def evidence(db, folder, ids):
    def rows(path):
        with path.open(encoding="utf-8-sig",errors="replace") as stream:
            for line in stream:
                yield line.rstrip("\r\n").split("\t")
    profile = list(rows(folder/"profile.tsv"))
    active = [r[1] for r in profile if r[0]=="active"]
    paths = {norm(r[2]):Path(r[2]) for r in profile if r[0]=="lua" and len(r)>2}
    for capture in sorted(folder.glob("*.tsv")):
        if capture.stem in {"api","profile"} or not capture.with_suffix(".log").exists():
            continue
        run = folder.name + "/" + capture.stem
        db.executemany("INSERT INTO selection VALUES(?,?)", ((run,m) for m in active))
        # Each phase uses a fresh log. Don't attribute historic traces to
        # source files that were replaced after the game finished that phase.
        cutoff = capture.with_suffix(".log").stat().st_mtime_ns
        valid = ids.copy()
        for key,path in paths.items():
            if key in valid and (not path.is_file() or path.stat().st_mtime_ns > cutoff):
                db.execute("INSERT INTO excluded VALUES(?,?,?)",(run,valid.pop(key),"missing or modified since capture"))
            elif key in valid:
                db.execute("INSERT INTO profile_files VALUES(?,?)",(run,valid[key]))
        complete = False
        for r in rows(capture):
            if len(r) < 3:
                continue
            kind, path, status = r[:3]
            if status=="fail" and kind in ("lua","java"):
                if kind=="java":
                    origin, location = "java",path
                else:
                    filename=path[:-1].split(" (",1)[-1] if path.endswith(")") and " (" in path else path
                    fid=valid.get(norm(filename))
                    match=db.execute("SELECT m.mod,f.path FROM files f JOIN mods m ON f.owner=m.id WHERE f.id=?",
                                     (fid,)).fetchone() if fid else None
                    origin,location = match or ("stock or other",Path(filename).name)
                db.execute("INSERT INTO failures VALUES(?,?,?,?)",(run,kind,origin,location))
            if kind == "done" and status == "ok":
                complete = True
            if kind == "api-fallback":
                db.execute("INSERT INTO fallbacks VALUES(?,?,?)",(run,path,r[3] if len(r)>3 else ""))
            if kind != "lua":
                continue
            event = "chunk"
            if path.endswith(")") and " (" in path:
                event,path = path[:-1].split(" (",1)
            fid = valid.get(norm(path))
            if fid:
                db.execute("INSERT INTO events VALUES(?,?,?,?)",(run,fid,event,status))
        api = folder/"api.tsv"
        if api.exists():
            for r in rows(api):
                if len(r)==3 and r[0]=="global":
                    r.insert(1,"")
                if len(r)==2 and r[0] in ("dynamic","fallback"):
                    r.extend(["",""])
                if len(r)==4:
                    db.execute("INSERT INTO bindings VALUES(?,?,?,?,?)",(run,*r))
        trace = capture.with_suffix(".trace")
        truncated = count = 0
        if trace.exists():
            for r in rows(trace):
                if len(r)!=7:
                    truncated += 1
                    continue
                src,line,event,binding,name,dst,defined = r
                if (event not in {"call","return","tail"} or binding not in {"native","lua","fallback"} or
                    not line.isdecimal() or not defined.lstrip("-").isdecimal()):
                    truncated += 1
                    continue
                caller, target = valid.get(norm(src)),valid.get(norm(dst))
                if caller or target:
                    db.execute("INSERT INTO calls VALUES(?,?,?,?,?,?,?,?)",
                               (run,caller,int(line),event,binding,name,target,int(defined)))
                    count += 1
        log = capture.with_suffix(".log").read_text(encoding="utf-8-sig",errors="replace")
        for check in probe_results(log):
            db.execute("INSERT INTO probes VALUES(?,?,?,?)",(run,*check))
        db.execute("INSERT INTO runs VALUES(?,?,?,?,?,?,?,?)",(run,complete and "harness: done" in log,
                   trace.exists(),truncated,count,capture.stem,"Saved Workshop ModData" in log,
                   sha256((folder/"profile.tsv").read_bytes()).hexdigest()))
        performance = capture.with_suffix(".perf.json")
        if performance.exists():
            m=json.loads(performance.read_text(encoding="utf-8"))
            sample=after_warmup(m.get("frame_windows",[]))
            db.execute("INSERT INTO performance VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)",(
                run,m.get("started_utc"),m.get("wall_ms"),m.get("kernel_cpu_ms"),m.get("user_cpu_ms"),
                m.get("peak_working_set_bytes"),m.get("peak_commit_bytes"),m.get("startup",{}).get("total_ms"),
                m.get("world_data",{}).get("total_ms"),m.get("frames"),m.get("chunk_wait_frames"),
                sample.get("sampled_frames"),sample.get("sampled_fps"),sample.get("worst_window_p95_ms"),
                sample.get("lua_events_ms_per_frame"),sample.get("lua_ui_ms_per_frame")))


def report(db):
    def dist(query):
        return dict(db.execute(query))
    def count(table):
        return db.execute("SELECT count(*) FROM "+table).fetchone()[0]
    fields = ("source","mod","files","selected","activity","loaded","failures","distinct_sites","returns","fallbacks","entries")
    return {
        "scope":"Lexical candidates from each LuaSources entry in this scan. Paths are relative to the mod root. Summaries count completed harness phases only. Activity includes explicit module export probes with a unique provider. A name and source line on a return indicate execution. Correct behavior needs its own check. Raw records include incomplete phases. Dynamic dispatch, aliases and branches require separate validation.",
        "module_exports": [dict(zip(("run","mod","path","module","detail"),row)) for row in db.execute("""
            SELECT e.run,f.mod,f.path,e.module,e.detail FROM module_exports e JOIN file_map f USING(file)
            ORDER BY e.run,f.mod,f.path
        """)],
        "mods": count("mods"), "files": count("files"),
        "mods_with_lua": count("(SELECT DISTINCT owner FROM files)"),
        "excluded_by_run": dist("SELECT run,count(*) FROM excluded GROUP BY run"),
        "mods_with_chunk_success": count("(SELECT DISTINCT source,mod FROM file_map WHERE loaded)"),
        "catalog_entries": count("catalog"),
        "known_fallbacks": count("(SELECT DISTINCT api FROM fallbacks JOIN runs USING(run) WHERE complete)"),
        "failure_rows": [dict(zip(("run","subsystem","source","location","rows"),r)) for r in db.execute("""
            SELECT run,subsystem,source,location,count(*) FROM failures JOIN runs USING(run)
            WHERE complete GROUP BY run,subsystem,source,location ORDER BY run,subsystem,source,location
        """)],
        "observed_callbacks": dist("SELECT status,count(*) FROM callback_map GROUP BY status"),
        "top_fallbacks": dist("""SELECT name,count(*) FROM call_map WHERE evidence='fallback observed'
            GROUP BY name ORDER BY count(*) DESC,name LIMIT 30"""),
        "fallback_reach": [dict(zip(("name","mods","local_mods","steam_mods","files","sites"),row))
            for row in db.execute("SELECT * FROM fallback_reach ORDER BY mods DESC,sites DESC,name")],
        "file_sources": dist("SELECT source,count(*) FROM file_map GROUP BY source"),
        "files_loaded_by_source": dist("SELECT source,count(*) FROM file_map WHERE loaded GROUP BY source"),
        "path_evidence": [dict(zip(("source","mods_selected","files_selected","files_with_activity"),r))
            for r in db.execute("""SELECT source,count(DISTINCT CASE WHEN in_profile THEN mod END),
                                   sum(in_profile),sum(activity) FROM file_evidence GROUP BY source""")],
        "unselected": [dict(zip(("source","mod","files"),r)) for r in db.execute("""
            SELECT source,mod,count(*) FROM file_evidence WHERE NOT in_profile GROUP BY source,mod ORDER BY source,mod
        """)],
        "mod_sources_loaded": dist("SELECT source,count(DISTINCT mod) FROM file_map WHERE loaded GROUP BY source"),
        "all_chunks_observed": count("(SELECT source,mod FROM file_map GROUP BY source,mod HAVING min(loaded)=1)"),
        "no_chunk_observed": [dict(zip(("source","mod","files"),r)) for r in db.execute("""
            SELECT source,mod,count(*) FROM file_map GROUP BY source,mod HAVING sum(loaded)=0 ORDER BY source,mod
        """)],
        "checks": [dict(zip(("run","name","status","detail"),r)) for r in db.execute("""
            SELECT run,name,status,detail FROM probe_results WHERE complete ORDER BY run,name
        """)],
        "file_errors": dist("SELECT error,count(*) FROM files WHERE error IS NOT NULL GROUP BY error"),
        "loaded": count("file_map WHERE loaded"),
        "references": dist("SELECT kind,count(*) FROM sites GROUP BY kind"),
        "execution": dist("SELECT evidence,count(*) FROM call_map WHERE kind!='definition' GROUP BY evidence"),
        "actions": dist("SELECT evidence,count(*) FROM action_map GROUP BY evidence"),
        "action_callback_candidates": dist("SELECT evidence,count(*) FROM action_callbacks GROUP BY evidence"),
        "execution_by_source": [dict(zip(("source","kind","evidence","sites"),r)) for r in db.execute("""
            SELECT source,kind,evidence,count(*) FROM call_map GROUP BY source,kind,evidence ORDER BY source,kind,evidence
        """)],
        "runs": [dict(zip(("run","completed","traced","malformed_or_truncated","records","phase","saved",
                           "profile_sha256"),r)) for r in db.execute("SELECT * FROM runs")],
        "coverage": [dict(zip(fields,r)) for r in db.execute("""
            WITH by_file AS (SELECT f.file, count(s.name) AS sites, sum(s.evidence='return observed') AS returned,
            sum(s.evidence='fallback observed') AS fallback, sum(s.evidence='entry observed') AS entered
            FROM file_map f LEFT JOIN call_map s ON f.file=s.file AND s.kind!='definition' GROUP BY f.file)
            SELECT f.source,f.mod,count(*),sum(in_profile),sum(activity),sum(loaded),sum(failures),sum(sites),coalesce(sum(returned),0),
              coalesce(sum(fallback),0),coalesce(sum(entered),0)
            FROM file_evidence f JOIN by_file b ON b.file=f.file GROUP BY f.source,f.mod ORDER BY f.source, f.mod
        """)]
    }


def capture_builds(folders, launcher=None):
    """Reject mixed builds before opening a large, single-build database."""
    observed = {}
    runs = 0
    fields = ("launcher_sha256", "runtime_sha256", "engine_sha256", "game_sha256")
    for folder in folders:
        for status in sorted(folder.glob("*.tsv")):
            if status.stem in {"api","profile"} or not status.with_suffix(".log").exists():
                continue
            path = status.with_suffix(".perf.json")
            if not path.is_file():
                continue
            data = json.loads(path.read_text(encoding="utf-8"))
            for field in fields:
                value = data.get(field)
                if not value:
                    continue
                if field == "launcher_sha256" and launcher and value != launcher:
                    raise ValueError(f"{path} was captured with a different launcher")
                if observed.setdefault(field, value) != value:
                    raise ValueError(f"Mixed builds in {path} for {field}")
            runs += int(all(data.get(field) for field in fields))
    return dict(observed, fully_identified_runs=runs)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--scan",required=True,type=Path)
    p.add_argument("--stock",type=Path,required=True)
    p.add_argument("--database",type=Path,required=True)
    p.add_argument("--out",type=Path,required=True)
    p.add_argument("--launcher",type=Path,help="Launcher used for this set of captures")
    p.add_argument("--by-mod",type=Path,help="Optional CSV with per-mod observed and outstanding counts")
    p.add_argument("captures",type=Path,nargs="*")
    args = p.parse_args()
    if args.database.exists():
        p.error("Use a new database path to preserve prior evidence.")
    launcher = sha256(args.launcher.read_bytes()).hexdigest() if args.launcher else None
    try:
        identities = capture_builds(args.captures, launcher)
    except ValueError as exc:
        p.error(str(exc))
    scan = json.loads(args.scan.read_text(encoding="utf-8-sig"))
    with sqlite3.connect(args.database) as db:
        db.executescript(SCHEMA)
        stock(db,args.stock)
        ids = inventory(db,scan)
        for folder in args.captures:
            evidence(db,folder,ids)
        db.executescript(VIEWS)
        result = report(db)
        result["stock_version"] = scan["StockVersion"]
        result["capture_builds"] = identities
        if launcher:
            result["launcher_sha256"] = launcher
        result["scan_sha256"] = sha256(args.scan.read_bytes()).hexdigest()
        args.out.write_text(json.dumps(result,indent=2)+"\n",encoding="utf-8")
        if args.by_mod:
            with args.by_mod.open("w",encoding="utf-8-sig",newline="") as stream:
                writer=csv.DictWriter(stream,fieldnames=["source","mod","files","selected","activity","loaded","failures",
                    "distinct_sites","returns","fallbacks","entries","without_return"])
                writer.writeheader()
                for row in result["coverage"]:
                    label=row["mod"]
                    if label.lstrip().startswith(("=","+","-","@")):
                        label="'"+label
                    writer.writerow(dict(row,mod=label,without_return=row["distinct_sites"]-row["returns"]))
        print({k:v for k,v in result.items() if k in {"mods","files","mods_with_lua",
              "mods_with_chunk_success","all_chunks_observed","loaded","execution","action_callback_candidates"}})


if __name__ == "__main__":
    main()
