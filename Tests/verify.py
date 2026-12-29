"""Offline verification for either the working folder or an extracted source archive. Python 3.10+."""
from pathlib import Path
import hashlib
import json
import re
import struct
import sys
from html.parser import HTMLParser

if not __debug__:
    raise RuntimeError("Run without -O so checks are enabled")
base=Path(__file__).resolve().parents[1]
sys.path[:0]=[str(base/"Tools"),str(base/"Tests")]
from collect import results,summary,packed
from validate import LEVELS


def read(name):
    return (base/name).read_text("utf-8-sig")


def load(name):
    return json.loads(read(name))


def digest(f):
    h=hashlib.sha256()
    with f.open("rb") as data:
        for part in iter(lambda:data.read(1048576),b""):h.update(part)
    return h.hexdigest()


class Links(HTMLParser):
    def handle_starttag(self,tag,attrs):
        for name,val in attrs:
            if name in ("src","href","poster") and val and not val.startswith("#"):
                target=(base/"Docs"/val).resolve()
                assert target.is_relative_to(base) and target.is_file(),val


def verify():
    ready=load("TryNightShift.uproject")
    assert ready["EngineAssociation"]=="5.9" and not ready.get("Modules")
    assert sorted(p["Name"] for p in ready["Plugins"] if p["Enabled"])==["OneLane","PortEcho","ShadeWatch"]
    folder=base/"Content/NightShift"
    assert {x.stem for x in folder.glob("*.umap")}==set(LEVELS)
    assert {x.stem for x in folder.glob("BP_*.uasset")}=={"BP_Courier","BP_ShiftGate","BP_ShiftHUD","BP_ShiftMode"}
    assert len(list((folder/"Colors").glob("*.uasset")))==22
    for file in folder.rglob("*"):
        if not file.is_file():continue
        content=file.read_bytes()
        assert content.startswith(b"\xc1\x83\x2a\x9e"),file
        assert b"/Script/ShiftKit" not in content and b"/Script/DunePass" not in content,file
        if file.suffix==".umap":
            assert b"BP_ShiftMode" in content and b"BP_Courier" in content,file
            assert "/Game/NightShift/"+file.stem in read("Config/DefaultGame.ini")
    assert "RuntimeGeneration=Dynamic" in read("Config/DefaultEngine.ini")
    assert "EnhancedPlayerInput" in read("Config/DefaultInput.ini")
    for p in ready["Plugins"]:
        name=p["Name"]
        path=base/"Plugins"/name
        cfg=load(path/(name+".uplugin"))
        assert cfg["Modules"][0]["Type"]=="Runtime" and cfg["EnabledByDefault"] is False
        assert (path/"Source"/name/(name+".Build.cs")).is_file()
        if cfg.get("Installed"):
            assert (path/"Binaries/Win64"/("UnrealEditor-"+name+".dll")).is_file()
            assert any((path/"Intermediate").rglob("*.precompiled"))
    sample=results()
    assert summary(sample)==load("Docs/Reports/Trials.json")
    assert packed(sample)==read("Docs/runs.js")
    assert len(sample)==14 and sum(len(r.get("samples",[])) for r in sample.values())==2940
    for hz in (30,60,120):
        win=sample[f"timed-{hz}"]
        lose=sample[f"early-{hz}"]
        assert win["sequence"]=="AAABBB" and abs(win["reserve"]-.3)<.001
        assert lose["sequence"]=="AAABB" and lose["locked"]
    assert sample["intrusion-60"]["counts"]["retracted"]==1
    assert sample["occupant-60"]["held_seconds"]>=4
    assert sample["resume-60"]["sequence"]=="AAABBB"
    assert sample["watch-60"]["max"]["evidence"]>.75
    assert sample["sealed-60"]["max"]["evidence"]<.07
    assert sample["cover-60"]["max"]["evidence"]==0
    maps=load("Docs/Reports/GraphTests.json")
    assert len(maps)==4
    for row in maps:
        assert row.pop("map_sha256")==digest(folder/(row["map"]+".umap"))
    expected={r["map"]:r for r in maps}
    assert set(expected)==set(LEVELS)
    archive=None
    for name in ("Editor","Win64","Migration"):
        proof=load("Docs/Reports/"+name+".json")
        assert proof["maps"]==maps and proof["mode"]==name
        archive=archive or proof["sha256"]
        assert proof["sha256"]==archive
    tests=load("Docs/Reports/Windows.json")["tests"]
    assert len(tests)==12 and sum(x["renderer"]=="D3D11" for x in tests)==1
    combos=set()
    for test in tests:
        test.pop("renderer")
        combos.add((test.pop("fps"),test["map"]))
        assert expected[test["map"]]==test
    assert combos=={(hz,key) for hz in (30,60,120) for key in LEVELS}
    film=load("Docs/Reports/Film.json")
    assert film["sha256"]==digest(base/"Docs/NightShift.mp4")
    assert film["frames"]==sum(x["frames"] for x in film["clips"])==900
    assert film["seconds"]==30
    imgs=list((base/"Docs/Frames").glob("*.png"))
    assert len(imgs)==6
    for img in imgs:
        with img.open("rb") as f:
            h=f.read(24)
        assert h.startswith(b"\x89PNG") and struct.unpack(">II",h[16:24])==(1920,1080)
    Links().feed(read("Docs/index.html"))
    for path in ("README.md","接入说明.md","Docs/验证与边界.md"):
        for target in re.findall(r"\]\(([^)]+)\)",read(path)):
            if not target.startswith(("http","#")):
                assert ((base/path).parent/target).is_file(),target
    print("PASS 4 maps, 4 Blueprints, 3 runtime plugins, 14 input runs, 2940 samples, migration and 12 packaged starts, film and local links")


if __name__=="__main__":
    verify()
