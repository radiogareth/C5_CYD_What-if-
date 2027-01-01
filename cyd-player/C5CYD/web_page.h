// web_page.h - the settings page. The look is all in the :root colours and the <style> block. GPL-3.0
#pragma once
static const char WEB_PAGE[] PROGMEM = R"PAGE(<!DOCTYPE html>
<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>C5CYD settings</title>
<style>
:root{--bg:#111;--card:#222;--edge:#444;--field:#000;--line:#555;--text:#eee;--dim:#aaa;--link:#8bf;--go:#2a6;--ok:#6d6;--bad:#f64}
*{box-sizing:border-box}body{font-family:system-ui,sans-serif;background:var(--bg);color:var(--text);margin:0;padding:16px}main{max-width:420px;margin:0 auto}
h1{font-size:1.3em;margin:0 0 4px}h2{font-size:1.1em;margin:26px 0 4px}p{color:var(--dim);margin:6px 0 14px}.small{font-size:.9em}.bad{color:var(--bad)}.ok{color:var(--ok)}
label{display:block;margin:14px 0 4px;color:var(--dim)}label.c{color:var(--text);padding:4px 0}
input:not([type=checkbox]),select{display:block;width:100%;margin-top:4px;padding:11px;font:inherit;background:var(--field);color:#fff;border:1px solid var(--line);border-radius:8px}
button{width:100%;padding:13px;margin-top:16px;font:inherit;font-size:1.05em;background:var(--go);color:#fff;border:0;border-radius:8px;cursor:pointer}
button.n{display:flex;justify-content:space-between;padding:11px 12px;margin:6px 0;font-size:1em;text-align:left;background:var(--card);border:1px solid var(--edge);color:var(--text)}button.n span{color:#999}
button.l{width:auto;margin:0;padding:6px 0;background:none;color:var(--link);font-size:.9em;text-decoration:underline}
:focus-visible{outline:2px solid var(--link);outline-offset:2px}#call{text-transform:uppercase}[hidden]{display:none!important}
</style></head><body><main>
<h1>C5CYD settings</h1><p id="time"></p><p id="status" role="status">Loading</p>
<form id="set">
<label>Callsign<input id="call" maxlength="15" autocomplete="off" autocapitalize="characters" spellcheck="false"></label>
<label>File<select id="file"></select></label>
<label>Band<select id="band6"><option value="0">13 cm</option><option value="1">6 cm</option></select></label>
<label>Symbol rate<select id="sr"><option value="125000">125 kS</option><option value="250000">250 kS</option><option value="333000">333 kS</option></select></label>
<label>13 cm frequency, MHz<input id="f13" inputmode="decimal"></label><label>6 cm frequency, MHz<input id="f6" inputmode="decimal"></label>
<label>13 cm frequency offset, kHz. Minus if the signal is too high<input id="ofs13" maxlength="5" autocomplete="off"></label><label>6 cm frequency offset, kHz. Follows 13 cm until you change it<input id="ofs6" maxlength="5" autocomplete="off"></label>
<label>Playing<select id="repeat"><option value="0">Repeat this file</option><option value="1">Repeat all files</option><option value="3">Repeat all stills</option><option value="4">Repeat all videos</option><option value="2">Play once</option></select></label>
<label>Seconds for each file when repeating all (0 = full length)<input id="hold" inputmode="numeric" maxlength="4"></label>
<label>Aerial<select id="ant"><option value="-1">As set in the C5 (normally external)</option><option value="0">Internal (on the C5 board)</option><option value="1">External (IPEX socket)</option></select></label>
<label class="c"><input type="checkbox" id="dry"> Test mode: the RF stage stays off</label>
<label>Time zone<select id="tz"><option value="GMT0BST,M3.5.0/1,M10.5.0">UK</option><option value="GMT0IST,M3.5.0/1,M10.5.0">Ireland</option><option value="WET0WEST,M3.5.0/1,M10.5.0">Portugal</option><option value="CET-1CEST,M3.5.0,M10.5.0/3">Central Europe</option><option value="EET-2EEST,M3.5.0/3,M10.5.0/4">Eastern Europe</option><option value="UTC0">UTC</option><option value="EST5EDT,M3.2.0,M11.1.0">US Eastern</option><option value="CST6CDT,M3.2.0,M11.1.0">US Central</option><option value="MST7MDT,M3.2.0,M11.1.0">US Mountain</option><option value="PST8PDT,M3.2.0,M11.1.0">US Pacific</option><option value="AEST-10AEDT,M10.1.0,M4.1.0/3">Sydney, Melbourne</option><option value="NZST-12NZDT,M9.5.0,M4.1.0/3">New Zealand</option></select></label>
<button>Save settings</button><p id="saySet" class="say" role="status"></p></form>
<form id="wifi" hidden><h2>WiFi setup</h2><p>Pick your home WiFi and type its password.</p><div id="nets"></div>
<button type="button" class="l" id="again">Look again</button>
<label>Network name<input id="ssid" maxlength="32" autocomplete="off" autocapitalize="none" spellcheck="false"></label>
<label>Password<input id="pass" type="password" maxlength="63" autocomplete="off"></label>
<label class="c small"><input type="checkbox" id="show"> Show password</label>
<button>Save and connect</button><p id="sayWifi" class="say" role="status"></p></form>
<p class="small">The level, start and stop are only on the CYD's own screen. Its Wi-Fi is off while it transmits, so this page does not answer then. To change the network, use Settings, Wi-Fi, Choose network on the CYD.</p>
</main><script>
const $=i=>document.getElementById(i),links=['No reply from the C5','C5 ready','C5 starting','On air','Stopping','C5 restarting'],fields=['call','file','band6','sr','repeat','hold','ant','tz','ofs13','ofs6'];
let first=true;
function say(id,t,bad){$(id).textContent=t;$(id).className='say '+(bad?'bad':'ok')}
function pick(sel,v){if(![...sel.options].some(o=>o.value===v))sel.add(new Option(v||'Choose a file',v));sel.value=v}
async function state(fill){try{const r=await fetch('/api/state'),s=await r.json();
$('time').textContent=s.time||'Time not set yet';$('status').textContent=links[s.link]+(s.msg?'. '+s.msg:'');
$('wifi').hidden=!s.setup;if(s.setup&&s.wifi)say('sayWifi',s.wifi,!s.trying);
if(fill){$('file').replaceChildren(...s.files.map(f=>new Option(f,f)));for(const k of fields)$(k).tagName==='SELECT'?pick($(k),String(s[k])):$(k).value=s[k];
$('f13').value=(s.f13/1000).toFixed(3);$('f6').value=(s.f6/1000).toFixed(3);$('dry').checked=!!s.dry;
if(first&&s.setup){$('set').before($('wifi'));scan(false)}first=false}return true}catch(e){$('status').textContent='The CYD is not answering. It may be transmitting.';return false}}
async function post(u,d){const r=await fetch(u,{method:'POST',headers:{'X-C5CYD':'1'},body:new URLSearchParams(d)}),t=await r.text();if(!r.ok)throw Error(t)}
$('set').onsubmit=async e=>{e.preventDefault();say('saySet','Saving');const d={f13:$('f13').value.replace(',','.'),f6:$('f6').value.replace(',','.'),dry:$('dry').checked?1:0};for(const k of fields)d[k]=$(k).value;
try{await post('/api/set',d);say('saySet','Saved');state(true)}catch(x){say('saySet',x instanceof TypeError?'The CYD is not answering':x.message,true)}};
async function scan(again){say('sayWifi','Looking for networks');for(let i=0;i<15;i++){try{const s=await(await fetch('/api/scan'+(again&&!i?'?again=1':''))).json();
if(!s.busy){$('nets').replaceChildren(...s.nets.map(([n,db,lock])=>{const b=document.createElement('button'),q=document.createElement('span');b.type='button';b.className='n';b.textContent=n;q.textContent=(lock?'':'open ')+'||||'.slice(0,db>-60?4:db>-70?3:db>-80?2:1);b.append(q);b.onclick=()=>{$('ssid').value=n;$('pass').focus()};return b}));say('sayWifi',s.nets.length?'':'No networks found',!s.nets.length);return}}catch(e){}await new Promise(r=>setTimeout(r,1000))}say('sayWifi','No networks found. Look again.',true)}
$('file').onchange=()=>{const m=$('file').value.match(/ (125|250|333) kS$/);if(m)$('sr').value=m[1]+'000'};
$('again').onclick=()=>scan(true);$('show').onclick=()=>$('pass').type=$('show').checked?'text':'password';
$('wifi').onsubmit=async e=>{e.preventDefault();const n=$('ssid').value.trim();
try{await post('/api/wifi',{ssid:n,pass:$('pass').value});say('sayWifi','Trying '+n+'. The CYD\'s screen also shows how it goes.')}catch(x){say('sayWifi',x instanceof TypeError?'The CYD is not answering':x.message,true)}};
(async()=>{while(!await state(true))await new Promise(r=>setTimeout(r,2000));setInterval(()=>state(false),4000)})();
</script></body></html>)PAGE";
