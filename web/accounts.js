'use strict';
/* The Accounts page, and the account choice used by the import, transaction, ledger and question forms. */
let accounts={accounts:[],total:0};
const signed=v=>(Number(v)<0?'\u2212':'')+fmt(v);
const pctText=bp=>new Intl.NumberFormat(fullLocale(prefs.locale),{maximumFractionDigits:2}).format(bp/100)+'%';
function accountOptions(current,none='No account'){return `<option value="0">${none}</option>`+accounts.accounts.map(a=>`<option value="${a.id}" ${Number(current)===a.id?'selected':''} translate="no">${esc(a.name)}</option>`).join('')}
/* Nothing to choose until the first account exists, so the forms stay as short as before. */
function accountField(id,label,current,none,cls=''){return accounts.accounts.length?`<label class="field ${cls}">${label}<select id="${id}" name="account_id">${accountOptions(current,none)}</select></label>`:''}
function accountsPage(){
  const a=accounts,list=a.accounts;
  const card=x=>`<div class="card account-card"><div class="eyebrow" translate="no">${esc(x.bank||'—')}</div><h3 class="panel-title" translate="no">${esc(x.name)}</h3><div class="value ${x.balance<0?'negative':''}" ${big(signed(x.balance))}>${signed(x.balance)}</div>
<p class="hint">${x.balance_date?`<span>Balance on ${esc(fmtDate(x.balance_date))}</span>`:'<span>No balance date</span>'}</p>
<dl class="facts-list"><dt>Transactions</dt><dd>${x.transactions}</dd>${x.min_balance?`<dt>Minimum balance</dt><dd>${fmt(x.min_balance)}</dd>`:''}${x.rate_bp?`<dt>Interest rate</dt><dd>${pctText(x.rate_bp)}</dd><dt>Interest in a year</dt><dd>${fmt(x.interest)}</dd>`:''}${x.fee?`<dt>Fees in a year</dt><dd>${fmt(x.fee)}</dd>`:''}</dl>
${x.below_min?'<p class="hint budget-alert">Below the minimum balance. The bank may charge a fee.</p>':''}
<div class="actions"><button class="btn secondary acctEdit" data-id="${x.id}" aria-label="${esc(tr('Edit {0}',x.name))}">Edit</button><button class="btn secondary acctView" data-id="${x.id}" aria-label="${esc(tr('Transactions of {0}',x.name))}">Transactions</button></div></div>`;
  const best=list.find(x=>x.rate_bp===a.best_rate_bp),costly=list.filter(x=>x.locked_cost>0).sort((x,y)=>y.locked_cost-x.locked_cost);
  const advice=costly.length?`<div class="panel"><p>${costly.map(x=>`<span translate="no">${tr('{0} must keep {1}. At the {2} of your best account, that money would earn {3} more in a year.',`<b translate="no">${esc(x.name)}</b>`,fmt(x.min_balance),pctText(a.best_rate_bp),fmt(x.locked_cost))}</span>`).join('</p><p>')}</p><p class="hint">Before you change anything, check fees, automatic payments, your salary account and the bank's own terms. This is a calculation from the numbers you entered, not financial advice.</p></div>`:'';
  main.innerHTML=`<div class="screen">${head('06','Accounts','Know where it sits.','Balances come from your statements or from you. The app never estimates them.')}<div class="actions"><button class="btn" id="acctAdd">+ Add account</button></div>
${list.length?section('total','01','All accounts',`<div class="grid"><div class="card"><div class="label">Total balance</div><div class="value" ${big(signed(a.total))}>${signed(a.total)}</div></div><div class="card"><div class="label">Interest in a year</div><div class="value positive" ${big(fmt(a.interest))}>${fmt(a.interest)}</div></div><div class="card"><div class="label">Fees in a year</div><div class="value ${a.fees?'negative':''}" ${big(fmt(a.fees))}>${fmt(a.fees)}</div></div></div>`)+section('accounts','02','Accounts',`<div class="grid">${list.map(card).join('')}</div>`)+(advice?section('locked','03','Money held by minimum balances',advice):''):section('accounts','01','Accounts',empty('▤','No accounts yet','Add your bank accounts, then choose one when you import a statement. Its closing balance is taken over.'))}</div>`;
  document.querySelector('#acctAdd').onclick=()=>accountModal();
  document.querySelectorAll('.acctEdit').forEach(b=>b.onclick=()=>accountModal(list.find(x=>x.id===+b.dataset.id)));
  document.querySelectorAll('.acctView').forEach(b=>b.onclick=()=>{ledgerAccount=+b.dataset.id;ledgerPage=0;goto('ledger')});
}
function accountModal(x=null){
  const m=v=>x?(v/100).toFixed(2):'';
  openModal(`<div class="eyebrow">${x?'EDIT':'NEW'} / ACCOUNT</div><h2>${x?'Edit account':'Add account'}</h2><form id="acctform"><div class="formgrid">
<label class="field">Account name<input name="name" required maxlength="80" value="${esc(x?.name||'')}" autocomplete="off"></label><label class="field">Bank (optional)<input name="bank" maxlength="80" value="${esc(x?.bank||'')}" autocomplete="off"></label>
<label class="field">Balance (${esc(prefs.currency)})<input name="balance" inputmode="decimal" value="${m(x?.balance)}" placeholder="0.00"></label><label class="field">Balance date<input name="balance_date" type="date" value="${esc(x?.balance_date||today())}"></label>
<label class="field">Minimum balance (${esc(prefs.currency)})<input name="min_balance" inputmode="decimal" value="${m(x?.min_balance)}" placeholder="0.00"></label><label class="field">Interest rate (% a year)<input name="rate" inputmode="decimal" value="${x?(x.rate_bp/100).toFixed(2):''}" placeholder="0.00"></label>
<label class="field">Fees in a year (${esc(prefs.currency)})<input name="fee" inputmode="decimal" value="${m(x?.fee)}" placeholder="0.00"></label></div>
<p class="hint">Do not enter account numbers. A name you recognise is enough.</p><div class="form-actions"><button class="btn">Save account</button><button class="btn secondary" type="button" id="cancel">Cancel</button>${x?'<button class="btn danger" type="button" id="acctDelete">Delete account</button>':''}</div><p class="hint" id="formError" role="alert"></p></form>`);
  const f=document.querySelector('#acctform'),done=async text=>{closeModal();await refresh();accountsPage();installSectionMotion();updateRuler();notify(text)};
  document.querySelector('#cancel').onclick=closeModal;
  f.onsubmit=async e=>{e.preventDefault();try{await api('/api/accounts',{method:'POST',body:JSON.stringify({...Object.fromEntries(new FormData(f)),...(x?{id:x.id}:{})})});await done('Account saved.')}catch(err){document.querySelector('#formError').textContent=err.message}};
  const d=document.querySelector('#acctDelete');if(d)d.onclick=async()=>{if(!confirm(tr('Delete the account "{0}"? Its transactions stay in the ledger.',x.name)))return;try{await api('/api/accounts/'+x.id,{method:'DELETE'});await done('Account deleted.')}catch(err){notify(err.message,true)}};
}
