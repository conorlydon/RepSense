// Exercise the shipped app with C detector output and a simulated AP/DOM.
import vm from 'node:vm';
import fs from 'node:fs';
import {execFileSync} from 'node:child_process';
import assert from 'node:assert/strict';
const [level,tilted]=execFileSync(process.argv[2],{encoding:'utf8'}).trim().split(/\r?\n/).slice(0,2).map(JSON.parse);
const script=fs.readFileSync('host/index.html','utf8').match(/<script>([\s\S]*?)<\/script>/)[1];
const stored=new Map();
let connected=true,set=1,available=[level],active=0;
function browser(){
 const elements=new Map(), drawing=[];
 function element(id){
  if(!elements.has(id))elements.set(id,{
   value:'',options:[],add(o){this.options.push(o)},replaceChildren(){this.options=[];this.value=''},
   set selectedIndex(i){this.value=this.options[i]?.value??''},
   getContext(){return new Proxy({},{get:(_,key)=>(...args)=>drawing.push([key,...args])})}
  });
  return elements.get(id);
 }
 const ctx=vm.createContext({document:{getElementById:element,querySelectorAll:()=>[]},
  Option:class{constructor(_,value){this.value=String(value)}},
  localStorage:{getItem:k=>stored.get(k),setItem:(k,v)=>stored.set(k,v)},setTimeout(){},
  fetch:async(_,init)=>{
   if(!connected)throw Error('offline');
   const {id,after}=JSON.parse(init.body);
   const rep=available.find(r=>r.seq>after);
   return {ok:true,json:async()=>({id,boot:19,set,count:available.at(-1)?.seq??0,kg:10,
    active,ready:1,gap:rep && rep.seq>after+1,rep})}
  }
 });
 vm.runInContext(script,ctx);
 return {el:element,poll:()=>vm.runInContext('poll()',ctx),drawing};
}
let app=browser();await new Promise(setImmediate);await app.poll();
app.el('save').onclick();assert.equal(JSON.parse(stored.get('repSenseRefs'))[0].reps[0].ms,1400);
set++;active=1;available=[];app=browser();await new Promise(setImmediate);
connected=false;await app.poll();assert.match(app.el('state').textContent,/Disconnected/);
available=[tilted];connected=true;await app.poll();app.el('aligned').checked=true;app.el('aligned').onchange();
assert.match(app.el('result').textContent,/3.00 s more time/);
assert.match(app.el('result').textContent,/Left-end dip: 8.0° more/);
assert.ok(app.drawing.some(([name,x])=>name==='lineTo' && x===655));
for(let i=0;i<100;i++)await app.poll();
assert.equal(app.el('current').options.length,1);
available=[{...tilted,seq:4}];await app.poll();assert.match(app.el('gap').textContent,/2–3/);
console.log('PASS synthetic app replay, refresh, disconnect, 100 polls, deduplication and gap display');