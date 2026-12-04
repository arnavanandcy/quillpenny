'use strict';
/* Money formatting from the saved currency and locale. Amounts arrive as integer minor units (1/100). */
var prefs={currency:'INR',locale:'en-IN',language:'en',theme:'dark',date_order:'auto',setup_done:'0'};
var moneyCache=null;
function moneyFormatter(){
  const key=prefs.locale+'|'+prefs.currency;
  if(!moneyCache||moneyCache.key!==key){
    let f;
    try{f=new Intl.NumberFormat(prefs.locale,{style:'currency',currency:prefs.currency,currencyDisplay:'narrowSymbol',minimumFractionDigits:2,maximumFractionDigits:2})}
    catch(e){f=new Intl.NumberFormat('en-IN',{style:'currency',currency:'INR',minimumFractionDigits:2,maximumFractionDigits:2})}
    moneyCache={key:key,f:f};
  }
  return moneyCache.f;
}
function fmt(n){return moneyFormatter().format(Math.abs(Number(n)||0)/100)}
/* Symbol and separators for the active format, used to read a formatted amount back (number animation). */
function moneyParts(){
  const p=moneyFormatter().formatToParts(-1234567.5),pick=t=>(p.find(x=>x.type===t)||{}).value||'';
  return {symbol:pick('currency'),group:pick('group'),decimal:pick('decimal')};
}
function moneyToNumber(text){
  const m=moneyParts();let s=String(text);
  if(m.group)s=s.split(m.group).join('');
  if(m.decimal&&m.decimal!=='.')s=s.split(m.decimal).join('.');
  return Number(s.replace(/[^0-9.]/g,''));
}
function fmtNumber(n){return moneyFormatter().format(n)}
if(typeof module!=='undefined')module.exports={fmt,moneyParts,moneyToNumber,fmtNumber,setPrefs:o=>{Object.assign(prefs,o)}};
