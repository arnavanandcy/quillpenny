'use strict';
/* Interface language.
   The English text in the source is the key; web/lang/<code>.json maps it to another language. {0}, {1}… stand for
   changing parts ("Page {0} of {1}"). The page is translated as it is drawn, so the rest of the code stays in plain English.
   Anything inside translate="no" (names, descriptions and notes from the ledger) is left alone.
   See docs/TRANSLATING.md. */
const I18N_LANGS={en:'English',hi:'हिन्दी',es:'Español',fr:'Français',de:'Deutsch',pt:'Português',ar:'العربية',zh:'简体中文'};
const I18N_ATTRS=['placeholder','aria-label','title'];
let i18nDict=null,i18nPatterns=[],i18nLang='en';
const i18nMade=new Set();
const i18nSeen=new WeakMap(); // node -> {key: {src,out}}
function i18nFill(tpl,args){return tpl.replace(/\{(\d)\}/g,(m,n)=>args[n]===undefined?m:args[n])}
function i18nLookup(text){
  if(!i18nDict||!text)return null;
  const hit=i18nDict[text];if(hit)return hit;
  for(const p of i18nPatterns){
    if(!text.startsWith(p.start))continue;
    const m=p.re.exec(text);
    if(m)return i18nFill(p.out,p.order.reduce((a,n,i)=>{a[n]=i18nLookup(m[i+1])||m[i+1];return a},[]));
  }
  return null;
}
/* tr('Page {0} of {1}',2,9) for text that never reaches the page as a node (confirm boxes, the tab title). */
function tr(text,...args){
  const t=i18nDict&&(i18nDict[text]||(args.length?null:i18nLookup(text))),out=args.length?i18nFill(t||text,args):(t||text);
  if(window.i18nMissing&&i18nDict&&/[A-Za-z]/.test(text)){if(t)i18nMade.add(out.replace(/<[^>]*>/g,''));else window.i18nMissing.add(text)} // tests only
  return out;
}
function i18nPiece(src){
  const m=/^(\s*)([\s\S]*?)(\s*)$/.exec(src),core=m[2].replace(/\s+/g,' ');
  if(!/[A-Za-z]/.test(core))return src;
  const out=i18nLookup(core);
  if(out===null&&i18nDict&&window.i18nMissing&&!i18nMade.has(core))window.i18nMissing.add(core);
  return out===null?src:m[1]+out+m[3];
}
function i18nApply(node,key,get,set){
  let rec=i18nSeen.get(node);if(!rec){rec={};i18nSeen.set(node,rec)}
  const now=get();if(now===null)return;
  const known=rec[key],src=known&&known.out===now?known.src:now,out=i18nDict?i18nPiece(src):src;
  rec[key]={src,out};if(out!==now)set(out);
}
function i18nWalk(node){
  if(node.nodeType===3){
    const p=node.parentElement;
    if(p&&!['SCRIPT','STYLE','TEXTAREA'].includes(p.tagName)&&!p.closest('[translate="no"]'))i18nApply(node,'t',()=>node.data,v=>{node.data=v});
    return;
  }
  if(node.nodeType!==1||node.closest('[translate="no"]'))return;
  for(const a of I18N_ATTRS)if(node.hasAttribute(a))i18nApply(node,a,()=>node.getAttribute(a),v=>node.setAttribute(a,v));
  for(const c of node.childNodes)i18nWalk(c);
}
const i18nObserver=new MutationObserver(list=>{
  if(!i18nDict)return;
  for(const m of list){if(m.type==='childList')m.addedNodes.forEach(i18nWalk);else i18nWalk(m.target)}
});
async function setLanguage(code){
  if(!I18N_LANGS[code])code='en';
  if(code===i18nLang)return;
  let dict=null;
  if(code!=='en'){const r=await fetch('lang/'+code+'.json');if(!r.ok)throw Error('Language file not found.');dict=await r.json()}
  i18nLang=code;i18nDict=dict;i18nPatterns=[];
  for(const [k,v] of Object.entries(dict||{})){
    if(!/\{\d\}/.test(k))continue;
    const order=[],re=k.split(/\{(\d)\}/).map((s,i)=>i%2?(order.push(+s),'([\\s\\S]+?)'):s.replace(/[.*+?^${}()|[\]\\]/g,'\\$&')).join('');
    i18nPatterns.push({re:new RegExp('^'+re+'$'),order,out:v,start:k.split('{')[0],weight:k.replace(/\{\d\}/g,'').length});
  }
  i18nPatterns.sort((a,b)=>b.weight-a.weight); // the most specific sentence wins
  document.documentElement.lang=code;document.documentElement.dir=code==='ar'?'rtl':'ltr';
  i18nWalk(document.body);
}
if(typeof document!=='undefined')i18nObserver.observe(document.body,{childList:true,subtree:true,characterData:true,attributes:true,attributeFilter:I18N_ATTRS});
