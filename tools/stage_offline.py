"""Stage the Windows offline companion beside a built launcher, from local artifacts."""
from pathlib import Path
import hashlib, json, shutil, sys, zipfile

root = Path(__file__).resolve().parents[1]
work = root / ".work"
dest = Path(sys.argv[1]).resolve() / "offline"
dest.mkdir(parents=True, exist_ok=True)
hashes = json.loads((root/"tools/offline-packs.json").read_text())

def archive(path):
    with path.open("rb") as f:
        if hashlib.file_digest(f, "sha256").hexdigest() != hashes[path.name]:
            raise ValueError(f"Unexpected package {path.name}")
    return zipfile.ZipFile(path)

with archive(work/"python-embed.zip") as bundle:
    bundle.extractall(dest)
(dest/"python312._pth").write_text("python312.zip\n.\nlibs\n")
shutil.copytree(work/"translation-libs", dest/"libs", dirs_exist_ok=True,
                ignore=shutil.ignore_patterns("__pycache__", "bin"))
for name in hashes:
    if not name.startswith("en_"):
        continue
    lang = name[3:5].upper()
    folder = dest/"models"/("CN" if lang == "ZH" else lang)
    with archive(work/"offline-models"/name) as bundle:
        for item in bundle.namelist():
            part = item.partition("/")[2]
            if item.endswith("/") or not (part.startswith("model/") or part in
                    {"sentencepiece.model","bpe.model","metadata.json","README.md","LICENSE"}):
                continue
            out = folder/part
            if not out.resolve().is_relative_to(folder.resolve()):
                raise ValueError(part)
            out.parent.mkdir(parents=True, exist_ok=True)
            with bundle.open(item) as source, out.open("wb") as sink:
                shutil.copyfileobj(source, sink)
shutil.copyfile(root/"tools/offline_worker.py", dest/"worker.py")
