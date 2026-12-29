"""Validate active Blueprint behavior in Development UE logs, one map per run."""
from collections import Counter, defaultdict
from pathlib import Path
import re
import json
import sys

LEVELS=("NS_Exposed","NS_Sealed","NS_Cover","NS_Trial")


def parse(text):
    faults=re.search(r"Ensure condition failed|Fatal error:|Blueprint Runtime Error|LogScript: Warning:|: Error:|LogBlueprint: Warning:",text)
    if faults:
        raise ValueError(text[faults.start():faults.end()+300])
    return re.findall(r"\[\s*(\d+)\]LogBlueprintUserMessages: .*?\[([^\]]+)\] NS ([a-z_]+)",text)


def check(file, case="default", level=None):
    text=Path(file).read_text(encoding="utf-8-sig",errors="replace")
    if not level:
        level=next(n for n in LEVELS if "/Game/NightShift/"+n in text)
    timed=parse(text)
    by=defaultdict(list)
    for frame,who,evt in timed:
        by[evt].append(who)
    stats=Counter(evt for _,_,evt in timed)
    def require(condition,msg):
        if not condition:
            raise ValueError(f"{level} {case} {msg} {timed}")
    require(not (set(by)-{"queued","admitted","heard","delivered","detected","locked","power_off","power_on","resumed","retracted","empty"}),"unexpected event")
    order=by["queued"]
    require(len(order)==6 and len(set(order))==6,"expected six distinct couriers")
    expected=[order[i] for i in [0,2,4,1,3,5]]
    require(by["admitted"]==by["delivered"]==expected[:len(by["admitted"])],"incomplete or unordered convoy")
    require(len(by["heard"])==(0 if level=="NS_Sealed" else len(by["admitted"])),"unexpected hearing")
    active=set()
    closed=False
    waiting=False
    peak=0
    for frame,who,evt in timed:
        if evt=="admitted":
            require(not closed and not waiting,"admission after stop")
            active.add(who)
        if evt=="delivered":
            require(who in active,"arrival without reservation")
            active.remove(who)
        if evt=="detected":
            require(who in active and not closed,"invalid detection")
            waiting=True
        if evt=="locked":
            require(waiting and not active and not closed,"unsafe close")
            closed=True
            waiting=False
        if evt=="resumed":
            require(closed,"resumption when open")
            closed=False
        peak=max(peak,len(active))
    require(not active and not waiting,"undrained reservations")
    require(len(by["retracted"])==(1 if case=="intrusion" else 0),"unexpected retraction")
    if case=="default":
        require(not (by["power_off"] or by["resumed"] or by["power_on"]),"unexpected controls")
    if case in ("default","intrusion") and level in ("NS_Exposed","NS_Trial"):
        require(0<len(by["admitted"])<=3 and closed and len(by["locked"])==1,"checkpoint did not stop")
    elif case=="default" or case=="cut":
        require(len(by["admitted"])==6 and not closed and not by["locked"] and not by["detected"],"expected all to pass unseen")
    if case=="timed":
        require(level=="NS_Trial" and len(by["admitted"])==6 and not by["detected"] and not by["locked"] and not by["empty"],"two cuts should win")
        require(len(by["power_off"])==2 and len(by["power_on"])==2,"unexpected power edges")
    if case=="early":
        require(level=="NS_Trial" and len(by["detected"])>=1 and len(by["locked"])==1 and not by["resumed"],"alarm must end trial")
        require(len(by["power_off"])==1 and len(by["empty"])==1,"depleted control did not stay off")
    if case=="cut":
        require(len(by["power_off"])==1,"no power cut")
    if case=="resume":
        require(len(by["admitted"])==6 and len(by["locked"])==1 and len(by["resumed"])==1 and not closed,"bad resumption")
    return {"map":level,"case":case,"sequence":"".join("AB"[order.index(w)%2] for w in by["admitted"]),
            "counts":dict(stats),"peak":peak,"locked":closed}


if __name__=="__main__":
    print(json.dumps(check(sys.argv[1],sys.argv[2] if len(sys.argv)>2 else "default")))
