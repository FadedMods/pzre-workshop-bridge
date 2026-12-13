"""Compare Lua loader rows for two complete boots of the same prepared profile."""
import argparse
from collections import Counter, defaultdict
import csv
from hashlib import sha256
from pathlib import Path, PureWindowsPath


def read_boot(folder):
    status = defaultdict(Counter)
    ready = False
    for row in (folder/"boot.tsv").read_text(encoding="utf-8-sig", errors="replace").splitlines():
        parts = row.split("\t", 3)
        if parts[:3] == ["done","ready","ok"]:
            ready = True
        if len(parts) >= 3 and parts[0] == "lua":
            status[parts[1]][parts[2]] += 1
    if not ready or "harness: done" not in (folder/"boot.log").read_text(encoding="utf-8-sig", errors="replace"):
        raise ValueError(f"Incomplete boot in {folder}")
    return status


def compare(before, after):
    profile = (before/"profile.tsv").read_bytes()
    if profile != (after/"profile.tsv").read_bytes():
        raise ValueError("Use identical profile bytes for both boots, including any added probes")
    owners = {}
    for line in profile.decode("utf-8-sig").splitlines():
        parts = line.split("\t")
        if len(parts) == 3 and parts[0] == "mod-root":
            owners[PureWindowsPath(parts[2])] = parts[1]
    old, new = read_boot(before), read_boot(after)
    calls = Counter()
    trace = after/"boot.trace"
    if trace.is_file():
        with trace.open(encoding="utf-8-sig",errors="replace") as stream:
            for line in stream:
                fields = line.rstrip("\r\n").split("\t")
                if len(fields)==7 and fields[2]=="return" and fields[3]!="fallback":
                    calls[fields[0]] += 1
    rows = []
    for key in sorted(set(old) | set(new)):
        prior, current = old[key]["fail"], new[key]["fail"]
        if not prior and not current:
            continue
        event, path = "", key
        if key.endswith(")") and " (" in key:
            event,path = key[:-1].split(" (",1)
        file = PureWindowsPath(path)
        owner = next((root for root in file.parents if root in owners), None)
        if current:
            result = "still failing" if prior else "new failure"
        elif new[key]["ok"]:
            result = "explicit success"
        elif not event and calls[path]:
            # A require can run a file without a separate top-level status.
            # Calls from its source alone cannot establish a successful load.
            result = "file activity only"
        else:
            result = "unconfirmed"
        rows.append(dict(mod=owners.get(owner,"stock or other"),path=file.relative_to(owner).as_posix()
                         if owner else file.name, event=event, before_fail=prior, after_fail=current,
                         after_ok=new[key]["ok"], calls_returned_in_file=calls[path] if trace.is_file() else None,
                         evidence=result))
    return sorted(rows, key=lambda row:(row["mod"],row["path"],row["event"]))


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("before", type=Path)
    p.add_argument("after", type=Path)
    p.add_argument("--out", type=Path, required=True)
    args=p.parse_args()
    rows=compare(args.before,args.after)
    with args.out.open("w",encoding="utf-8-sig",newline="") as stream:
        writer=csv.DictWriter(stream,fieldnames=["mod","path","event","before_fail","after_fail",
                                                 "after_ok","calls_returned_in_file","evidence"])
        writer.writeheader()
        for row in rows:
            for k in ("mod","path","event"):
                if row[k].lstrip().startswith(("=","+","-","@")):
                    row[k]="'"+row[k]
            writer.writerow(row)
    print("Profile",sha256((args.before/"profile.tsv").read_bytes()).hexdigest())
    print("Lua failure rows",sum(r["before_fail"] for r in rows),"->",sum(r["after_fail"] for r in rows))
    print("Distinct status keys",dict(Counter(r["evidence"] for r in rows)))


if __name__ == "__main__":
    main()
