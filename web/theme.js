/* Runs in <head>, before anything is drawn, so a light-theme user never sees a dark flash. The saved preference is in
   the database (/api/prefs); this browser only keeps a copy of the last value. */
function applyTheme(choice){
  const light=choice==='light'||(choice==='auto'&&matchMedia('(prefers-color-scheme: light)').matches);
  document.documentElement.dataset.theme=light?'light':'dark';
  document.documentElement.dataset.themeChoice=choice;
  try{localStorage.setItem('quillpenny-theme',choice)}catch(e){}
}
(function(){let t='dark';try{t=localStorage.getItem('quillpenny-theme')||t}catch(e){}applyTheme(t);
  matchMedia('(prefers-color-scheme: light)').addEventListener('change',()=>{if(document.documentElement.dataset.themeChoice==='auto')applyTheme('auto')})})();
