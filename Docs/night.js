(() => {
  "use strict";
  const cases = [
    ["watch","常规","看清后停发","岗亭先收到声音，随即开灯。约 2.8 秒，第一辆车的警觉达到上限。第二辆已经获准通行，所以要等它离开才落闸。",3.0],
    ["sealed","密封","看得见，辨不清","通风口完全密封。车辆经过正前方，探照灯保持关闭。可见权重最高 83%，视觉证据最高约 6.14%，没有越过阈值。",3.0],
    ["cover","遮板","听见却看不见","开灯条件与常规关一样。一块挡住 Visibility 射线的实体板切断了视线。六次声响都到达岗亭，视觉证据保持为零。",3.0],
    ["cut","断电","在信号到达前切电","先按住 E 再发车。岗亭收到声音，灯的实际强度仍为零。六辆车都到站后松开 E，灯才点亮。",5.0],
    ["resume","再放行","先等闸杆到底","第一次尝试开闸时还有车在途，输入被忽略。落锁后先切电，再按空格抬闸，剩余车队就能继续上路。",8.5],
    ["occupant","占用","车队清空，有人滞留","额外放置的 Pawn 通道碰撞体仍在感应范围内。即使在途为零，闸杆也继续抬起。直到约 10 秒移开它，闸杆才开始下降。",7.0],
    ["intrusion","中途闯入","下降中重新抬闸","闸杆降到约 170 cm 时，额外碰撞体进入。下一次采样中，闸杆已回到 222 cm。异常占用解除后，第二次下降才完成。",5.9],
    ["timed","挑战成功","把断电分给两批车","车队之间有一段安全空档。两段按键分别覆盖车辆通过视锥的时间。六辆全部到站，警觉保持为零，最后还剩 0.3 秒电量。",10.1],
    ["early","挑战失败","过早耗尽断电额度","提前持续按住 E，第二批车还没通过，探照灯就恢复了。电量用尽后再次按 E 也无效。第五辆离开后落锁，最后一辆仍在等待。",9.5]
  ];
  const get = id => document.getElementById(id);
  const groups=get("cases"), plot=get("plot"), slider=get("clock"), play=get("play");
  const values=window.NIGHT_RUNS;
  const pct=n=>(100*n).toFixed(1)+"%";
  const buttons=[];
  let data,columns,current,frame=0,run=false,start=0;
  const n = (row,key) => row[columns[key]];
  const xpos=t=>25+940*t/21;
  const ypos=v=>163-148*v;
  const height=r=>(n(r,"arm_cm")-48)/174;
  function chart(){
    let svg="";
    for(const k of [0,.5,1]){
      const y=ypos(k);
      svg+='<line x1="25" x2="965" y1="'+y+'" y2="'+y+'" stroke="#2c404e"/>';
    }
    for(let t=0;t<=21;t+=3){
      const x=xpos(t);
      svg+='<line x1="'+x+'" x2="'+x+'" y1="15" y2="163" stroke="#233744"/>';

    }
    svg+='<path d="M25 '+ypos(.12)+' H965" stroke="#988b58" stroke-dasharray="6 6"/>';
    const traces=[[r=>height(r),"#b4a6ff"],[r=>n(r,"evidence"),"#6de5cf"],[r=>n(r,"suspicion"),"#ffc365"]];
    for(const [f,color] of traces){
      const points=data.map(r=>xpos(n(r,"frame")/60).toFixed(2)+","+ypos(f(r)).toFixed(2)).join(" ");
      svg+='<polyline points="'+points+'" stroke="'+color+'" stroke-width="2.4" fill="none" stroke-linejoin="round"/>';
    }
    svg+='<line id="needle" y1="5" y2="170" stroke="#f3feff" stroke-width="1.5"/>';
    plot.innerHTML=svg;
  }
  function show(second10){
    const index=Math.max(1,Math.min(data.length,Math.round(second10)));
    slider.value=String(index);
    const row=data[index-1];
    const val=name=>n(row,name);
    const x=xpos(val("frame")/60);
    get("needle").setAttribute("x1",x);
    get("needle").setAttribute("x2",x);
    const info={
      seconds:(val("frame")/60).toFixed(1)+" s",
      heard:val("heard")?"已听到":"未听到",
      lamp:val("power_cut")?"断电":val("lit")?"亮起":"熄灭",
      gate:val("open")?"开放":val("locked")?"落锁":"暂停",
      z:val("arm_cm")+" cm",
      active:String(val("crossing")), done:val("delivered")+" / 6",
      evidence:pct(val("evidence")), suspicion:pct(val("suspicion")), lift:pct(height(row))
    };
    for(const [key,v] of Object.entries(info))get(key).textContent=v;
    get("lamp").className=val("lit")?"amber":"";
    get("gate").className=val("open")?"mint":"amber";
    const extra=current==="timed"||current==="early"?"　·　剩余 "+val("reserve").toFixed(1)+" 秒":"";
    get("state").textContent="获准 "+val("admitted")+" 辆 · 最高可见权重 "+pct(val("exposure"))+
      " · "+(val("probe")?"有外来占用":"无外来占用")+extra;
    slider.setAttribute("aria-valuetext",info.seconds+"，已送达 "+info.done);
  }
  function stop(){
    if(frame)cancelAnimationFrame(frame);
    frame=0;run=false;play.textContent="播放";
  }
  function step(now){
    if(!run)return;
    const at=Math.floor((now-start)/100);
    show(at);
    if(at>=data.length)stop();
    else frame=requestAnimationFrame(step);
  }
  function select(i){
    stop();
    const [id,short,title,description,instant]=cases[i];
    current=id;
    const set=values[id];
    columns=Object.fromEntries(set.columns.map((k,j)=>[k,j]));
    data=set.samples;
    buttons.forEach((b,j)=>b.setAttribute("aria-pressed",String(i===j)));
    get("tag").textContent=set.map+"   /   "+short;
    get("title").textContent=title;
    get("why").textContent=description;
    get("raw").href="Samples/"+id+"-60.txt";
    slider.max=String(data.length);
    chart();show(instant*10);
  }
  cases.forEach(([,title],i)=>{
    const b=document.createElement("button");
    b.textContent=title;b.type="button";
    b.addEventListener("click",()=>select(i));
    buttons.push(b);
    groups.appendChild(b);
  });
  play.addEventListener("click",()=>{
    if(run){stop();return}
    if(+slider.value>=data.length)show(1);
    start=performance.now()-100*(+slider.value);
    play.textContent="暂停";run=true;frame=requestAnimationFrame(step);
  });
  slider.addEventListener("input",()=>{stop();show(+slider.value)});
  plot.addEventListener("click",e=>{
    const r=plot.getBoundingClientRect();
    stop();show((((e.clientX-r.left)/r.width)*990-25)*210/940);
  });
  document.addEventListener("visibilitychange",()=>{if(document.hidden)stop()});
  select(0);
})();
