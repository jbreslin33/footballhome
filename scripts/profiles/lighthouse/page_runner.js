// Newspapers.com page runner for the Lighthouse in the Papers exhibit (the Brian Breslin method).
// Lives in the owner's Chrome as localStorage fhPSrc on www.newspapers.com; this file is the copy of record.
// Queue fhPQ (image ids) → opens /image/<id>/?terms=Lighthouse in ONE reused window, records the "Lighthouse" hit
// boxes (fhPHits; lh_hits_NNNN.json every 25), Print/Download → Entire Page → Save as JPG (~85 s/page).
// The laptop sync (laptop-sync.sh) moves each JPG to the server; arrived_markers.py --loop writes the receipt the
// runner waits for (fhPPend). Start: (0,eval)(localStorage.getItem('fhPSrc')); fhPRun();   Stop: fhPS.stop=true
(function(){
window.fhSleepW = window.fhSleepW || new Worker(URL.createObjectURL(new Blob(['onmessage=e=>setTimeout(()=>postMessage(e.data.id),e.data.ms)'],{type:'text/javascript'})));
window.fhSleepCb={}; window.fhSid=0; fhSleepW.onmessage=e=>{const f=fhSleepCb[e.data]; delete fhSleepCb[e.data]; f&&f();};
window.fhSleep=ms=>new Promise(r=>{const id=++fhSid; fhSleepCb[id]=r; fhSleepW.postMessage({id,ms});});
window.fhPQ=()=>JSON.parse(localStorage.getItem('fhPQ')||'[]');
window.fhPHits=()=>JSON.parse(localStorage.getItem('fhPHits')||'{}');
window.fhPSaveHits=(final)=>{ const h=fhPHits(); const keys=Object.keys(h); const sent=+(localStorage.getItem('fhPSent')||0);
  if(!keys.length || (!final && keys.length-sent<25)) return;
  const name='lh_hits_'+String(keys.length).padStart(4,'0')+'.json';
  const a=document.createElement('a'); a.href=URL.createObjectURL(new Blob([JSON.stringify(h)],{type:'application/json'})); a.download=name; document.body.appendChild(a); a.click(); a.remove(); setTimeout(()=>URL.revokeObjectURL(a.href),60000);
  localStorage.setItem('fhPSent', String(keys.length)); };
window.fhPBtn=(d,re)=>[...d.querySelectorAll('button,a,[role=button]')].find(b=>re.test((b.textContent||'').trim()));
window.fhPRun=async()=>{
 const S=window.fhPS={state:'run',id:null,done:0,fails:0,stop:false,last:''};
 while(!S.stop){
  await fhPWait(S); if(S.stop) break;
  const q=fhPQ(); if(!q.length){S.state='all done'; fhPSaveHits(true); break;}
  const id=q[0]; S.id=id;
  let w=window.fhPW; const url='/image/'+id+'/?terms=Lighthouse';
  if(!w || w.closed){ w=window.fhPW=window.open(url,'fhpage','width=1100,height=850'); } else { try{ w.location.href=url; }catch(e){ w=window.fhPW=window.open(url,'fhpage','width=1100,height=850'); } }
  await fhSleep(1500);
  if(!w){S.state='popup blocked'; break;}
  let d=null, ok=false;
  for(let t=0;t<30;t++){ await fhSleep(1500); try{ d=w.document; if(d.location.pathname.indexOf('/image/'+id+'/')===0 && d.readyState==='complete' && fhPBtn(d,/^Print\/Download$/) && d.querySelector('svg image, svg rect.hit')){ok=true;break;} }catch(e){} }
  if(!ok){ S.fails++; S.state='load fail '+id;
    if(S.fails>=3){ S.state='pausing 10 min after 3 fails'; try{}catch(e){} await fhSleep(600000); S.fails=0; } else await fhSleep(60000); continue; }
  await fhSleep(2500);
  const rects=[...d.querySelectorAll('svg rect.hit')]; const anyEl=rects[0]||d.querySelector('svg image'); const svg=anyEl&&anyEl.ownerSVGElement;
  const vb=svg&&svg.viewBox&&svg.viewBox.baseVal;
  const im=d.querySelector('svg image'); const rec={w:im?+im.getAttribute('width'):null,h:im?+im.getAttribute('height'):null,title:d.title.split(' at Newspapers')[0],hits:rects.map(r=>[+r.getAttribute('x'),+r.getAttribute('y'),+r.getAttribute('width'),+r.getAttribute('height')])};
  fhPBtn(d,/^Print\/Download$/).click(); await fhSleep(2000);
  const ent=fhPBtn(d,/^Entire Page$/); if(!ent){S.state='no Entire Page '+id; S.fails++; await fhSleep(30000); continue;}
  ent.click(); await fhSleep(2000);
  const jpg=fhPBtn(d,/^Save as JPG$/); if(!jpg){S.state='no Save as JPG '+id; S.fails++; await fhSleep(30000); continue;}
  jpg.click(); await fhSleep(25000);
  const h=fhPHits(); h[id]=rec; localStorage.setItem('fhPHits',JSON.stringify(h));
  const q2=fhPQ(); q2.shift(); localStorage.setItem('fhPQ',JSON.stringify(q2)); S.done++; S.fails=0; fhPPendAdd(id, rec.title); S.last=rec.title; S.state='run';
  fhPSaveHits(false);
  try{}catch(e){} await fhSleep(60000);
 }
};
})()
;(function(){
// Upload receipts (owner 12/04 "wait for upload before doing another download … so we don't happen like last time"):
// a page is only confirmed when footballhome.org shows its arrived/<key>.gif (written once the laptop sync landed it).
// At most fhPCap pages may be unconfirmed; the oldest unconfirmed > fhPStallMs old = STALL: put them back, stop.
window.fhPCap=4; window.fhPStallMs=12*60000;
window.fhPPend=()=>JSON.parse(localStorage.getItem('fhPPend')||'[]');
window.fhPKey=t=>{ const m=(t||'').match(/^(\w{3}) (\d{2}), (\d{4}), page (\S+) - (.+)$/); if(!m) return null;
  const mo=('JanFebMarAprMayJunJulAugSepOctNovDec'.indexOf(m[1])/3+1); return m[5].toLowerCase().replace(/[^a-z0-9]/g,'')+'_'+m[3]+'-'+String(mo).padStart(2,'0')+'-'+m[2]+'_'+m[4].replace(/^0+/,''); };
window.fhPPendAdd=(id,title)=>{ const p=fhPPend(); p.push({id,key:fhPKey(title),t:Date.now()}); localStorage.setItem('fhPPend',JSON.stringify(p)); };
window.fhPHas=key=>new Promise(r=>{ if(!key) return r(true); const i=new Image(); let done=false; const f=v=>{if(!done){done=true;r(v);}};
  i.onload=()=>f(true); i.onerror=()=>f(false); setTimeout(()=>f(false),10000);
  i.src='https://footballhome.org/exhibit/lighthouse-papers-clips/arrived/'+key+'.gif?'+Date.now(); });
window.fhPWait=async S=>{
  for(;;){
    let p=fhPPend(); const left=[];
    for(const x of p){ if(await fhPHas(x.key)) { S.confirmed=(S.confirmed||0)+1; S.lastConfirmed=x.key; } else left.push(x); }
    localStorage.setItem('fhPPend',JSON.stringify(left)); S.pending=left.length;
    if(left.length && Date.now()-left[0].t>fhPStallMs){
      const q=fhPQ(); const back=left.map(x=>x.id).filter(id=>!q.includes(id));
      localStorage.setItem('fhPQ',JSON.stringify(back.concat(q))); localStorage.setItem('fhPPend','[]');
      S.state='STALLED: '+left.length+' downloads never reached the server — put back in the queue'; S.stop=true; return; }
    if(left.length<fhPCap && (fhPQ().length || !left.length)) return;
    S.state='waiting for upload ('+left.length+' unconfirmed)'; await fhSleep(15000); if(S.stop) return;
  }
};
})();
