/* Quillpenny V7.9 - universal statement import UI.
   The browser only starts a backend job and polls its status. Page navigation, re-renders and
   reloads never cancel or restart an import: state lives in the C backend / SQLite. */
'use strict';
const PROVIDER_LABEL = {google_pay: 'Google Pay', famx: 'FamX', generic: 'Other statement'};
const provLabel = p => PROVIDER_LABEL[p] || (p ? String(p) : 'Statement');
let jobState = {jobs: [], pending: 0, active: 0}, jobTimer = null;

const fmtElapsed = s => s >= 60 ? Math.floor(s / 60) + 'm ' + String(s % 60).padStart(2, '0') + 's' : s + 's';

/* ------------------------------------------------------------------ polling */
async function pollJobs() {
  clearTimeout(jobTimer); jobTimer = null;
  try {
    const before = new Map(jobState.jobs.map(j => [j.id, j.active]));
    const data = await api('/api/job/list');
    jobState = data;
    renderJobCard(); updateImportBanner(); updateJobNotice();
    const finished = data.jobs.filter(j => !j.active && before.get(j.id) === true);
    if (finished.length) await jobsFinished(finished);
  } catch (e) { /* backend momentarily busy: the next poll will retry */ }
  if (jobState.active > 0) jobTimer = setTimeout(pollJobs, 1000);
}
async function jobsFinished(finished) {
  const latest = finished.sort((a, b) => b.id - a.id)[0];
  try { await synchronizeWorkspace({quiet: true}); } catch (e) { /* ignore */ }
  renderJobCard(); updateImportBanner();
  if (latest.state === 'completed' && latest.result) {
    const r = latest.result;
    notify(`Import finished: ${r.imported} saved, ${r.pending} held for review, ${r.duplicates} already present.`);
    if (page === 'import' && r.pending > 0 && !gpayView.open) { gpayLastBatch = latest.batch_id; gpayView.page = 0; showGpayExceptions().catch(() => {}); }
    else if (page === 'import' && gpayView.open) showGpayExceptions().catch(() => {});
  } else if (latest.state === 'failed') notify('Import failed: ' + latest.message, true);
  else if (latest.state === 'cancelled') notify('Import cancelled. Nothing was saved.');
}

/* ----------------------------------------------------------------- job card */
function jobStats(j) {
  const parts = [];
  if (j.pages_total) parts.push(`${j.pages_done}/${j.pages_total} pages`);
  if (j.candidates) parts.push(`${j.candidates} candidate rows`);
  if (j.ai_total) parts.push(`AI ${j.ai_done}/${j.ai_total}`);
  if (j.elapsed || j.active) parts.push(fmtElapsed(j.elapsed || 0));
  return parts.join(' · ');
}
function reconBadge(r) {
  const cls = r === 'reconciled' ? 'ok' : r === 'mismatch' ? 'bad' : 'warn';
  const label = r === 'reconciled' ? 'Reconciled' : r === 'mismatch' ? 'Totals mismatch' : 'Not verifiable';
  return `<span class="chip chip-${cls}">${label}</span>`;
}
function renderJobCard() {
  const el = document.querySelector('#jobCard'); if (!el) return;
  const j = jobState.jobs[0];
  if (!j) { el.innerHTML = ''; return; }
  const aiPhase = (j.phase || '').startsWith('ai_') && j.ai_total > 0;
  let body = '';
  if (j.active) {
    body += `<h2>${esc(j.message || 'Working…')}</h2><p class="hint">${esc(jobStats(j))}</p>`;
    body += aiPhase ? `<progress class="job-progress" value="${j.ai_done}" max="${j.ai_total}"></progress>` : '<div class="job-bar" aria-hidden="true"><i></i></div>';
    body += `<p class="hint">You can switch pages or close this tab; the import continues in the C backend. Verified rows are saved before any AI step.</p>`;
    body += `<div class="actions"><button class="btn secondary" data-job="cancel" ${j.cancel_requested ? 'disabled' : ''}>${j.cancel_requested ? 'Cancelling…' : 'Cancel import'}</button></div>`;
  } else if (j.state === 'completed' && j.result) {
    const r = j.result;
    body += `<h2>Import complete</h2><p class="hint">${esc(provLabel(r.provider))} · ${esc(r.route)} · ${esc(jobStats(j))}</p>`;
    body += `<div class="job-grid"><div><b>${r.detected}</b><span>detected</span></div><div><b>${r.imported}</b><span>saved to ledger</span></div><div><b>${r.pending}</b><span>held for review</span></div><div><b>${r.duplicates}</b><span>already present</span></div><div><b>${r.invalid}</b><span>invalid</span></div></div>`;
    body += `<p>${reconBadge(r.recon)} <span class="hint">${esc(r.recon_notes || '')}</span></p>`;
    if (r.ai_categorized) body += `<p class="hint">The AI suggested a category for ${r.ai_categorized} held record(s). Types and amounts were never changed by AI.</p>`;
    body += `<div class="actions">${r.pending > 0 ? `<button class="btn" data-job="review" data-batch="${j.batch_id}">Review ${r.pending} pending</button>` : ''}<button class="btn secondary" data-job="history">Import history</button><button class="btn secondary" data-job="discard">Dismiss</button></div>`;
  } else if (j.state === 'failed' || j.state === 'cancelled') {
    body += `<h2>${j.state === 'failed' ? 'Import failed' : 'Import cancelled'}</h2><p class="hint">${esc(j.message)}</p>`;
    if (j.error_code) body += `<p class="hint">Reason code: <code>${esc(j.error_code)}</code>. Nothing was saved to your ledger.</p>`;
    body += `<div class="actions"><button class="btn" data-job="retry">Retry</button><button class="btn secondary" data-job="discard">Discard</button></div>`;
  } else body += `<h2>${esc(j.message)}</h2>`;
  if (j.warnings) body += `<ul class="job-warn">${j.warnings.split('\n').map(w => `<li>${esc(w)}</li>`).join('')}</ul>`;
  const others = jobState.jobs.filter(x => x.active && x.id !== j.id).length;
  if (others) body += `<p class="hint">${others} more import(s) waiting in the queue.</p>`;
  el.innerHTML = `<div class="panel jobcard job-${esc(j.state)}"><div class="eyebrow">IMPORT JOB ${j.id} · ${esc(j.filename)}</div>${body}</div>`;
  el.onclick = async e => {
    const b = e.target.closest('[data-job]'); if (!b) return;
    const action = b.dataset.job;
    try {
      if (action === 'review') { gpayLastBatch = +b.dataset.batch; gpayView.page = 0; await showGpayExceptions(); return; }
      if (action === 'history') { await showImportHistory(); return; }
      await api('/api/job/' + action, {method: 'POST', body: JSON.stringify({job_id: j.id})});
      await pollJobs();
    } catch (err) { notify(err.message, true); }
  };
}
function updateJobNotice() {
  const n = document.querySelector('#notice'); if (!n) return;
  const j = jobState.jobs.find(x => x.active);
  if (j) { n.textContent = 'IMPORT · ' + (j.phase || 'working').toUpperCase() + (j.candidates ? ' · ' + j.candidates + ' ROWS' : ''); n.dataset.job = '1'; }
  else if (n.dataset.job) { n.textContent = 'READY'; delete n.dataset.job; }
}
/* Never let an unfinished import masquerade as an empty ledger. */
function updateImportBanner() {
  const old = document.querySelector('#importBanner');
  const screen = main.querySelector('.screen');
  const want = screen && (page === 'overview' || page === 'ledger');
  let html = '';
  if (want && jobState.active > 0) {
    const j = jobState.jobs.find(x => x.active);
    html = `<b>Statement import in progress.</b> ${esc(j ? j.message : '')} Totals below update when it finishes.`;
  } else if (want && jobState.pending > 0) {
    html = `<b>${jobState.pending} imported transaction(s) are waiting for review</b> and are not part of these totals yet. <button class="btn secondary" id="bannerReview">Review now</button>`;
  }
  if (!html) { if (old) old.remove(); return; }
  if (old) { if (old.innerHTML !== html) old.innerHTML = html; }
  else { const d = document.createElement('div'); d.id = 'importBanner'; d.className = 'import-banner'; d.innerHTML = html; screen.prepend(d); }
  const br = document.querySelector('#bannerReview');
  if (br) br.onclick = () => { gpayLastBatch = 0; gpayView.page = 0; gpayView.open = true; goto('import'); };
}

/* --------------------------------------------------------- start an import */
async function startImportJob(body, label) {
  const r = await api('/api/job/start', {method: 'POST', body: JSON.stringify(body)});
  if (label) label.textContent = `Import job ${r.job_id} started. You can leave this page; progress is kept.`;
  await pollJobs();
  return r;
}
async function processDocument() {
  const file = document.querySelector('#csvfile')?.files[0];
  if (!file) { notify('Choose a statement first.', true); return; }
  if (/\.csv$/i.test(file.name)) return parseCSV();
  if (!/\.(txt|pdf)$/i.test(file.name)) { notify('Unsupported file type.', true); return; }
  const label = document.querySelector('#importAIStatus'), button = document.querySelector('#parsecsv');
  button.disabled = true;
  try {
    const use_ai = document.querySelector('#useAi')?.checked !== false;
    label.textContent = 'Uploading to the local C engine…';
    if (/\.txt$/i.test(file.name)) {
      if (file.size > 500000) throw Error('TXT file exceeds 500 KB.');
      await startImportJob({filename: file.name, file_type: 'txt', text: await file.text(), use_ai}, label);
    } else {
      if (file.size > 7e6) throw Error('PDF file exceeds 7 MB.');
      const bytes = new Uint8Array(await file.arrayBuffer()); let binary = '';
      for (let o = 0; o < bytes.length; o += 8192) binary += String.fromCharCode(...bytes.subarray(o, o + 8192));
      await startImportJob({filename: file.name, file_type: 'pdf', base64: btoa(binary), use_ai}, label);
    }
  } catch (e) { label.textContent = 'Unable to start the import: ' + e.message; notify(e.message, true); }
  finally { button.disabled = false; }
}
/* CSV files the strict previewer cannot read are laid out as aligned text and sent to the universal parser. */
function csvToLayoutText(rows) {
  const head = rows[0].map(h => String(h).trim()), width = [], numeric = [];
  rows.forEach(r => r.forEach((c, i) => { width[i] = Math.min(60, Math.max(width[i] || 0, String(c).trim().length + 3)); }));
  head.forEach((h, i) => { numeric[i] = /amount|debit|credit|withdraw|deposit|balance|\bdr\b|\bcr\b/i.test(h); });
  return rows.map((r, ri) => r.map((c, i) => {
    c = String(c).trim().slice(0, 58);
    if (ri > 0 && numeric[i] && /^[\d,]+$/.test(c)) c += '.00';
    return numeric[i] ? c.padStart(width[i]) : c.padEnd(width[i]);
  }).join(' ')).join('\n');
}
async function csvFallback(file) {
  const label = document.querySelector('#importAIStatus');
  try {
    const rows = parseCsvText(await file.text());
    if (rows.length < 2) throw Error('The CSV has no data rows.');
    if (rows.length > 6000) throw Error('The CSV has more than 6,000 rows; split it by date range.');
    label.textContent = 'This CSV layout is not the simple preview format; the universal statement importer will read it instead.';
    await startImportJob({filename: file.name, file_type: 'txt', text: csvToLayoutText(rows), use_ai: document.querySelector('#useAi')?.checked !== false}, label);
  } catch (e) { notify(e.message, true); }
}

/* ------------------------------------------------------------ import history */
async function showImportHistory() {
  const area = document.querySelector('#previewArea'); if (!area) return;
  gpayView.open = false;
  const data = await api('/api/import/batches');
  const rows = data.batches;
  area.innerHTML = `<div class="panel"><div class="eyebrow">STATEMENT IMPORT / HISTORY</div><h2>Import history</h2><p class="hint">Every import batch with its source, reconciliation result and counts. Undo removes the batch's ledger records unless one of them was edited.</p><div class="actions"><button class="btn secondary" id="histReview">Review pending transactions</button></div></div>` +
    (rows.length ? `<div class="tablewrap"><table><thead><tr><th>Batch</th><th>Source</th><th>Counts</th><th>Reconciliation</th><th></th></tr></thead><tbody>${rows.map(b => `<tr data-batch="${b.id}"><td>#${b.id}<div class="hint">${esc(b.created)}</div></td><td>${esc(provLabel(b.provider))}<div class="hint">${esc(b.filename || '')}</div></td><td>${b.detected || b.imported + b.pending} detected · ${b.imported} auto-saved · ${b.approved} approved · ${b.pending} pending · ${b.rejected} rejected · ${b.duplicates} duplicates</td><td>${b.recon ? reconBadge(b.recon) : ''}<div class="hint">${esc(b.recon_notes || '')}</div></td><td><button class="btn secondary histOpen">Review</button> <button class="btn secondary histUndo">Undo batch</button></td></tr>`).join('')}</tbody></table></div>` : empty('⇧', 'No imports yet', 'Imported statements will be listed here.'));
  area.querySelector('#histReview').onclick = () => { gpayLastBatch = 0; gpayView.page = 0; showGpayExceptions().catch(e => notify(e.message, true)); };
  area.onclick = async e => {
    const tr = e.target.closest('tr[data-batch]'), id = tr && +tr.dataset.batch; if (!id) return;
    if (e.target.classList.contains('histOpen')) { gpayLastBatch = id; gpayView.page = 0; showGpayExceptions().catch(err => notify(err.message, true)); }
    if (e.target.classList.contains('histUndo')) {
      if (!confirm('Undo import batch ' + id + '? Its saved records and pending rows are removed. Edited records are protected.')) return;
      try { await api('/api/import/undo', {method: 'POST', body: JSON.stringify({batch_id: id})}); await synchronizeWorkspace({quiet: true}); await showImportHistory(); notify('Batch undone.'); } catch (err) { notify(err.message, true); }
    }
  };
}

/* ------------------------------------------------------------- review queue */
async function showGpayExceptions(result) {
  // V7.9.5: remember Type/Category choices made on rows that are still pending, so approving one row does not reset the others.
  gpayView.drafts = gpayView.drafts || {};
  document.querySelectorAll('tr[data-gpay]').forEach(tr => { const t = tr.querySelector('.gpayType'), c = tr.querySelector('.gpayCategory'); if (t && c) gpayView.drafts[tr.dataset.gpay] = {type: t.value, category: c.value}; });
  const area = document.querySelector('#previewArea'); if (!area) return;
  if (result) { gpayLastBatch = result.batch_id; gpayView.page = 0; }
  gpayView.open = true; const seq = ++gpayView.seq;
  const request = {batch_id: gpayLastBatch, offset: gpayView.page * gpayView.limit, limit: gpayView.limit, search: gpayView.search, direction: gpayView.direction, confidence: gpayView.confidence || ''};
  const [data, batchData] = await Promise.all([api('/api/import/page', {method: 'POST', body: JSON.stringify(request)}), api('/api/import/batches')]);
  if (seq !== gpayView.seq || !document.querySelector('#previewArea')) return;
  const items = data.items, batches = batchData.batches, total = data.total;
  const pages = Math.max(1, Math.ceil(total / gpayView.limit));
  if (gpayView.page >= pages) { gpayView.page = pages - 1; return showGpayExceptions(); }
  const totalAll = batches.reduce((n, b) => n + b.pending, 0), scroll = main.scrollTop;
  const sel = (v, cur) => v === cur ? 'selected' : '';
  area.innerHTML = `<div class="panel"><div class="eyebrow">STATEMENT IMPORT / REVIEW</div><h2>Pending transaction review</h2><p class="hint">Provider-neutral review queue. Only ${gpayView.limit} records are loaded at a time. Unspecified entries keep the original amount and stay out of income and expense totals until reclassified.</p>
<div class="actions"><select id="gpayBatchSelect" aria-label="Select batch"><option value="0">All pending batches</option>${batches.map(b => `<option value="${b.id}" ${b.id === gpayLastBatch ? 'selected' : ''}>Batch ${b.id} · ${esc(provLabel(b.provider))} · ${esc(b.filename || b.created)} · ${b.pending} pending</option>`).join('')}</select><button class="btn secondary" id="gpayUndo">Undo selected batch</button><button class="btn secondary" id="gpayReload">Refresh</button><button class="btn secondary" id="gpayBatchAI">Classify visible with AI</button><button class="btn secondary" id="gpayHistory">Import history</button></div>
<div class="actions"><input id="gpaySearch" aria-label="Search pending records" placeholder="Search description, date or reference" value="${esc(gpayView.search)}"><select id="gpayDirection"><option value="">Both directions</option><option value="incoming" ${sel('incoming', gpayView.direction)}>Incoming</option><option value="outgoing" ${sel('outgoing', gpayView.direction)}>Outgoing</option></select><select id="gpayConfidence"><option value="">Any confidence</option>${['high', 'medium', 'low'].map(v => `<option value="${v}" ${sel(v, gpayView.confidence)}>${v} confidence</option>`).join('')}</select><select id="gpayPageSize"><option value="25">25 per page</option><option value="50" ${gpayView.limit === 50 ? 'selected' : ''}>50 per page</option><option value="100" ${gpayView.limit === 100 ? 'selected' : ''}>100 per page</option></select></div>
<p class="hint" id="gpayStatus">${total} matching pending · ${totalAll} pending across batches · ${gpayView.selected.size} selected</p></div>
${items.length ? `<div class="tablewrap"><table class="reviewtable"><thead><tr><th><input id="gpaySelectPage" type="checkbox" aria-label="Select visible"></th><th>Source</th><th>Transaction</th><th>Amount</th><th>Type</th><th>Category</th><th>Review</th></tr></thead><tbody>${items.map(x => `<tr data-gpay="${x.id}"><td><input type="checkbox" class="gpaySelect" ${gpayView.selected.has(x.id) ? 'checked' : ''}></td><td>${esc(provLabel(x.provider))}<div class="hint">page ${x.page}</div></td><td>${esc(x.date)} · ${esc(x.description)}<div class="hint"><span class="chip chip-${x.direction === 'incoming' ? 'ok' : 'neutral'}">${x.direction === 'incoming' ? '↓ incoming' : '↑ outgoing'}</span> <span class="chip chip-${x.confidence === 'high' ? 'ok' : x.confidence === 'low' ? 'bad' : 'warn'}">${esc(x.confidence || 'n/a')}</span>${x.ai ? ' <span class="chip chip-neutral">AI category</span>' : ''} ${esc(x.reason)}${x.ref ? ' · ref ' + esc(x.ref) : ''}</div></td><td>${fmt(x.amount_minor)}</td><td><select class="gpayType"><option value="unspecified">Unspecified</option>${['expense', 'income', 'transfer', 'refund'].map(v => `<option value="${v}" ${x.kind === v ? 'selected' : ''}>${v}</option>`).join('')}</select></td><td><select class="gpayCategory">${categories.map(v => `<option ${v === x.category ? 'selected' : ''}>${esc(v)}</option>`).join('')}</select></td><td><button class="btn secondary gpaySuggest">Ask AI</button> <button class="btn gpayApprove">Approve</button> <button class="btn secondary gpayReject">Reject</button></td></tr>`).join('')}</tbody></table></div>` : empty('✓', 'Nothing pending', 'Every record in this view has been approved or rejected.')}
<div class="panel"><div class="actions"><button class="btn secondary" id="gpayPrev" ${gpayView.page === 0 ? 'disabled' : ''}>Previous</button><span class="hint">Page ${gpayView.page + 1} of ${pages}</span><button class="btn secondary" id="gpayNext" ${gpayView.page >= pages - 1 ? 'disabled' : ''}>Next</button></div>
<div class="actions"><select id="gpayPolicy" aria-label="Unknown type policy"><option value="unspecified" ${gpayView.policy === 'unspecified' ? 'selected' : ''}>Unknown types become Unspecified (kept out of totals)</option><option value="by_direction" ${gpayView.policy !== 'unspecified' ? 'selected' : ''}>Unknown types by direction: outgoing = expense, incoming = income</option></select></div>
<div class="actions"><button class="btn secondary" id="gpayApproveSelected">Approve selected (${gpayView.selected.size})</button><button class="btn secondary" id="gpayRejectSelected">Reject selected</button><button class="btn" id="gpayApproveAll">Approve All in Batch</button></div>
<p class="hint">Bulk approval keeps verified types. The chosen policy decides the rest. Everything can be undone per batch unless a linked record was edited.</p></div>`;
  main.scrollTop = scroll;
  const redo = () => showGpayExceptions().catch(e => notify(e.message, true));
  const update = () => { area.querySelector('#gpayStatus').textContent = `${total} matching pending · ${totalAll} pending across batches · ${gpayView.selected.size} selected`; area.querySelector('#gpayApproveSelected').textContent = `Approve selected (${gpayView.selected.size})`; };
  area.querySelector('#gpayBatchSelect').onchange = e => { gpayLastBatch = +e.target.value; gpayView.page = 0; gpayView.selected.clear(); redo(); };
  area.querySelector('#gpayReload').onclick = redo;
  area.querySelector('#gpayHistory').onclick = () => showImportHistory().catch(e => notify(e.message, true));
  area.querySelector('#gpayDirection').onchange = e => { gpayView.direction = e.target.value; gpayView.page = 0; gpayView.selected.clear(); redo(); };
  area.querySelector('#gpayConfidence').onchange = e => { gpayView.confidence = e.target.value; gpayView.page = 0; gpayView.selected.clear(); redo(); };
  area.querySelector('#gpayPageSize').onchange = e => { gpayView.limit = +e.target.value; gpayView.page = 0; redo(); };
  area.querySelectorAll('tr[data-gpay]').forEach(tr => { const d = gpayView.drafts[tr.dataset.gpay]; if (!d) return; const t = tr.querySelector('.gpayType'), c = tr.querySelector('.gpayCategory'); if (t && [...t.options].some(o => o.value === d.type)) t.value = d.type; if (c && [...c.options].some(o => o.value === d.category)) c.value = d.category; });
  area.querySelector('#gpayPolicy').onchange = e => { gpayView.policy = e.target.value; };
  area.querySelector('#gpaySearch').onchange = e => { gpayView.search = e.target.value.trim().slice(0, 100); gpayView.page = 0; gpayView.selected.clear(); redo(); };
  area.querySelector('#gpayPrev').onclick = () => { gpayView.page--; redo(); };
  area.querySelector('#gpayNext').onclick = () => { gpayView.page++; redo(); };
  const selectAll = area.querySelector('#gpaySelectPage');
  if (selectAll) selectAll.onchange = e => { for (const x of items) { if (e.target.checked) gpayView.selected.add(x.id); else gpayView.selected.delete(x.id); } area.querySelectorAll('.gpaySelect').forEach(c => c.checked = e.target.checked); update(); };
  area.querySelector('#gpayUndo').onclick = async () => {
    const chosen = +area.querySelector('#gpayBatchSelect').value;
    if (!chosen) return notify('Select a specific batch to undo.', true);
    if (!confirm('Undo imported records in batch ' + chosen + '? Edited records are protected.')) return;
    try { await api('/api/import/undo', {method: 'POST', body: JSON.stringify({batch_id: chosen})}); gpayLastBatch = 0; gpayView.selected.clear(); await synchronizeWorkspace({quiet: true}); await showGpayExceptions(); notify('Batch undone.'); } catch (e) { notify(e.message, true); }
  };
  const bulk = async (selectedOnly, reject) => {
    const batch = +area.querySelector('#gpayBatchSelect').value;
    if (!batch) return notify('Select one import batch before a bulk action.', true);
    if ((selectedOnly || reject) && !gpayView.selected.size) return notify('Select records first.', true);
    const count = selectedOnly || reject ? gpayView.selected.size : total, policy = gpayView.policy || 'by_direction';
    const msg = reject ? `Reject ${count} pending record(s)? They will not be added to the ledger.`
      : `Approve ${selectedOnly ? count : 'all'} pending record(s) in batch ${batch}? ${policy === 'by_direction' ? 'Unknown types will be recorded as expense (outgoing) or income (incoming); please make sure that is right for your statement.' : 'Unknown types will be stored as Unspecified and excluded from totals.'} This can be undone by batch unless records are edited.`;
    if (!confirm(msg)) return;
    try {
      const r = await api('/api/import/bulk', {method: 'POST', body: JSON.stringify({batch_id: batch, policy, ...(reject ? {action: 'reject'} : {}), ...(selectedOnly || reject ? {ids: [...gpayView.selected].join(',')} : {})})});
      gpayView.selected.clear(); await synchronizeWorkspace({quiet: true}); await showGpayExceptions();
      notify(reject ? `${r.rejected} rejected.` : `${r.approved} approved; ${r.unspecified} Unspecified.`);
    } catch (e) { notify(e.message, true); }
  };
  area.querySelector('#gpayApproveAll').onclick = () => bulk(false, false);
  area.querySelector('#gpayApproveSelected').onclick = () => bulk(true, false);
  area.querySelector('#gpayRejectSelected').onclick = () => bulk(true, true);
  const tw = area.querySelector('.tablewrap');
  if (!tw) return;
  tw.onchange = e => { if (e.target.classList.contains('gpaySelect')) { const id = +e.target.closest('[data-gpay]').dataset.gpay; if (e.target.checked) gpayView.selected.add(id); else gpayView.selected.delete(id); update(); } };
  tw.onclick = async e => {
    const button = e.target.closest('button'), row = e.target.closest('[data-gpay]'); if (!button || !row) return;
    const id = +row.dataset.gpay, record = items.find(x => x.id === id); if (!record) return;
    if (button.classList.contains('gpaySuggest')) {
      try {
        notify('The AI is reviewing the description locally…');
        await api('/api/import/suggest', {method: 'POST', body: JSON.stringify({description: record.description})});
        let outcome; for (let i = 0; i < 120; i++) { await new Promise(r => setTimeout(r, 1500)); outcome = await api('/api/ai/job'); if (outcome.state === 'complete' || outcome.state === 'failed') break; }
        if (outcome?.state !== 'complete') throw Error(outcome?.message || 'AI classification timed out.');
        const suggestion = outcome.result.trim().replace(/[.\s]+$/, '');
        if (categories.includes(suggestion)) { row.querySelector('.gpayCategory').value = suggestion; notify('AI suggests ' + suggestion + '; verify before approval.'); } else notify('The AI suggestion was not a known category.', true);
      } catch (err) { notify(err.message, true); }
      return;
    }
    const action = button.classList.contains('gpayApprove') ? 'approve' : button.classList.contains('gpayReject') ? 'reject' : null; if (!action) return;
    try { await api('/api/import/resolve', {method: 'POST', body: JSON.stringify({id, action, type: row.querySelector('.gpayType').value, category: row.querySelector('.gpayCategory').value})}); gpayView.selected.delete(id); await synchronizeWorkspace({quiet: true}); await showGpayExceptions(); notify('Transaction ' + action + 'd.'); } catch (err) { notify(err.message, true); }
  };
  area.querySelector('#gpayBatchAI').onclick = async () => {
    const batch = items.slice(0, 12); if (!batch.length) return notify('No pending records.');
    const status = area.querySelector('#gpayStatus');
    try {
      status.textContent = 'AI classifying ' + batch.length + ' records locally…';
      await api('/api/import/suggest_batch', {method: 'POST', body: JSON.stringify({records: batch.map(x => `${x.id}: ${x.description.slice(0, 100)}`).join('\n')})});
      let job; for (let i = 0; i < 120; i++) { await new Promise(r => setTimeout(r, 1500)); job = await api('/api/ai/job'); if (['complete', 'failed'].includes(job.state)) break; }
      if (job?.state !== 'complete') throw Error(job?.message || 'AI timed out');
      const raw = job.result.trim().replace(/^```(?:json)?\s*/i, '').replace(/\s*```$/, '');
      const suggestions = JSON.parse(raw.slice(raw.indexOf('['), raw.lastIndexOf(']') + 1)); let changed = 0;
      for (const x of suggestions) { if (!batch.some(b => b.id === x.id) || !categories.includes(x.category)) continue; const r = area.querySelector(`[data-gpay="${x.id}"]`); if (r) { r.querySelector('.gpayCategory').value = x.category; changed++; } }
      status.textContent = `${changed} AI category suggestions (not saved until approved).`;
    } catch (err) { status.textContent = 'AI classification failed: ' + err.message; }
  };
}
if (token) pollJobs();

/* V7.9.1 lifecycle: keep the server alive while this page is open; let it stop the app and the local model when the page closes. */
(function () {
  if (typeof token === 'undefined' || !token) return;
  const hdr = {'X-Quillpenny-Token': token, 'Content-Type': 'application/json'};
  const ping = () => fetch('/api/ping', {method: 'POST', headers: hdr, body: '{}'}).catch(() => {});
  ping(); setInterval(ping, 15000);
  document.addEventListener('visibilitychange', () => { if (!document.hidden) ping(); });
  window.addEventListener('pagehide', () => { try { fetch('/api/bye', {method: 'POST', headers: hdr, body: '{}', keepalive: true}); } catch (e) {} });
  const b = document.querySelector('#quitApp'); if (!b) return;
  b.onclick = async () => { if (!confirm('Quit Quillpenny and stop the local model?')) return; try { await fetch('/api/quit', {method: 'POST', headers: hdr, body: '{}'}); } catch (e) {} document.body.innerHTML = '<p style="padding:40px;font-family:sans-serif">Quillpenny has stopped. You can close this tab.</p>'; };
})();
