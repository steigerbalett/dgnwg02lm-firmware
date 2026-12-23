// The pages are written in German. Their English texts and those for the messages of the gateway are in app/web/en.json, tools/make_page.py puts them in here.
const $=i=>document.getElementById(i),EN=/*en.json*/{};
let lang;try{lang=localStorage.lang}catch(e){}
if(!lang)lang=/^de/i.test(navigator.language)?'de':'en';
const RX=Object.keys(EN).filter(k=>k.includes('{}')).map(k=>[RegExp('^'+k.replace(/[.*+?^$()|[\]\\]/g,'\\$&').replace(/\{\}/g,'(.+?)')+'$'),EN[k]]);
// T('Version {} läuft.',v): a text of the page, a value for every {}. Without values also a message of the gateway: its values may be texts too
function T(s,...a){if(lang=='en'){if(typeof EN[s]=='string')s=EN[s];else if(!a.length)for(const[r,e]of RX){const m=r.exec(s);if(m){s=e;a=m.slice(1).map(x=>T(x));break}}}
return s.replace(/\{\}/g,()=>a.length?a.shift():'{}')}
if(lang=='en'){document.documentElement.lang='en';document.title=T(document.title);
const w=document.createTreeWalker(document.body,NodeFilter.SHOW_TEXT);for(let n;n=w.nextNode();){const t=n.data.trim();if(typeof EN[t]=='string')n.data=n.data.replace(t,()=>EN[t])}
for(const a of['placeholder','title','aria-label'])for(const e of document.querySelectorAll('['+a+']'))e.setAttribute(a,T(e.getAttribute(a)))}
for(const b of $('lang').children){b.setAttribute('aria-pressed',b.dataset.l==lang);b.onclick=()=>{try{localStorage.lang=b.dataset.l}catch(e){}location.reload()}}
