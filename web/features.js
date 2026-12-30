'use strict';
/* Preferences, data export and backup, suggested questions, redaction, first-run setup and dialog behaviour. */

/* ------------------------------------------------------------- formatting */
/* Month and day names follow the interface language; order and separators follow the chosen number format. */
function dateLocale(){
  const own=String(prefs.locale).split('-')[0]===prefs.language;
  return fullLocale(own?prefs.locale:prefs.language==='en'?'en-GB':prefs.language==='pt'?'pt-BR':prefs.language);
}
function fmtDate(iso,opt){
  const m=/^(\d{4})-(\d{2})(?:-(\d{2}))?$/.exec(String(iso));if(!m)return String(iso);
  const d=new Date(Date.UTC(+m[1],+m[2]-1,+(m[3]||1)));
  const o=opt||(m[3]?{day:'2-digit',month:'short',year:'numeric'}:{month:'long',year:'numeric'});
  try{return new Intl.DateTimeFormat(dateLocale(),{...o,timeZone:'UTC'}).format(d)}catch(e){return String(iso)}
}
/* The server owns the list of currencies (src/prefs.c). The common ones come first. */
const COMMON=['INR','USD','EUR','GBP','JPY','CNY','AUD','CAD','CHF','SGD','AED','SAR','BRL','MXN','ZAR'];
function currencyList(){const all=String(prefs.currencies||'').split(' ').filter(Boolean);return all.length?all:COMMON}
const LOCALE_LIST=['en-IN','en-US','en-GB','de-DE','fr-FR','es-ES','pt-BR','de-CH','sv-SE','ar-EG','zh-CN','ja-JP'];
const LOCALE_SPECIAL={EUR:'de-DE',XOF:'fr-SN',XAF:'fr-CM',XPF:'fr-PF',XCD:'en-AG',XCG:'nl-CW',CHF:'de-CH',CAD:'en-CA',INR:'en-IN',ZAR:'en-ZA'};
/* The number format used where a currency comes from: its first two letters are the country. */
function localeFor(code){
  if(LOCALE_SPECIAL[code])return LOCALE_SPECIAL[code];
  try{const cc=code.slice(0,2),l=new Intl.Locale('und-'+cc).maximize().language+'-'+cc;return Intl.NumberFormat.supportedLocalesOf([l]).length?l:'en-GB'}catch(e){return 'en-GB'}
}
/* Selects the format in a list, adding it when it is not there yet. */
function pickLocale(select,code){const l=localeFor(code);if(![...select.options].some(o=>o.value===l))select.insertAdjacentHTML('afterbegin',`<option value="${l}" translate="no">${esc(localeSample(l))}</option>`);select.value=l}
function currencyName(code){try{return new Intl.DisplayNames([prefs.language],{type:'currency'}).of(code)}catch(e){return code}}
function localeSample(l){
  l=fullLocale(l);
  const n=new Intl.NumberFormat(l,{minimumFractionDigits:2}).format(1234567.89);
  return n+' · '+new Intl.DateTimeFormat(l,{day:'2-digit',month:'2-digit',year:'numeric',timeZone:'UTC'}).format(new Date(Date.UTC(2026,11,31)));
}
const optionList=(items,current)=>items.map(([v,l,raw])=>`<option value="${esc(v)}" ${v===current?'selected':''} ${raw?'translate="no"':''}>${esc(l)}</option>`).join('');
function currencyOptions(){
  const all=currencyList(),row=c=>[c,c+' — '+currencyName(c),1];
  return `<optgroup label="${esc(tr('Common'))}">${optionList(COMMON.map(row),prefs.currency)}</optgroup><optgroup label="${esc(tr('All currencies'))}">${optionList(all.filter(c=>!COMMON.includes(c)).map(row),prefs.currency)}</optgroup>`;
}
const localeOptions=()=>optionList((LOCALE_LIST.includes(prefs.locale)?LOCALE_LIST:[prefs.locale,...LOCALE_LIST]).map(l=>[l,localeSample(l),1]),prefs.locale);
const languageOptions=()=>optionList(Object.entries(I18N_LANGS).map(([k,v])=>[k,v,1]),prefs.language);

/* ------------------------------------------------------------ preferences */
async function applyPrefs(p){Object.assign(prefs,p);applyTheme(prefs.theme);try{await setLanguage(prefs.language)}catch(e){notify(e.message,true)}updateTitle()}
async function savePrefs(change){await applyPrefs(await api('/api/prefs',{method:'POST',body:JSON.stringify(change)}))}
function updateTitle(){
  const names={overview:'Overview',ledger:'Ledger',import:'Import',insights:'Insights',budgets:'Budgets',accounts:'Accounts',settings:'Settings'};
  document.title=(profile?tr(names[page])+' — ':'')+'Quillpenny';
}
function prefsPanel(){
  return `<div class="panel"><form id="prefsform" class="formgrid">
<label class="field">Language<select name="language">${languageOptions()}</select></label>
<label class="field">Theme<select name="theme">${optionList([['dark','Dark'],['light','Light'],['auto','Same as this computer']],prefs.theme)}</select></label>
<label class="field">Currency<select name="currency">${currencyOptions()}</select></label>
<label class="field">Numbers and dates<select name="locale">${localeOptions()}</select></label>
<label class="field">Dates in statements<select name="date_order">${dateOrderOptions(prefs.date_order)}</select></label>
<div style="align-self:end"><button class="btn">Save preferences</button></div></form>
<p class="hint">Changing the currency changes the symbol only. Saved amounts are not converted.</p></div>`;
}
const dateOrderOptions=v=>optionList([['auto','Detect day and month'],['dmy','Day/month (31/12)'],['mdy','Month/day (12/31)']],v);
function wirePrefs(){
  const f=document.querySelector('#prefsform');if(!f)return;
  f.elements.currency.onchange=()=>pickLocale(f.elements.locale,f.elements.currency.value);
  f.onsubmit=async e=>{e.preventDefault();try{await savePrefs(Object.fromEntries(new FormData(f)));settings();installSectionMotion();updateRuler();notify('Preferences saved.')}catch(err){notify(err.message,true)}};
}

/* ------------------------------------------------- export, backup, restore */
async function rawFetch(path,options={}){
  const r=await fetch(path,{...options,headers:{'X-Quillpenny-Token':token,...(options.headers||{})}});
  if(!r.ok)throw Error('The server refused the request ('+r.status+').');
  return r;
}
async function download(path,name,options){
  const r=await rawFetch(path,options);
  if((r.headers.get('Content-Type')||'')==='application/json'&&!/\.json$/.test(name)){const j=await r.json();throw Error(j.error||'The file could not be created.')}
  saveBlob(await r.blob(),name);
}
function saveBlob(blob,name){const a=document.createElement('a');a.href=URL.createObjectURL(blob);a.download=name;a.click();setTimeout(()=>URL.revokeObjectURL(a.href),4000)}
const fileStamp=()=>today();
function dataPanel(){
  const demo=tx.filter(t=>t.notes===DEMO_NOTE).length;
  return `<div class="panel"><h3 class="panel-title">Export</h3><p class="hint">All transactions, written to a file on this computer. Nothing is sent anywhere.</p>
<div class="actions"><button class="btn secondary" type="button" id="export">CSV</button><button class="btn secondary" type="button" id="exportXlsx">Excel</button><button class="btn secondary" type="button" id="exportJson">JSON</button></div>
<div class="divider"></div><h3 class="panel-title">Backup</h3><p class="hint">A backup holds everything: transactions, budgets, rules, reports, import history and preferences. A copy also stays in the data/backup folder. Backups are not encrypted, so keep them somewhere private.</p>
<div class="actions"><button class="btn" type="button" id="backup">Back up now</button><label class="btn secondary filebtn">Restore a backup…<input type="file" id="restore" accept=".db" class="visually-hidden"></label></div>
<p class="hint">Restoring replaces the current ledger. The app saves a backup of it first.</p>
${demo?`<div class="divider"></div><h3 class="panel-title">Sample data</h3><p class="hint">${demo} fictional sample transactions are in your ledger.</p><button class="btn secondary danger" type="button" id="demoRemove">Remove sample data</button>`:''}
<div class="divider"></div><h3 class="panel-title">Share a statement layout</h3><p class="hint">If your bank's statement is not read correctly, this makes a copy with names, numbers and references hidden, so you can attach it to a bug report. The original file is not kept.</p>
<div class="actions"><label class="btn secondary filebtn">Hide personal details in a file…<input type="file" id="redactFile" accept=".pdf,.txt,.csv" class="visually-hidden"></label></div></div>`;
}
async function restoreBackup(file){
  if(!file)return false;
  if(file.size>64*1024*1024)throw Error('The backup is larger than 64 MB.');
  const r=await (await rawFetch('/api/restore',{method:'POST',headers:{'Content-Type':'application/octet-stream'},body:file})).json();
  if(!r.ok)throw Error(r.error);
  await refresh();notify('Backup restored: '+r.transactions+' transactions.');return true;
}
function wireData(){
  const on=(id,fn)=>{const b=document.querySelector(id);if(b)b.onclick=async()=>{b.disabled=true;try{await fn()}catch(e){notify(e.message,true)}finally{b.disabled=false}}};
  on('#export',async()=>{await download('/api/export/csv','quillpenny-'+fileStamp()+'.csv');notify('Export saved.')});
  on('#exportXlsx',async()=>{await download('/api/export/xlsx','quillpenny-'+fileStamp()+'.xlsx');notify('Export saved.')});
  on('#exportJson',async()=>{await download('/api/export/json','quillpenny-'+fileStamp()+'.json');notify('Export saved.')});
  on('#backup',async()=>{await download('/api/backup','quillpenny-backup-'+fileStamp()+'.db',{method:'POST',body:'{}'});notify('Backup saved.')});
  on('#demoRemove',async()=>{if(!confirm(tr('Remove all sample transactions?')))return;const r=await api('/api/demo/remove',{method:'POST',body:'{}'});await refresh();settings();notify(r.removed+' sample transactions removed.')});
  const restore=document.querySelector('#restore');
  if(restore)restore.onchange=async()=>{const f=restore.files[0];restore.value='';if(!f||!confirm(tr('Replace the current ledger with this backup? A backup of the current ledger is saved first.')))return;try{await restoreBackup(f);goto('overview')}catch(e){notify(e.message,true)}};
  const red=document.querySelector('#redactFile');
  if(red)red.onchange=async()=>{const f=red.files[0];red.value='';if(!f)return;try{await redactFile(f)}catch(e){notify(e.message,true)}};
}

/* --------------------------------------------------------------- redaction */
async function redactFile(file){
  if(file.size>7e6)throw Error('The file is larger than 7 MB.');
  let body;
  if(/\.pdf$/i.test(file.name))body={base64:await fileBase64(file)};
  else{let text=await readTextFile(file);if(/\.csv$/i.test(file.name))text=csvToLayoutText(parseCsvText(text));body={text}}
  const r=await api('/api/redact',{method:'POST',body:JSON.stringify(body)});
  openModal(`<div class="eyebrow">HIDDEN COPY</div><h2>Check before you share</h2><p class="hint">Unknown words are replaced with x and digits with random digits. Dates and column titles stay, because they show the layout. Read it once and change anything you do not want to share.</p><textarea id="redacted" class="redacted" spellcheck="false" wrap="off" aria-label="Text with personal details hidden"></textarea><div class="form-actions"><button class="btn" type="button" id="redactSave">Save as text file</button><button class="btn secondary" type="button" id="redactClose">Close</button></div>`);
  document.querySelector('#redacted').value=r.text;
  document.querySelector('#redactSave').onclick=()=>saveBlob(new Blob([document.querySelector('#redacted').value],{type:'text/plain'}),'statement-layout.txt');
  document.querySelector('#redactClose').onclick=closeModal;
}

/* ------------------------------------------------------------- reading files */
async function fileBase64(file){const bytes=new Uint8Array(await file.arrayBuffer());let s='';for(let o=0;o<bytes.length;o+=8192)s+=String.fromCharCode(...bytes.subarray(o,o+8192));return btoa(s)}
/* Bank exports are UTF-8 or, in Europe, often Windows-1252. */
function decodeBytes(buf){try{return new TextDecoder('utf-8',{fatal:true}).decode(buf)}catch(e){return new TextDecoder('windows-1252').decode(buf)}}
async function readTextFile(file){return decodeBytes(await file.arrayBuffer())}

/* ------------------------------------------------------ suggested questions */
const ASK=[['save','Help me save more'],['top','Which category has the most spending?'],['compare','Compare with the previous month'],['recurring','Which payments repeat every month?']];
let askAccount=0,askMonth='',askLast=null,askSeq=0;
function askMonths(){return [...new Set(tx.filter(t=>t.type==='expense'||t.type==='income').map(t=>t.date.slice(0,7)))].sort().reverse()}
function askPanel(){
  const months=askMonths();
  if(!months.length)return empty('?','No questions yet','Record or import transactions, then ask about a month.');
  if(!months.includes(askMonth))askMonth=months[0];
  return `<div class="panel"><div class="ask-choice"><label class="field ask-month">Month<select id="askMonth">${optionList(months.map(m=>[m,fmtDate(m),1]),askMonth)}</select></label>${accountField('askAccount','Account',askAccount,'All accounts','ask-month')}</div><div class="actions ask-buttons">${ASK.map(([k,l])=>`<button class="btn secondary ask" type="button" data-ask="${k}">${l}</button>`).join('')}</div><div id="askResult" aria-live="polite"></div></div>`;
}
function factHtml(f){
  const args=f.a.map(x=>x.m!==undefined?fmt(x.m):x.p!==undefined?x.p+'%':x.n!==undefined?String(x.n):x.d!==undefined?fmtDate(x.d):x.c!==undefined?tr(x.c):x.s);
  return esc(tr(f.t,...args));
}
/* Every amount in the model's answer must be one of the calculated amounts. */
function amountsAgree(answer,plain){
  const nums=s=>(String(s).match(/\d[\d,]*(?:\.\d+)?/g)||[]).map(n=>Number(n.replace(/,/g,'')));
  const known=new Set(nums(plain));return nums(answer).every(n=>known.has(n)||n<=12);
}
async function ask(question){
  const box=document.querySelector('#askResult'),seq=++askSeq;if(!box)return;
  document.querySelectorAll('.ask').forEach(b=>b.setAttribute('aria-pressed',String(b.dataset.ask===question)));
  try{
    const ai=await api('/api/ai/status').catch(()=>({}));
    const r=await api('/api/ask',{method:'POST',body:JSON.stringify({question,month:askMonth,account_id:askAccount,explain:ai.state==='ready'&&!aiJobPending?1:0})});
    if(seq!==askSeq)return;
    askLast={question,month:askMonth};
    box.innerHTML=`<ul class="facts" translate="no">${r.facts.map(f=>`<li>${factHtml(f)}</li>`).join('')}</ul><p class="hint">Calculated from your ledger.</p>${r.explaining?'<div class="report-document" id="askAi"><p class="hint">The local AI is writing an explanation…</p></div>':ai.state==='ready'?'<p class="hint">The local AI is busy, so only the calculated facts are shown.</p>':'<p class="hint">Start the offline AI below to get an explanation in words as well. It is optional.</p>'}`;
    if(!r.explaining)return;
    aiJobPending=true;
    await pollAiJob(async s=>{aiJobPending=false;const out=document.querySelector('#askAi');if(!out||seq!==askSeq)return;
      const good=amountsAgree(s.result,r.plain);
      out.innerHTML=good?`<div class="eyebrow">AI EXPLANATION</div><div class="report" translate="no"></div>`:'<p class="hint">The AI answer contained an amount that is not in the calculated facts, so it is not shown.</p>';
      if(good)out.querySelector('.report').textContent=s.result.trim()},
      e=>{aiJobPending=false;const out=document.querySelector('#askAi');if(out&&seq===askSeq)out.innerHTML='<p class="hint">The AI explanation did not arrive. The facts above are complete without it.</p>'});
  }catch(e){if(seq===askSeq)box.innerHTML=`<p class="hint" role="alert">${esc(e.message)}</p>`}
}
function wireAsk(){
  const m=document.querySelector('#askMonth');if(!m)return;
  m.onchange=()=>{askMonth=m.value;if(askLast)ask(askLast.question)};
  const acc=document.querySelector('#askAccount');if(acc)acc.onchange=()=>{askAccount=+acc.value;if(askLast)ask(askLast.question)};
  document.querySelectorAll('.ask').forEach(b=>b.onclick=()=>ask(b.dataset.ask));
  if(askLast&&askMonths().includes(askLast.month))ask(askLast.question);
}

/* ----------------------------------------------------------- first-run setup */
const DEMO_NOTE='Fictional demonstration data';
/* The sample file has fixed dates; move them so the newest month is the current one. */
function shiftDemoDates(rows,now=new Date()){
  const last=rows.map(r=>r.date).sort().at(-1),delta=(now.getFullYear()*12+now.getMonth())-(+last.slice(0,4)*12+ +last.slice(5,7)-1);
  const todayIso=now.getFullYear()+'-'+String(now.getMonth()+1).padStart(2,'0')+'-'+String(now.getDate()).padStart(2,'0');
  return rows.map(r=>{
    const k=+r.date.slice(0,4)*12+ +r.date.slice(5,7)-1+delta,y=Math.floor(k/12),m=k%12,d=Math.min(+r.date.slice(8),new Date(y,m+1,0).getDate());
    const iso=y+'-'+String(m+1).padStart(2,'0')+'-'+String(d).padStart(2,'0');
    return {...r,date:iso>todayIso?todayIso:iso};
  });
}
function onboarding(){
  main.classList.add('first-run');
  main.innerHTML=`<div class="screen">${head('00','First run','Make it yours.','Your finance data stays on this computer. No account, cloud, or subscription.')}
<div class="panel setup"><form id="onboard"><div class="formgrid">
<label class="field wide">Your name or nickname<input name="nickname" required maxlength="80" autocomplete="off" placeholder="What should we call you?"></label>
<label class="field">Language<select name="language">${languageOptions()}</select></label>
<label class="field">Theme<select name="theme">${optionList([['dark','Dark'],['light','Light'],['auto','Same as this computer']],prefs.theme)}</select></label>
<label class="field">Currency<select name="currency">${currencyOptions()}</select></label>
<label class="field">Numbers and dates<select name="locale">${localeOptions()}</select></label></div>
<p class="hint">You can change all of this later in Settings.</p>
<div class="actions"><button class="btn">Enter workspace →</button><button class="btn secondary" type="button" id="demoStart">Explore with sample data</button><label class="btn secondary filebtn">Restore a backup…<input type="file" id="setupRestore" accept=".db" class="visually-hidden"></label></div>
<p class="hint">Sample data is fictional and can be removed in Settings with one click.</p></form></div>
<div class="panel setup"><h3 class="panel-title">About the optional AI</h3><p class="hint">Importing, budgets and all totals work without AI. If you put a GGUF model file in the models folder, the app can also suggest categories and explain your spending. The model runs on this computer.</p></div></div>`;
  const f=document.querySelector('#onboard'),e=f.elements;
  const redraw=async change=>{const nick=e.nickname.value;try{await savePrefs(change)}catch(err){notify(err.message,true)}onboarding();document.querySelector('#onboard').elements.nickname.value=nick};
  e.language.onchange=()=>redraw({language:e.language.value});
  e.theme.onchange=()=>savePrefs({theme:e.theme.value}).catch(err=>notify(err.message,true));
  e.currency.onchange=()=>pickLocale(e.locale,e.currency.value);
  const finish=async nick=>{await savePrefs({language:e.language.value,theme:e.theme.value,currency:e.currency.value,locale:e.locale.value,setup_done:'1'});await api('/api/profile',{method:'POST',body:JSON.stringify({nickname:nick})})};
  f.onsubmit=async ev=>{ev.preventDefault();try{await finish(e.nickname.value);await refresh();goto('overview')}catch(err){notify(err.message,true)}};
  document.querySelector('#setupRestore').onchange=async ev=>{const file=ev.target.files[0];ev.target.value='';try{if(await restoreBackup(file)){await savePrefs({setup_done:'1'});goto('overview')}}catch(err){notify(err.message,true)}};
  const demo=document.querySelector('#demoStart');
  demo.onclick=async()=>{demo.disabled=true;demo.textContent='Preparing demo…';try{
    const response=await fetch('samples/quillpenny_demo.csv');if(!response.ok)throw Error('Demo CSV file is missing.');
    const rows=shiftDemoDates(parseCsvText(await response.text()).slice(1).map(r=>({date:r[0],description:r[1],amount:r[2],type:r[3],category:r[4],notes:DEMO_NOTE})));
    await finish(e.nickname.value.trim()||'Explorer');
    await api('/api/import/batch',{method:'POST',body:JSON.stringify({transactions:rows})});
    await refresh();goto('overview');notify('Demo ready: '+rows.length+' fictional transactions imported.');
  }catch(err){demo.disabled=false;demo.textContent='Explore with sample data';notify('Demo setup: '+err.message,true);await refresh();if(profile)goto('overview')}};
}

/* ---------------------------------------------------------------- dialogs */
let modalReturn=null;
function openModal(html){
  modalReturn=document.activeElement;document.querySelector('#modalContent').innerHTML=html;modal.classList.remove('hidden');
  const h=document.querySelector('#modalContent h2');if(h){h.id='modalTitle';document.querySelector('.dialog').setAttribute('aria-labelledby','modalTitle')}
  document.querySelector('.app').inert=true;
  const first=document.querySelector('#modalContent input,#modalContent select,#modalContent textarea,#modalContent button');if(first)first.focus();
}
function closeModal(){modal.classList.add('hidden');document.querySelector('.app').inert=false;if(modalReturn&&modalReturn.isConnected)modalReturn.focus();modalReturn=null}
document.addEventListener('keydown',e=>{
  if(modal.classList.contains('hidden'))return;
  if(e.key==='Escape'){closeModal();return}
  if(e.key!=='Tab')return;
  const items=[...modal.querySelectorAll('button,input,select,textarea,a[href]')].filter(x=>!x.disabled&&x.offsetParent);if(!items.length)return;
  const first=items[0],last=items[items.length-1];
  if(e.shiftKey&&document.activeElement===first){e.preventDefault();last.focus()}else if(!e.shiftKey&&document.activeElement===last){e.preventDefault();first.focus()}
});
