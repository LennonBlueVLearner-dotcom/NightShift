"""Save only the UE event and measurement lines, preserving the original number formatting."""
from pathlib import Path
import sys
import json
import re

root=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(root/"Tests"))
from trial import inspect

CASES=("watch","sealed","cover","cut","resume","timed","early","occupant","intrusion","cycle")
doc=root/"Docs"
raw=doc/"Samples"
telemetry=doc/"Reports/Trials.json"
web=doc/"runs.js"


def results(folder=raw):
    return {f"{kind}-{hz}":inspect(folder/f"{kind}-{hz}.txt",kind,hz)
            for hz in (60,30,120) for kind in (CASES if hz==60 else ("timed","early"))}


def summary(data):
    return {k:{f:v for f,v in row.items() if f not in ("samples","columns")} for k,row in data.items()}


def packed(data):
    return "window.NIGHT_RUNS="+json.dumps(
        {k.split("-")[0]:r for k,r in data.items() if k.endswith("-60") and "samples" in r},
        separators=(",",":"))+";\n"


def collect(work):
    pilot=work/"Night/Pilot"
    raw.mkdir(exist_ok=True)
    store=doc/"Reports"
    store.mkdir(exist_ok=True)
    for hz in (60,30,120):
        index=pilot/("Last.txt" if hz==60 else f"Inputs-{hz}.txt")
        run=Path(index.read_text("utf-8-sig").strip())
        for asset in (root/"Content/NightShift").rglob("*"):
            if asset.is_file():
                assert (run/asset.relative_to(root)).read_bytes()==asset.read_bytes(),asset
        for kind in (CASES if hz==60 else ("timed","early")):
            log=run/(kind+".log")
            result=inspect(log,kind,hz)
            lines=log.read_text("utf-8-sig",errors="replace").splitlines()
            lines=[x for x in lines if re.search(r"LogTemp: Display: NS_(?:SAMPLE|STAGE|INPUT|OCCUPANT|PULSE)|LogBlueprintUserMessages: .*\] NS ",x)]
            assert all(":\\" not in x and ":/" not in x for x in lines)
            dest=raw/f"{kind}-{hz}.txt"
            dest.write_text("\n".join(lines)+"\n",encoding="utf-8",newline="\n")
            assert result==inspect(dest,kind,hz)
    data=results()
    telemetry.write_text(json.dumps(summary(data),indent=2)+"\n",encoding="utf-8",newline="\n")
    web.write_text(packed(data),encoding="utf-8",newline="\n")
    print(f"Parsed {len(data)} playbacks, {sum(len(x.get('samples',[])) for x in data.values())} sampled ticks")


if __name__=="__main__":
    collect(Path(sys.argv[1]))
