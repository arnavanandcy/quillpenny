'use strict';
/* Money formatting from the saved currency and locale. Amounts arrive as integer minor units (1/100). */
var prefs={currency:'INR',locale:'en-IN',language:'en',theme:'dark',date_order:'auto',setup_done:'0'};
var moneyCache=null;
/* Western digits and the Gregorian calendar everywhere, so amounts and dates can be read back and compared. */
function fullLocale(l){return String(l)+(String(l).includes('-u-')?'':'-u-ca-gregory-nu-latn')}
/* Currencies without decimal places (JPY, KRW...) are shown as whole numbers unless an amount really has a fraction. */
function wholeCurrency(){try{return new Intl.NumberFormat('en',{style:'currency',currency:prefs.currency}).resolvedOptions().maximumFractionDigits===0}catch(e){return false}}
function moneyFormatter(){
  const key=prefs.locale+'|'+prefs.currency;
  if(!moneyCache||moneyCache.key!==key){
    let f;
    try{f=new Intl.NumberFormat(fullLocale(prefs.locale),{style:'currency',currency:prefs.currency,currencyDisplay:'narrowSymbol',minimumFractionDigits:wholeCurrency()?0:2,maximumFractionDigits:2})}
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
  if(m.symbol)s=s.split(m.symbol).join(''); /* some symbols contain a dot: B/. */
  if(m.group)s=s.split(m.group).join('');
  if(m.decimal&&m.decimal!=='.')s=s.split(m.decimal).join('.');
  return Number(s.replace(/[^0-9.]/g,''));
}
/* Large figures shrink to fit their card: the style carries the number of characters (see .value in style.css). */
function big(text){return 'style="--n:'+String(text).length+'"'}
function fmtNumber(n){return moneyFormatter().format(wholeCurrency()?Math.round(n):n)}
if(typeof module!=='undefined')module.exports={fullLocale,fmt,moneyParts,moneyToNumber,fmtNumber,setPrefs:o=>{Object.assign(prefs,o)}};
