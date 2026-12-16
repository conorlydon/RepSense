// Exercise the shipped app with C detector output and a simulated AP/DOM.
import vm from 'node:vm';
import fs from 'node:fs';
import {execFileSync} from 'node:child_process';
import assert from 'node:assert/strict';
const [level,tilted]=execFileSync(process.argv[2],{encoding:'utf8'}).trim().split(/\r?\n/).slice(0,2).map(JSON.parse);
const script=fs.readFileSync('host/index.html','utf8').match(/<script>([\s\S]*?)<\/script>/)[1];
const stored=new Map();
let connected=true,set=1,available=[level],active=0;
let boot=19,outages=0,online=1;
let outcome=0, exercise='bench', phase=2, curl;
function browser(){
 const elements=new Map(), drawing=[];
 function element(id){
  if(!elements.has(id))elements.set(id,{
   value:'',options:[],dataset:{},classList:{add(){},remove(){}},
   add(o){this.options.push(o)},replaceChildren(){this.options=[];this.value=''},
   insertRow(){return {insertCell:()=>({})}},
   setAttribute(){},removeAttribute(){},
   set selectedIndex(i){this.value=this.options[i]?.value??''},
   getContext(){return new Proxy({},{get:(_,key)=>(...args)=>drawing.push([key,...args])})}
  });
  return elements.get(id);
 }
 const ctx=vm.createContext({document:{getElementById:element},window:{addEventListener(){}},
  Option:class{constructor(_,value){this.value=String(value)}},
  localStorage:{getItem:k=>stored.get(k),setItem:(k,v)=>stored.set(k,v)},
  AbortController,setTimeout(){},clearTimeout(){},
  fetch:async(_,init)=>{
   if(!connected)throw Error('offline');
   const {id,after,accelAfter}=JSON.parse(init.body);
   const rep=available.find(r=>r.seq>after);
   return {ok:true,json:async()=>({id,boot,outages,set,count:available.at(-1)?.seq??0,kg:10,
    active,ready:1,online,phase,exercise,tilt:-2.3,gap:rep && rep.seq>after+1,rep,
    accel:{seq:2,x:.04,y:-.03,z:.921,net:-.3,depth:8,toTop:2,hold:40,holdTarget:40,
     startThreshold:exercise==='curl'?.15:.25,minDepth:12,outcome,curl,points:[[40,10,-20,956],[80,40,-30,921]].slice(accelAfter)}})}
  }
 });
 vm.runInContext(script,ctx);
 return {el:element,poll:()=>vm.runInContext('poll()',ctx),drawing};
}
let app=browser();await new Promise(setImmediate);await app.poll();
assert.equal(app.el('rep-count').textContent,'1');
assert.equal(app.el('tilt').textContent,'-2.3°');
assert.equal(app.el('accel-y').textContent,'-0.030 g');
assert.equal(app.el('accel-net').textContent,'-0.300 m/s²');
assert.equal(app.el('accel-empty').hidden,true);
app.el('save').onclick();assert.equal(JSON.parse(stored.get('repSenseRefs'))[0].reps[0].ms,level.ms);
set++;active=1;available=[];app=browser();await new Promise(setImmediate);
connected=false;await app.poll();assert.match(app.el('state').textContent,/Disconnected/);
assert.equal(app.el('accel-y').textContent,'—');
assert.match(app.el('accel-link').textContent,/Paused/);
available=[tilted];connected=true;await app.poll();app.el('aligned').checked=true;app.el('aligned').onchange();
outcome=2;await app.poll();assert.match(app.el('detector-outcome').textContent,/too shallow/);
assert.match(app.el('detector-state').textContent,/2.0 cm/);
assert.equal(app.el('rep-count').textContent,'1');
assert.equal(app.el('rep-announcement').textContent,'1 rep completed');
assert.ok(app.el('result').textContent.includes(((tilted.ms-level.ms)/1000).toFixed(2)+' s more time'));
assert.match(app.el('result').textContent,/Left-end dip: 8.0° more/);
assert.ok(app.drawing.some(([name,x])=>name==='lineTo' && x===655));
for(let i=0;i<100;i++)await app.poll();
assert.equal(app.el('current').options.length,1);
available=[{...tilted,seq:4}];await app.poll();assert.match(app.el('gap').textContent,/2–3/);
assert.equal(app.el('rep-count').textContent,'4');
assert.equal(app.el('save').disabled,true);
exercise='curl';set++;available=[];phase=0;
curl={angle:0,peak:0,tracking:0,start:6,minPeak:25,turn:7,bottom:8};
await app.poll();assert.match(app.el('detector-state').textContent,/\+0.15 m\/s² or 6°/);
phase=1;curl={...curl,angle:71,peak:71,tracking:1};
await app.poll();assert.equal(app.el('curl-peak').textContent,'71.0°');
assert.match(app.el('detector-state').textContent,/fall by 7°/);
phase=2;curl={...curl,angle:60};
await app.poll();assert.match(app.el('detector-state').textContent,/Top confirmed/);
assert.equal(app.el('rep-count').textContent,'0');
console.log('PASS synthetic live count, tilt, replay, refresh, disconnect, deduplication and gap display');

// A backgrounded phone can send the previous set's cursor to a new set.
active=0;
available=[level];await app.poll();
connected=false;await app.poll();
set++;available=[level,{...tilted,seq:2}];connected=true;
await app.poll();await app.poll();await app.poll();
assert.equal(app.el('current').options.length,2);
assert.equal(app.el('save').disabled,false);
assert.equal(app.el('gap').hidden,true);
connected=false;await app.poll();
for(let seq=3;seq<=5;seq++) available.push({...level,seq});
connected=true;
for(let i=0;i<3;i++)await app.poll();
assert.match(app.el('recovery').textContent,/3 reps recovered/);
assert.equal(app.el('current').options.length,5);
boot++;available=[level];await app.poll();await app.poll();
assert.equal(app.el('current').options.length,1);
assert.match(app.el('recovery').textContent,/Board restarted/);
outages++;online=0;await app.poll();
assert.equal(app.el('start').disabled,true);
online=1;await app.poll();
assert.match(app.el('test-result').textContent,/Sampling restored/);
console.log('PASS new-set reconnect, offline catch-up, reboot and sensor recovery');
