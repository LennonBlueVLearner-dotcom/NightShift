"""Check measurements collected by the editor-only test host. No project-specific runtime dependency."""
from pathlib import Path
from validate import check, parse
import re
import sys
import json

columns=("frame","admitted","delivered","crossing","heard","lit","power_cut","open","locked",
         "foreign","arm_cm","exposure","evidence","suspicion","reserve","probe")
def inspect(file,case,fps=60):
    text=Path(file).read_text("utf-8-sig",errors="replace")
    parse(text)
    stages=re.findall(r"NS_STAGE \d+ (NS_\w+) HUD=(\w+)",text)
    rows=[[float(n) if '.' in n else int(n) for n in x.split(",")] for x in re.findall(r"NS_SAMPLE ([0-9.,-]+)",text)]
    if not rows or not stages:
        raise ValueError("No measurements in "+str(file))
    if not all(hud.startswith("BP_ShiftHUD") for _,hud in stages):
        raise ValueError(f"Wrong HUD {stages}")
    if case=="cycle":
        assert [m for m,_ in stages]==["NS_Exposed","NS_Sealed","NS_Cover","NS_Cover","NS_Trial","NS_Exposed"],stages
        assert "NS_INPUT Escape down" in text and rows[-1][0]<95
        return {"case":case,"levels":[m for m,_ in stages]}
    assert len(rows)>fps*3 and len(stages)==1
    summary=check(file,case if case in ("cut","resume","intrusion","early","timed") else "default",stages[0][0])
    summary["trial"]=case
    series=list(zip(*rows,strict=True))
    assert len(series)==len(columns)
    data=dict(zip(columns,series))
    assert all(not locked or not moving for locked,moving in zip(data["locked"],data["crossing"]))
    assert max(data["exposure"])>.2 or case=="cover"
    if case=="cover":
        assert max(data["exposure"])==0 and max(data["evidence"])==0 and max(data["suspicion"])==0
    if case in ("cut","sealed"):
        assert max(data["evidence"])<.12 and max(data["suspicion"])==0
        assert max(data["lit"])==0 or case=="cut"
    if case in ("intrusion","occupant","watch","resume"):
        assert max(data["evidence"])>.12 and max(data["suspicion"])>.75
        assert 48 in data["arm_cm"] and 222 in data["arm_cm"]
    if case=="cut":
        assert data["power_cut"][-1]==0 and max(data["power_cut"])==1 and data["lit"][-1]==1
    if case=="resume":
        assert data["arm_cm"][-1]==222 and data["open"][-1]==1 and data["delivered"][-1]==6
    if case in ("occupant","intrusion"):
        ticks=[r for r in rows if r[-1] and not r[3]]
        if case=="intrusion":
            assert 48<ticks[0][10]<180 and ticks[1][10]==222
            ticks=ticks[1:]
        assert len(ticks)>=10 and all(not r[8] and r[10]==222 for r in ticks) and any(r[9] for r in ticks)
        summary["held_seconds"]=round(len(ticks)*.1,2)
    if case=="timed":
        assert max(data["suspicion"])<1 and 0<data["reserve"][-1]<.55
    if case=="early":
        assert data["reserve"][-1]==0 and data["power_cut"][-1]==0
        assert max(data["suspicion"])>=.99 and not any(cut for left,cut in zip(data["reserve"],data["power_cut"]) if left==0)
    if case not in ("early","timed"):
        assert min(data["reserve"])==8
    assert all(a>=b for a,b in zip(data["reserve"],data["reserve"][1:]))
    summary["reserve"]=data["reserve"][-1]
    summary["fps"]=fps
    assert data["delivered"][-1]==summary["counts"]["delivered"]
    summary["max"]={k:max(data[k]) for k in ("exposure","evidence","suspicion")}
    summary["first_s"]={k:next((f/fps for f,flag in zip(data["frame"],data[k]) if flag==target),None)
                        for k,target in (("heard",1),("lit",1),("open",0),("locked",1))}
    return {**summary,"columns":list(columns),"samples":rows}


if __name__=="__main__":
    result=inspect(sys.argv[1],sys.argv[2],int(sys.argv[3]) if len(sys.argv)>3 else 60)
    print(json.dumps({k:v for k,v in result.items() if k not in ("columns","samples")}))
