// The Byteling web page, served from flash. Plain HTML/JS, no outside resources (it also has
// to work as the setup page when the board is its own access point with no internet).
#pragma once
#include <pgmspace.h>

static const char WEB_PAGE[] PROGMEM = R"HTML(<!doctype html>
<html lang="en"><head><meta charset="utf-8">
<link rel="icon" href="data:,">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Byteling</title>
<style>
:root{--bg:#0b0718;--panel:#160e2c;--edge:#3a2a6a;--text:#efeaff;--dim:#9a90c8;--acc:#5af0ff;--gold:#ffd84a;--warn:#ff5a8a;--good:#7aff9a}
*{box-sizing:border-box}body{margin:0;background:var(--bg);color:var(--text);font:15px/1.4 ui-monospace,Menlo,Consolas,monospace}
header{display:flex;align-items:center;gap:12px;padding:12px 16px;border-bottom:1px solid var(--edge);background:#120a24}
header h1{margin:0;font-size:20px;color:var(--acc);letter-spacing:2px}header .sub{color:var(--dim);font-size:13px}
nav{display:flex;gap:4px;padding:8px 12px;flex-wrap:wrap}nav button{background:none;border:1px solid var(--edge);color:var(--dim);padding:6px 12px;border-radius:6px;cursor:pointer;font:inherit}
nav button.on{color:var(--text);border-color:var(--acc);background:#1d1238}
main{max-width:900px;margin:0 auto;padding:12px}section{display:none}section.on{display:block}
.card{background:var(--panel);border:1px solid var(--edge);border-radius:10px;padding:14px;margin-bottom:12px}
.row{display:flex;gap:14px;flex-wrap:wrap;align-items:flex-start}
canvas.pix{image-rendering:pixelated;image-rendering:crisp-edges;background:linear-gradient(#2a2160,#120a30);border-radius:8px}
h2{margin:0 0 8px;font-size:16px;color:var(--gold)}h3{margin:10px 0 4px;font-size:14px;color:var(--dim)}
.stat{display:flex;justify-content:space-between;gap:12px;padding:2px 0;border-bottom:1px dashed #2a2050}
.hearts span{display:inline-block;width:14px;height:12px;margin-right:3px;background:var(--warn);clip-path:polygon(50% 100%,0 35%,15% 0,50% 20%,85% 0,100% 35%)}
.hearts span.e{background:#433a66}
.btns{display:flex;gap:8px;flex-wrap:wrap}.btns button,button.b{background:#241848;border:1px solid var(--edge);color:var(--text);padding:8px 12px;border-radius:8px;cursor:pointer;font:inherit}
button.b:hover,.btns button:hover{border-color:var(--acc)}button.danger{border-color:var(--warn);color:var(--warn)}
.tag{display:inline-block;padding:1px 7px;border-radius:10px;font-size:12px;border:1px solid var(--edge);color:var(--dim)}
.tag.bad{border-color:var(--warn);color:var(--warn)}.tag.ok{border-color:var(--good);color:var(--good)}
#toast{position:fixed;left:50%;bottom:20px;transform:translateX(-50%);background:#241848;border:1px solid var(--acc);padding:8px 16px;border-radius:8px;opacity:0;transition:opacity .3s;pointer-events:none}
#toast.on{opacity:1}
.grid{display:grid;grid-template-columns:repeat(auto-fill,minmax(200px,1fr));gap:10px}
.sheet{background:#110a24;border:1px solid var(--edge);border-radius:8px;padding:10px}
.sheet .nm{display:flex;justify-content:space-between;align-items:center;margin-bottom:6px}
.sheet .st{margin:-4px 0 6px}.sheet .how{display:none;font-size:12px;margin-top:4px}#sheets.spoil .how{display:block}
label{display:block;margin:8px 0 2px;color:var(--dim);font-size:13px}input,select{width:100%;padding:7px;border-radius:6px;border:1px solid var(--edge);background:#0e0820;color:var(--text);font:inherit}
input[type=checkbox]{width:auto}.two{display:grid;grid-template-columns:1fr 1fr;gap:10px}
.log div{padding:3px 0;border-bottom:1px dashed #2a2050}.log .t{color:var(--dim);margin-right:8px}
small,.muted{color:var(--dim)}a{color:var(--acc)}
</style></head><body>
<header><canvas id="head" class="pix" width="48" height="48"></canvas><div><h1>BYTELING</h1><div class="sub" id="sub">connecting...</div></div></header>
<nav id="nav"><button data-s="pet" class="on">Pet</button><button data-s="sprites">Sprites</button><button data-s="settings">Settings</button><button data-s="log">Log</button></nav>
<main>
<section id="pet" class="on">
 <div class="card" id="setupCard" style="display:none"><h2>Connect to WiFi</h2>
  <div class="muted">The Byteling needs your WiFi for the clock, weather and this page.</div>
  <label>Network name</label><input id="wSsid"><label>Password</label><input id="wPass" type="password">
  <p><button class="b" onclick="saveWifi()">Connect</button></p></div>
 <div class="card row">
  <canvas id="pv" class="pix" width="192" height="192"></canvas>
  <div style="flex:1;min-width:220px">
   <h2 id="nm">-</h2><div id="tags"></div>
   <div class="stat"><span>Hunger</span><span class="hearts" id="hg"></span></div>
   <div class="stat"><span>Strength</span><span class="hearts" id="st"></span></div>
   <div class="stat"><span>Effort</span><span class="hearts" id="ef"></span></div>
   <div class="stat"><span>Energy</span><span id="en"></span></div>
   <div class="stat"><span>Age / weight</span><span id="ag"></span></div>
   <div class="stat"><span>Battles</span><span id="bt"></span></div>
   <div class="stat"><span>Care misses</span><span id="ms"></span></div>
   <div class="stat"><span>Next form</span><span id="nx"></span></div>
   <div class="stat"><span>Weather</span><span id="wx"></span></div>
  </div></div>
 <div class="card"><h2>Care</h2><div class="btns">
  <button onclick="act('meat')">Feed meat</button><button onclick="act('protein')">Feed protein</button>
  <button onclick="act('treat')">Give treat</button><button onclick="act('pill')">Give pill</button>
  <button onclick="act('clean')">Clean</button><button onclick="act('medic')">Medicine</button>
  <button id="lt" onclick="act(S&&S.lights?'lights_off':'lights_on')">Lights</button></div>
  <small>Training and battles happen on the device.</small></div>
</section>
<section id="sprites">
 <div class="card"><h2>Your own sprites</h2>
 <div class="muted">Upload a PNG sprite sheet to replace any built-in art. Frames sit side by side, all square:
 frame size = image height, frame count = width / height. Transparent pixels stay transparent.
 Creatures: up to 8 frames (idle A, idle B, happy, refuse, eat A, eat B, sleep, attack), facing left,
 16/24/32/48 or 96 px. Icons and items keep their frame order and come at full or half size.
 Scenes are one 160x58 picture (or 320x116, halved), no transparency.
 Download any sheet as a PNG to use as a template.</div>
 <p class="muted" id="fsfree"></p>
 <label><input type="checkbox" id="spoil"> Show how to evolve into each form (spoilers)</label></div>
 <div class="grid" id="sheets"></div>
</section>
<section id="settings"><div class="card"><h2>Settings</h2>
 <div class="two"><div><label>Nickname (blank = species name)</label><input id="s_nick" maxlength="11"></div>
 <div><label>Game speed</label><select id="s_speed"><option value="1">x1 (real time)</option><option value="10">x10</option><option value="60">x60</option></select></div></div>
 <div><label>Difficulty</label><select id="s_difficulty"><option value="easy">Easy</option><option value="normal">Normal</option><option value="hard">Hard</option></select>
 <div class="muted">Easy: hearts drain slower, a call waits 45 min before it's a mistake, and it takes days of neglect to die.
 Hard: hungrier, 10 min calls, sicker and quicker to die. Evolution rules are the same on every level.</div></div>
 <div class="two"><div><label>Deep sleep after idle (minutes, 0 = never)</label><input id="s_sleep" type="number" min="0" max="240"></div>
 <div><label>Brightness (20-255)</label><input id="s_bright" type="number" min="20" max="255"></div></div>
 <label><input type="checkbox" id="s_mortal"> Pets can die from neglect, illness or old age</label>
 <label><input type="checkbox" id="s_weatherfx"> Real weather affects care (heat: hungrier, cold: weaker, storms: restless)</label>
 <label><input type="checkbox" id="s_tempf"> Show temperatures in Fahrenheit</label>
 <label><input type="checkbox" id="s_flip"> Screen upside down</label>
 <h3>Location and time</h3>
 <div class="two"><div><label>Latitude (0 = from your IP)</label><input id="s_lat"></div><div><label>Longitude</label><input id="s_lon"></div></div>
 <label>UTC offset in hours, used until the weather service reports yours</label><input id="s_tz">
 <h3>WiFi</h3>
 <div class="two"><div><label>Network</label><input id="s_ssid"></div><div><label>Password (blank = keep)</label><input id="s_pass" type="password"></div></div>
 <h3>Webhook</h3>
 <label>POST the pet's state as JSON to this URL every 15 minutes and on events (blank = off)</label><input id="s_webhook" placeholder="http://homeassistant.local:8123/api/webhook/byteling">
 <p><button class="b" onclick="saveSettings()">Save</button> <button class="b" onclick="cmd('sync').then(()=>toast('Syncing'))">Sync clock &amp; weather</button></p>
 </div>
 <div class="card"><h2>Start over</h2><div class="muted">Your current Byteling is gone for good.</div>
 <p><button class="b danger" onclick="if(confirm('Start over with a new egg?'))cmd('newegg yes').then(()=>toast('A new egg!'))">New egg</button></p></div>
</section>
<section id="log"><div class="card"><h2>History</h2><div class="log" id="logl"></div></div></section>
</main><div id="toast"></div>
<script>
let S=null,sheetCache={},anim=0,TF=false,SP=null;
const $=id=>document.getElementById(id);
const WX={0:'clear',1:'mostly clear',2:'partly cloudy',3:'overcast',45:'fog',48:'fog',51:'drizzle',53:'drizzle',55:'drizzle',61:'rain',63:'rain',65:'heavy rain',66:'freezing rain',67:'freezing rain',71:'snow',73:'snow',75:'heavy snow',77:'snow grains',80:'showers',81:'showers',82:'heavy showers',85:'snow showers',86:'snow showers',95:'thunderstorm',96:'thunderstorm',99:'thunderstorm'};
const EV={new_egg:'A new egg appeared',hatch:'Hatched',evolve:'Evolved',win:'Won a battle',loss:'Lost a battle',mistake:'Care mistake',sick:'Got sick',injured:'Got hurt',healed:'Healed',death:'Returned to the stars',gift_in:'Received a gift',gift_out:'Sent a gift',train_ok:'Training went well',train_fail:'Training failed'};
function toast(t){const e=$('toast');e.textContent=t;e.classList.add('on');clearTimeout(e._t);e._t=setTimeout(()=>e.classList.remove('on'),1800)}
async function cmd(line){const r=await fetch('/api/cmd',{method:'POST',body:line});return r.json()}
async function act(a){const r=await cmd('act '+a);toast(r.ok?'Done':('Not now: '+(r.err||'').replace('_',' ')));refresh()}
document.querySelectorAll('#nav button').forEach(b=>b.onclick=()=>{document.querySelectorAll('#nav button,section').forEach(e=>e.classList.remove('on'));b.classList.add('on');$(b.dataset.s).classList.add('on');if(b.dataset.s=='sprites')loadSheets();if(b.dataset.s=='settings')loadSettings();if(b.dataset.s=='log')loadLog()});
function hearts(n,m=4){let h='';for(let i=0;i<m;i++)h+='<span class="'+(i<n?'':'e')+'"></span>';return h}
function dur(m){if(m<0)return'final form';if(m==0)return'when ready';if(m>=1440)return Math.floor(m/1440)+'d '+Math.floor(m%1440/60)+'h';if(m>=60)return Math.floor(m/60)+'h '+m%60+'m';return m+' min'}
// .spr: "BSPR",1,w,h,n then RGB565 LE pixels; 0xF81F transparent
function decodeSpr(buf){const d=new DataView(buf);if(d.getUint8(0)!=66)return null;const w=d.getUint8(5),h=d.getUint8(6),n=d.getUint8(7);const frames=[];
 for(let f=0;f<n;f++){const im=new ImageData(w,h);for(let i=0;i<w*h;i++){const c=d.getUint16(8+(f*w*h+i)*2,true);if(c==0xF81F)continue;im.data[i*4]=(c>>11)*255/31;im.data[i*4+1]=((c>>5)&63)*255/63;im.data[i*4+2]=(c&31)*255/31;im.data[i*4+3]=255}frames.push(im)}return{w,h,n,frames}}
async function getSheet(name,fresh){if(!fresh&&sheetCache[name])return sheetCache[name];const r=await fetch('/api/sheet?name='+name);const s=decodeSpr(await r.arrayBuffer());sheetCache[name]=s;return s}
function drawFrame(cv,s,f,flip){const c=cv.getContext('2d');c.clearRect(0,0,cv.width,cv.height);if(!s)return;const t=document.createElement('canvas');t.width=s.w;t.height=s.h;t.getContext('2d').putImageData(s.frames[Math.min(f,s.n-1)],0,0);c.imageSmoothingEnabled=false;c.save();if(flip){c.translate(cv.width,0);c.scale(-1,1)}const k=Math.floor(Math.min(cv.width/s.w,cv.height/s.h));c.drawImage(t,(cv.width-s.w*k)/2,(cv.height-s.h*k)/2,s.w*k,s.h*k);c.restore()}
function pose(){if(!S)return 0;if(!S.alive)return 3;if(S.asleep)return 6;return (anim>>1)&1}
setInterval(async()=>{anim++;if(!S)return;const s=await getSheet(S.species);const f=Math.min(pose(),s.n-1);drawFrame($('pv'),s,f,false);drawFrame($('head'),s,f,false)},300);
async function refresh(){try{const r=await fetch('/api/state');S=await r.json()}catch(e){$('sub').textContent='offline';return}
 $('nm').textContent=S.name+(S.name!=S.speciesName?' ('+S.speciesName+')':'');
 let t='<span class="tag">'+S.stage+'</span> ';if(!S.alive)t+='<span class="tag bad">gone</span> ';if(S.asleep)t+='<span class="tag">'+(S.asleep==2?'napping':'asleep')+'</span> ';if(S.sick)t+='<span class="tag bad">sick</span> ';if(S.injured)t+='<span class="tag bad">hurt</span> ';if(S.poop)t+='<span class="tag bad">'+S.poop+' mess</span> ';if(S.calling)t+='<span class="tag bad">calling!</span> ';if(!S.lights)t+='<span class="tag">lights off</span>';
 $('tags').innerHTML=t;$('hg').innerHTML=hearts(S.hunger);$('st').innerHTML=hearts(S.strength);$('ef').innerHTML=hearts(S.effort);$('en').textContent=S.energy;
 $('ag').textContent=Math.floor(S.ageMin/1440)+'d  '+S.weight+'g  (gen '+S.generation+')';$('bt').textContent=S.wins+'/'+S.battles+' won  (lifetime '+S.totalWins+'/'+S.totalBattles+')';$('ms').textContent=S.mistakes;
 $('nx').textContent=dur(S.evolveInMin);const w=S.weather;$('wx').textContent=w.code<0?'unknown':(WX[w.code]||('code '+w.code))+', '+(TF?Math.round(w.temp*1.8+32)+' F':w.temp+' C')+(w.place?' in '+w.place:'');
 const tm=new Date((S.time+S.tz)*1000);$('sub').textContent=tm.toISOString().substr(11,5)+(S.timeOk?'':' (clock not set)')+(S.speed>1?'  x'+S.speed:'')+(S.batt>=0?'  battery '+S.batt+'%':'');
 $('lt').textContent=S.lights?'Lights off':'Lights on';$('setupCard').style.display=S.wifi==2?'none':'block'}
async function saveWifi(){await cmd('set ssid '+$('wSsid').value+'\nset pass '+$('wPass').value);toast('Connecting... the board shows its new address')}
async function loadSettings(){const s=await (await fetch('/api/settings')).json();for(const k of['nick','sleep','bright','lat','lon','ssid','webhook'])$('s_'+k).value=s[k];$('s_speed').value=s.speed;$('s_difficulty').value=(s.difficulty||'normal').toLowerCase();$('s_tz').value=s.tz/3600;for(const k of['mortal','weatherfx','flip','tempf'])$('s_'+k).checked=!!s[k];TF=!!s.tempf}
async function saveSettings(){const L=[];for(const k of['nick','sleep','bright','lat','lon','webhook'])L.push('set '+k+' '+$('s_'+k).value);L.push('set speed '+$('s_speed').value);L.push('set difficulty '+$('s_difficulty').value);L.push('set tz '+Math.round(parseFloat($('s_tz').value||0)*3600));
 for(const k of['mortal','weatherfx','flip','tempf'])L.push('set '+k+' '+($('s_'+k).checked?1:0));const ss=$('s_ssid').value;const cur=(await (await fetch('/api/settings')).json()).ssid;if(ss!=cur)L.push('set ssid '+ss);if($('s_pass').value)L.push('set pass '+$('s_pass').value);
 let bad=[];for(const l of L){const r=await cmd(l);if(!r.ok)bad.push(l.split(' ')[1])}toast(bad.length?'Not saved: '+bad.join(', '):'Saved');refresh()}
async function loadLog(){const L=await (await fetch('/api/log')).json();$('logl').innerHTML=L.map(e=>'<div><span class="t">'+new Date((e.t+(S?S.tz:0))*1000).toISOString().substr(5,11).replace('T',' ')+'</span>'+(EV[e.type]||e.type)+'</div>').join('')||'<div class="muted">Nothing yet.</div>'}
function stageText(s){return s.split(' ').map(w=>/^I+$/.test(w)?w:w[0]+w.slice(1).toLowerCase()).join(' ')}
function spoilInit(){const c=$('spoil');let on=false;try{on=localStorage.getItem('spoil')=='1'}catch(e){}c.checked=on;$('sheets').classList.toggle('spoil',on);c.onchange=()=>{$('sheets').classList.toggle('spoil',c.checked);try{localStorage.setItem('spoil',c.checked?'1':'0')}catch(e){}}}
async function loadSheets(){if(!SP){SP={};try{let f=0;do{const r=await cmd('species '+f);r.species.forEach(x=>SP[x.sheet]=x);f=r.next}while(f)}catch(e){}}spoilInit();const r=await (await fetch('/api/sprites')).json();$('fsfree').textContent='Free space for sprites: '+Math.round(r.fsFree/1024)+' KB';const g=$('sheets');g.innerHTML='';
 for(const s of r.sheets){const d=document.createElement('div');d.className='sheet';d.innerHTML='<div class="nm"><b>'+s.label+'</b>'+(s.inUse?'<span class="tag ok">custom</span>':(s.custom?'<span class="tag bad">rejected</span>':'<span class="tag">built in</span>'))+'</div>'+(SP[s.name]?'<div class="muted st">'+stageText(SP[s.name].stage)+'</div>':'')+'<canvas class="pix" width="176" height="96"></canvas><div class="muted">'+s.curN+' x '+s.curW+' px</div>'+(SP[s.name]&&SP[s.name].how?'<div class="how muted">'+SP[s.name].how+'</div>':'')+'<div class="btns" style="margin-top:6px"><button class="up">Upload PNG</button><button class="dl">PNG</button>'+(s.custom?'<button class="rv danger">Revert</button>':'')+'</div><input type="file" accept="image/png" style="display:none">';
  g.appendChild(d);const cv=d.querySelector('canvas');getSheet(s.name,true).then(sh=>{let f=0;const tick=()=>{if(!d.isConnected)return;drawFrame(cv,sh,f%sh.n,false);f++;setTimeout(tick,500)};tick()});
  const fi=d.querySelector('input');d.querySelector('.up').onclick=()=>fi.click();fi.onchange=()=>uploadPng(s,fi.files[0]);
  d.querySelector('.dl').onclick=async()=>{const sh=await getSheet(s.name);const c=document.createElement('canvas');c.width=sh.w*sh.n;c.height=sh.h;sh.frames.forEach((f,i)=>c.getContext('2d').putImageData(f,i*sh.w,0));const a=document.createElement('a');a.href=c.toDataURL('image/png');a.download=s.name+'.png';a.click()};
  const rv=d.querySelector('.rv');if(rv)rv.onclick=async()=>{await fetch('/api/sprite?name='+s.name,{method:'DELETE'});delete sheetCache[s.name];toast('Back to the built-in art');loadSheets()}}}
function uploadPng(s,file){if(!file)return;const img=new Image();img.onload=async()=>{const h=img.height,w=img.width;
  let fw=h,fh=h,n,step=1;const scene=s.n==1;
  if(scene){if(w==s.w*2&&h==s.h*2)step=2;else if(w!=s.w||h!=s.h){toast('Scenes are '+s.w+'x'+s.h+' or '+(s.w*2)+'x'+(s.h*2)+' px');return}fw=s.w;fh=s.h;n=1}
  let ox=0,oy=0;
  if(!scene){if(w%h){toast('Width must be a whole number of square frames (this is '+w+'x'+h+')');return}n=w/h;const creature=s.n==8&&s.name!='icons'&&s.name!='items';
  if(creature&&n>8){toast('Creatures have at most 8 frames; this has '+n);return}
  if(creature&&h>96){toast('Creature frames are at most 96 px; these are '+h);return}
  if(creature){fw=fh=[16,24,32,48,96].find(v=>v>=h);ox=(fw-h)>>1;oy=fw-h}
  if(!creature&&(n<s.n||(h!=s.w&&h*2!=s.w))){toast('Needs '+s.n+' frames of '+s.w+' or '+(s.w/2)+' px');return}}
  const c=document.createElement('canvas');c.width=w;c.height=h;const x=c.getContext('2d');x.drawImage(img,0,0);const px=x.getImageData(0,0,w,h).data;
  const buf=new ArrayBuffer(8+fw*fh*n*2),dv=new DataView(buf);[66,83,80,82,1,fw,fh,n].forEach((v,i)=>dv.setUint8(i,v));let o=8;
  for(let f=0;f<n;f++)for(let y=0;y<fh;y++)for(let xx=0;xx<fw;xx++){const sx=xx-ox,sy=y-oy,src=scene?fw:h;let v=0xF81F;
  if(sx<0||sy<0||sx>=src||sy>=(scene?fh:h)){dv.setUint16(o,v,true);o+=2;continue}
  const i=((sy*step)*w+f*src+sx*step)*4;if(scene||px[i+3]>=128){v=((px[i]>>3)<<11)|((px[i+1]>>2)<<5)|(px[i+2]>>3);if(v==0xF81F)v=0xF81E}dv.setUint16(o,v,true);o+=2}
  const fd=new FormData();fd.append('file',new Blob([buf]),s.name+'.spr');const r=await (await fetch('/api/sprite?name='+s.name,{method:'POST',body:fd})).json();
  if(r.ok){delete sheetCache[s.name];toast('Uploaded '+s.label);loadSheets()}else toast('Rejected: '+r.err)};img.src=URL.createObjectURL(file)}
refresh();setInterval(refresh,3000);
</script></body></html>)HTML";
