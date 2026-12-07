// Run on a laptop joined to the real RepSense AP, alongside Safari.
const until=Date.now()+60000;
let ok=0,failed=0,seq=1;
async function client(){
 while(Date.now()<until){
  const id=seq++;
  try{
   const r=await fetch('http://192.168.4.1/api',{method:'POST',headers:{'Content-Type':'application/json'},
    body:JSON.stringify({id,op:'status',after:0}),signal:AbortSignal.timeout(2000)});
   if(!r.ok || (await r.json()).id!==id)throw Error();
   ok++;
  }catch{failed++}
 }
}
await Promise.all([client(),client()]);console.log({ok,failed});