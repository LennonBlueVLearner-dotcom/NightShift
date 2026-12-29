"use strict";
const path=require("node:path"),fs=require("node:fs"),vm=require("node:vm"),assert=require("node:assert/strict");
const read=name=>fs.readFileSync(path.join(__dirname,"..","Docs",name),"utf8");
const nodes=new Map(), frames=new Map();
let now=0,id=0;
class Element {
  constructor(){this.style={};this.children=[];this.events={};this.attrs={};this.value="";this.textContent="";this.className="";}
  appendChild(x){this.children.push(x)}
  addEventListener(type,handler){this.events[type]=handler}
  setAttribute(k,v){this.attrs[k]=v}
  getBoundingClientRect(){return {left:80,width:800}}
  emit(type,event={}){assert.equal(typeof this.events[type],"function");this.events[type](event)}
  set innerHTML(markup){this.markup=markup;if(markup.includes('id="needle"'))nodes.set("needle",new Element())}
}
const html=read("index.html");
for(const [,name] of html.matchAll(/\bid="(\w+)"/g)){
  assert(!nodes.has(name));nodes.set(name,new Element());
}
const item=name=>{assert(nodes.has(name),name);return nodes.get(name)};
const doc=Object.assign(new Element(),{createElement:()=>new Element(),getElementById:item});
const ctx=vm.createContext({document:doc,window:{},requestAnimationFrame:f=>{frames.set(++id,f);return id},cancelAnimationFrame:k=>frames.delete(k),performance:{now:()=>now}});
vm.runInContext(read("runs.js"),ctx);
vm.runInContext(read("night.js"),ctx);
const buttons=item("cases").children;
assert.equal(buttons.length,9);
const keys=Object.keys(ctx.window.NIGHT_RUNS);
assert.equal(keys.length,9);
function at(n){
  const slider=item("clock");slider.value=n;slider.emit("input");
}
for(let i=0;i<buttons.length;i++){
  buttons[i].emit("click");
  const ref=item("raw").href;
  assert(ref.match(/Samples\/[a-z]+-60\.txt/));
  const key=ref.split("/")[1].split("-")[0];
  assert.equal(buttons.filter(b=>b.attrs["aria-pressed"]==="true").length,1);
  assert.equal((item("plot").markup.match(/polyline/g)||[]).length,3);
  assert(!/NaN|undefined|Infinity/.test(item("plot").markup));
  const a=ctx.window.NIGHT_RUNS[key];
  assert.equal(a.samples.length,210);
  for(let k=1;k<=210;k++){
    at(k);
    const r=a.samples[k-1];
    assert.equal(item("done").textContent,r[2]+" / 6");
    assert.equal(item("active").textContent,String(r[3]));
    assert.equal(item("z").textContent,r[10]+" cm");
    assert.equal(item("gate").textContent,r[7]?"开放":r[8]?"落锁":"暂停");
    assert.equal(item("evidence").textContent,(r[12]*100).toFixed(1)+"%");
    assert(Math.abs(Number(item("needle").attrs.x1)-(25+940*k/210))<1e-5);
    assert(!/NaN|undefined/.test(item("state").textContent));
  }
  item("plot").emit("click",{clientX:480});assert.equal(+item("clock").value,105);
  at(210);item("play").emit("click");
  assert.equal(frames.size,1);
  const [num,tick]=frames.entries().next().value;frames.delete(num);
  now+=600;tick(now);assert.equal(+item("clock").value,7);
  doc.hidden=true;doc.emit("visibilitychange");doc.hidden=false;
  assert.equal(frames.size,0);
}
console.log("9 recordings, 1890 measured states, seek, play, pause and tab switches OK");
