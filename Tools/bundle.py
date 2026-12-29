"""Prepare local release archives. Never publish, commit or upload any files."""
from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import shutil
import sys
from zipfile import ZipFile, ZipInfo, ZIP_DEFLATED


ROOT = Path(__file__).resolve().parents[1]
PLUGINS = ("OneLane","PortEcho","ShadeWatch")
OMIT = {"Saved", "Binaries", "Intermediate", "DerivedDataCache", "__pycache__", ".idea", ".vs", ".git", ".work"}


def require(ok, text):
    if not ok:
        raise ValueError(text)


def digest(path):
    h = hashlib.sha256()
    with path.open("rb") as f:
        for data in iter(lambda: f.read(1048576), b""):
            h.update(data)
    return h.hexdigest()


def files(root, omit=OMIT):
    for child in sorted(root.iterdir()):
        if child.name in omit or child.is_symlink() or child.name.startswith("._"):
            continue
        if child.is_dir():
            yield from files(child, omit)
        elif child.is_file() and child.suffix.lower() not in (".log", ".pyc", ".tmp", ".bak"):
            yield child


def write_zip(out, entries, level=6):
    entries = list(entries)
    require(len(entries) > 0, "Empty release")
    require(len({n for f,n in entries}) == len(entries), "Overlapping zip paths")
    for _,name in entries:
        require(not name.startswith("/") and ".." not in name and ":" not in name and
                "\\" not in name, "Not a relative zip path " + name)
    out.parent.mkdir(parents=True, exist_ok=True)
    tmp = out.with_suffix(".building")
    with ZipFile(tmp, "w", compression=ZIP_DEFLATED, compresslevel=level, allowZip64=True) as archive:
        for f,n in entries:
            if isinstance(f, bytes):
                # In-memory entries have no filesystem timestamp. Never let clock time change the Ready digest.
                item = ZipInfo(n, (2026, 1, 1, 0, 0, 0))
                archive.writestr(item, f, compress_type=ZIP_DEFLATED, compresslevel=level)
            else:
                archive.write(f, n)
    with ZipFile(tmp) as archive:
        require(archive.testzip() is None, "CRC verification failed")
        require(len(archive.infolist()) == len(entries), "Archive file count")
        for f,n in entries:
            require(archive.getinfo(n).file_size == (len(f) if isinstance(f, bytes) else f.stat().st_size), "Size mismatch " + n)
    tmp.replace(out)
    print(out.name, len(entries), "files", out.stat().st_size, "bytes")
    return out



MAPS=("NS_Exposed","NS_Sealed","NS_Cover","NS_Trial")
READY="NightShift-Ready-UE5.9-Win64.zip"
OUT=ROOT/"Release"
REPORT=ROOT/"Docs/Reports"
PROJECT=ROOT/"TryNightShift.uproject"

def sync(work):
    """Only import assets into an empty destination or validate existing files. Keep user edits intact."""
    sys.path.insert(0,str(ROOT/"Tests"))
    from validate import check
    probe=Path((work/"KitTests/LastMaps.txt").read_text(encoding="utf-8-sig").strip())
    require(not (probe/"UseDraft.empty").exists(),"Draft assets")
    require((probe/"Content/NightShift/Colors/M_NS_Lens.uasset").is_file(),"Incomplete finish")
    folder=ROOT/"Content/NightShift"
    results=[]
    for name in MAPS:
        row=check(probe/(name+".log"),level=name)
        row["map_sha256"]=digest(probe/("Content/NightShift/"+name+".umap"))
        results.append(row)
    copies=[]
    for f in files(probe/"Content/NightShift"):
        require(f.suffix in (".umap",".uasset"),"Unknown asset "+f.name)
        copies.append((f,folder/f.relative_to(probe/"Content/NightShift")))
    for mod in PLUGINS:
        group="砂闸通行技术" if mod=="OneLane" else "静港潜行技术"
        dist=ROOT.parent/group/"Release"
        plug=dist/(mod+"-UE5.9-Win64.zip")
        require((digest(plug)+"  "+plug.name) in (dist/"SHA256SUMS.txt").read_text("utf-8-sig").splitlines(),"Wrong installed build")
        with ZipFile(plug) as archive:
            for n in archive.namelist():
                require(n.startswith(mod+"/") and ".." not in n and ":" not in n and "\\" not in n,"Bad path")
                src=probe/"Plugins"/n
                require(archive.read(n)==src.read_bytes(),"Modified compiled plugin "+n)
                copies.append((src,ROOT/"Plugins"/n))
    for src,dst in copies:
        require(not dst.exists() or digest(dst)==digest(src),"A different file exists, preserving it: "+str(dst))
    for src,dst in copies:
        if not dst.exists():
            dst.parent.mkdir(parents=True,exist_ok=True)
            shutil.copy2(src,dst)
    REPORT.mkdir(exist_ok=True,parents=True)
    (REPORT/"GraphTests.json").write_text(json.dumps(results,indent=2)+"\n",encoding="utf-8")
    print("Imported",len(copies),"assets and plugin files")


def ready(assets_only=False):
    assets=[(f,f.relative_to(ROOT).as_posix()) for f in files(ROOT/"Content/NightShift")]
    require({p.stem for p,n in assets if p.suffix==".umap"}==set(MAPS),"Missing levels")
    require(len([p for p,n in assets if p.stem.startswith("BP_")])==4,"Expected four Blueprints")
    test=json.loads((REPORT/"GraphTests.json").read_text("utf-8-sig"))
    for r in test:
        require(r["map_sha256"]==digest(ROOT/("Content/NightShift/"+r["map"]+".umap")),"Map changed")
    nav=(ROOT/"Config/DefaultEngine.ini").read_text("utf-8")
    nav=nav[nav.index("[/Script/NavigationSystem.RecastNavMesh]"):].strip()+"\n"
    keys="\n".join((ROOT/"Config/DefaultInput.ini").read_text("utf-8").splitlines()[:3])+"\n"
    yield write_zip(OUT/"NightShift-Example.zip",assets+[(ROOT/"接入说明.md","NightShift-接入说明.md"),
        (ROOT/"Tools/迁移补充.md","NightShift-迁移补充.md"),(nav.encode(),"NightShift-Nav.ini"),(keys.encode(),"NightShift-Input.ini")])
    if assets_only:return
    add=[(PROJECT,PROJECT.name),(ROOT/"接入说明.md","接入说明.md"),(REPORT/"GraphTests.json","GraphTests.json")]
    add+=[(p,p.relative_to(ROOT).as_posix()) for p in files(ROOT/"Config")]
    for mod in PLUGINS:
        directory=ROOT/"Plugins"/mod
        require(json.loads((directory/(mod+".uplugin")).read_text("utf-8-sig"))["Installed"],"Need prebuilt "+mod)
        require((directory/("Binaries/Win64/UnrealEditor-"+mod+".dll")).exists(),"Missing library")
        add+=[(p,p.relative_to(ROOT).as_posix()) for p in files(directory,{"Saved","DerivedDataCache","__pycache__"})]
    yield write_zip(OUT/READY,[(p,"NightShift/"+n) for p,n in assets+add])


def windows(work):
    result=json.loads((REPORT/"Win64.json").read_text(encoding="utf-8-sig"))
    require(result["sha256"]==digest(OUT/READY) and len(result["maps"])==4,"Unverified cook")
    host=Path((work/"LastStarter-Win64.txt").read_text("utf-8-sig").strip())
    base=host/"Build/Windows"
    assert (base/"TryNightShift.exe").is_file() and (base/"TryNightShift/Binaries/Win64/TryNightShift.exe").is_file()
    assert any((base/"TryNightShift/Content/Paks").glob("*.pak"))
    rows=[]
    for p in files(base,{"Saved","Crashes","Logs","DerivedDataCache","Intermediate",".vs"}):
        if p.suffix.lower() in (".pdb",".exp",".lib",".map",".obj") or p.name.startswith("Manifest_"):continue
        rows.append((p,"Windows/"+p.relative_to(base).as_posix()))
    return write_zip(OUT/"NightShift-Windows.zip",rows+[(ROOT/"Tools/试玩说明.txt","试玩说明.txt")],level=3)


def source():
    rows=[(p,p.relative_to(ROOT).as_posix()) for x in ("Config","Tools","Tests","Content","Docs")
          for p in files(ROOT/x) if p.name!="SourceBuild.json"]
    rows+=[(ROOT/p,p) for p in ("TryNightShift.uproject","LICENSE","README.md","接入说明.md",".gitignore")]
    for mod in PLUGINS:
        folder=ROOT/"Plugins"/mod
        for f in files(folder):
            if f.suffix==".uplugin":
                # The source archive intentionally carries no compiled link inputs.
                cfg=json.loads(f.read_text(encoding="utf-8-sig"))
                cfg.pop("Installed",None)
                cfg.pop("EngineVersion",None)
                file=(json.dumps(cfg,indent=4)+"\n").encode("utf-8")
            else:
                file=f
            rows.append((file,f.relative_to(ROOT).as_posix()))
    return write_zip(OUT/"NightShift-UE5.9-Source.zip",[(p,"NightShift/"+n) for p,n in rows])


if __name__=="__main__":
    parser=argparse.ArgumentParser()
    parser.add_argument("task",choices=("sync","ready","assets","windows","source"))
    parser.add_argument("--work",type=Path,default=ROOT/".work/Unreal")
    opt=parser.parse_args()
    run=opt.work/"Night"
    if opt.task=="sync":sync(run)
    if opt.task=="ready":list(ready())
    if opt.task=="assets":list(ready(True))
    if opt.task=="windows":windows(run)
    if opt.task=="source":source()
    out=sorted(OUT.glob("NightShift-*.zip"))
    if out:
        (OUT/"SHA256SUMS.txt").write_text("".join(digest(f)+"  "+f.name+"\n" for f in out),encoding="utf-8")

