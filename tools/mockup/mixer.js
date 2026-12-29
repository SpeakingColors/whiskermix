// The mixer page. Positions are those of the app (src/app/MockMixer.h), minus the 34 px of the wood cheek.
const W=document.getElementById('win'),D=[6,0,-6,-12,-24,-48,-60],Y=[0,12,31,48,74,105,109];
const top_=db=>{if(db>=6)return 0;for(let i=0;i<6;i++)if(db>=D[i+1])return Y[i]+(Y[i+1]-Y[i])*(D[i]-db)/(D[i]-D[i+1]);return 109;};
const db_=t=>{if(t<=0)return 6;for(let i=0;i<6;i++)if(t<=Y[i+1])return D[i]+(D[i+1]-D[i])*(t-Y[i])/(Y[i+1]-Y[i]);return -60;};
const dbt=v=>v<=-59.9?inf:v.toFixed(1),PINK='#FF7AB0',GREY='#6A6F7A';
const mk=(name,o)=>Object.assign({name,io:name,pan:0,m:0,s:0,t:0,d:0,fx:0,st:/\//.test(name)?1:0,n:0,g:-60,lv:null},o||{});
const ins=['ADAT 1/2','ADAT 3','ADAT 4','ADAT 5/6','ADAT 7','ADAT 8','ADAT 9/10','ADAT 11/12','ADAT 13/14','ADAT 15','ADAT 16'].map(n=>mk(n));
const pbs=['ADAT 1/2','ADAT 3/4','ADAT 5/6','ADAT 7/8','ADAT 9/10','ADAT 11/12','ADAT 13/14','ADAT 15/16'].map((n,i)=>mk(n,{g:i<2?0:-60})).concat([mk('PH 33/34',{io:'PH'}),mk('DISCORD',{g:0,io:'',st:1,icon:'💬'}),mk('5.1 FRONT',{g:0,io:'',st:1,sur:1}),mk('5.1 CENTRE/SUB',{g:0,io:'',st:1,sur:2}),mk('5.1 SURROUND',{g:0,io:'',st:1,sur:3})]);
const outs=['ADAT 5/6','ADAT 7/8','ADAT 9/10','ADAT 11/12','ADAT 13/14','ADAT 15','ADAT 16'].map(n=>mk(n,{g:0,out:1})).concat([mk('STREAM',{g:0,io:'software',out:1}),mk('CHAT MIC',{g:0,io:'software',out:1}),mk('PH 33/34',{g:0,io:'PH',out:1})]);
const A=mk('Main',{g:-14,io:'ADAT 1/2',out:1,mon:1}),B=mk('Main B',{g:-14.8,io:'ADAT 3/4',out:1,mon:1}),C=mk('HDMI',{g:-12,io:'software',out:1,mon:1,six:1}),crs=[C,B,A],mons=[A,B,C],ICONS=['(no icon)','🎹','🥁','🎛','🔷','✨','🎤','🌊','💿','🔊','🎸','🎺','🐱','🎧','📺','🎬','🎮','💬','📻','💻'],INAMES=['','Keyboard','Drums','Mixer','Synth','Sparkle','Microphone','Wave','Disc','Speaker','Guitar','Trumpet','Cat','Headphones','TV','Film','Game','Chat','Radio','Computer'],LET='ABCDEFGH';
const outsAll=outs.concat([A,B,C]);outsAll.forEach(c=>c.view=0);const label=c=>c.mon?LET[mons.indexOf(c)]+' · '+(c.six?'HDMI':c.io):c.io;
let play=2,sel=ins[0],sub=A,dim=0,mono=0,free=0,meter='PEAK',show={FX:1,TRIM:1,NAMES:1},two=0,snaps=[],snapOn=-1,noise=0,quick=0,flags={};
const mainMix=new Map(ins.concat(pbs).map(c=>[c,c.g])),mixes=new Map();
const mixOf=b=>b.mon?mainMix:(mixes.has(b)||mixes.set(b,new Map(ins.concat(pbs).map(c=>[c,-60]))),mixes.get(b));
const all=[];
function strip(row,c){
  if(c.el){c.el.remove();all.splice(all.indexOf(c),1);}
  const e=c.el=$(row,'',Object.assign(box(0,0,74,247),{position:'absolute',overflow:'hidden',background:'#25282D',borderRight:'1px solid #1A1C1F'}));const P=c.parts={};all.push(c);
  const f=P.full=$(e,'a',box(0,0,74,247));$(f,'a',Object.assign(box(0,0,73,3),{background:c.col||(c.out?GREY:PINK)}));$(f,'a',Object.assign(box(0,3,73,18),{background:'#1E2024'}));
  P.name=txt(f,1,7,71,c.name,10,'#ECEAE4',{textAlign:'center',fontWeight:600,overflow:'hidden',lineHeight:1.1});if(c.name.length>11)P.name.style.fontSize='8px',P.name.style.top='8px';
  const k=P.pan=$(f,'a',Object.assign(box(14,25,26,26),{borderRadius:'50%',background:'#3A3E45',border:'2px solid #1A1C1F',cursor:'ns-resize'}),{tip:'Pan (pair: balance); double-click resets'});P.dot=$(k,'a',Object.assign(box(10,0,2,8),{background:'#FFD100',transformOrigin:'1px 11px'}));
  P.pv=$(f,'t mono',{left:44,top:32,width:14,height:13,background:'#1F2125',borderRadius:3,color:'#FFD100',fontSize:9,textAlign:'center',lineHeight:'13px'},{text:'0'});
  drag(k,(dy)=>{c.pan=Math.max(-1,Math.min(1,c.pan0-dy/80));draw(c);},()=>c.pan0=c.pan,()=>{c.pan=0;draw(c);});
  $(f,'a',Object.assign(box(11,55,52,18),{background:'#3A3E45',borderRadius:10}));
  P.m=btn(f,12,56,25,16,'M',c.out?'Mute this output':'Mute',()=>{c.m^=1;draw(c);},{borderRadius:'9px'});P.m.style.setProperty('--on','#FF1383');P.m.style.setProperty('--onc','#fff');
  if(c.mon)P.s=btn(f,38,56,25,16,'LINK','Link: linked monitor outputs move their faders together, and keep the distance between them',()=>{c.s^=1;draw(c);},{fontSize:'7.5px'}),P.s.style.setProperty('--on','#2DD4BF');
  else P.s=btn(f,38,56,25,16,c.out?'C':'S',c.out?'Cue: this output plays on the Cue output. Click again to stop':'Solo',()=>{c.s^=1;draw(c);},{borderRadius:'9px'}),P.s.style.setProperty('--on','#FFD100');
  P.r=[0,1].map(i=>txt(f,14+23*i,77,23,inf,8,'#B9B6AE',{textAlign:'center'}));
  [['+6',6],['0',0],['-6',-6],['-12',-12],['-24',-24],['-48',-48]].forEach(q=>txt(f,0,97+top_(q[1]),21,q[0],8,'#B9B6AE',{textAlign:'right',opacity:.85}));
  const six=c.six&&c.view===2,one=c.view===1,bars=six?6:one?1:2,bx=k=>six?24.2+2.1*k:24+6*k,bw=six?1.7:one?11:5;P.bars=[];
  for(let i=0;i<bars;i++){const s=$(f,'a',Object.assign(box(bx(i),101,bw,109),{background:'#1F2125',overflow:'hidden'}));P.bars.push($(s,'a',{left:0,bottom:0,width:bw,height:109,background:'linear-gradient(to bottom,#FF1383 0 10%,#A43DFF 10% 40%,#6CC9F5 40%)',clipPath:'inset(109px 0 0 0)'}));}
  if(six)$(f,'a',box(22,99,16,112),{tip:'All six channels: front left, front right, centre, sub, rear left, rear right'});
  $(f,'a',Object.assign(box(45,101,3,109),{background:'#1F2125'}));
  const clip=$(f,'a',Object.assign(box(37,85,19,127),{overflow:'hidden'}));P.th=$(clip,'f a',Object.assign(box(1,0,16,22),{borderRadius:2,border:'1px solid #1A1C1F',cursor:'ns-resize',background:'repeating-linear-gradient(#CFCDC7 0 2px,#8E8C87 2px 4px)'}),{tip:c.mon?'Volume of this speaker; double-click = 0 dB':c.out?'Output level; double-click = 0 dB':'Level in the mix of the selected output; double-click = 0 dB'});P.th.tabIndex=0;P.th.setAttribute('role','slider');P.th.setAttribute('aria-label',c.name+' level');
  P.th.addEventListener('keydown',ev=>{const s={ArrowUp:1,ArrowDown:-1}[ev.key];if(s){ev.preventDefault();setG(c,getG(c)+s);}});
  drag(P.th,dy=>setG(c,db_(Math.max(0,Math.min(109,c.t0+dy)))),()=>c.t0=top_(getG(c)),()=>setG(c,0));
  P.v=$(f,'t',{left:c.out?6:4,top:214,width:c.out?46:30,height:14,background:'#1F2125',color:'#FFD100',fontSize:c.out?10:9.5,textAlign:'center',lineHeight:'14px'});
  if(!c.out){
    P.t=btn(f,55,92,18,18,'T','Trim: the fader moves this channel in every mix at once instead of only in the current submix',()=>{c.t^=1;draw(c);},{borderRadius:'50%',fontSize:'9px'});P.t.style.setProperty('--on','#FF9000');
    P.w=btn(f,52,150,18,18,'','Settings of this channel: stereo, width, phase, gain',()=>{c.w^=1;draw(c);});P.w.innerHTML='<svg width="12" height="12" viewBox="0 0 12 12"><path d="M2 10L7 5" stroke="currentColor" stroke-width="2" stroke-linecap="round"/><circle cx="8.6" cy="3.4" r="2.3" fill="currentColor"/></svg>';P.w.style.setProperty('--on','#FF9000');
    P.fx=btn(f,52,171,18,18,'FX',"Open this channel's FX panel",()=>{c.fx^=1;draw(c);},{fontSize:'9px'});P.d=btn(f,52,192,18,18,'D','Dynamics on or off',()=>{c.d^=1;draw(c);},{fontSize:'9px'});P.d.style.setProperty('--on','#A43DFF');P.d.style.setProperty('--onc','#fff');
    P.st=btn(f,36,214,20,14,'ST','Stereo: split a stereo strip into two mono strips, or join this mono strip with the next one',()=>{c.st^=1;draw(c);},{borderRadius:'3px',fontSize:'8.5px'});P.st.style.setProperty('--on','#FF9000');}
  btn(f,58,214,13,14,'◂','Narrow this strip; the arrow on the narrow strip opens it again',()=>{c.n=1;layout();},{borderRadius:'3px',fontSize:'8px'});
  P.io=txt(f,0,232,73,label(c),9,'#B9B6AE',{textAlign:'center'});
  const q=P.nar=$(e,'a',box(0,0,20,247));$(q,'a',Object.assign(box(0,0,19,3),{background:c.col||(c.out?GREY:PINK)}));$(q,'t',{left:3,top:14,fontSize:9,color:'#ECEAE4',writingMode:'vertical-rl',transform:'rotate(180deg)',fontWeight:600},{text:c.name});btn(q,3,229,13,14,'▸','Open this strip',()=>{c.n=0;layout();},{borderRadius:'3px',fontSize:'8px'});
  P.fr=$(e,'a',Object.assign(box(0,0,73,247),{pointerEvents:'none'}));
  e.addEventListener('contextmenu',ev=>{ev.preventDefault();const r=W.getBoundingClientRect(),k=1014/r.width;(c.out?outMenu:lookMenu)(c,(ev.clientX-r.left)*k,(ev.clientY-r.top)*k);});
  P.name.textContent=(c.icon?c.icon+' ':'')+c.name;
  e.addEventListener('mousedown',ev=>{if(ev.button)return;if(c.out){sub=c;}else sel=c;all.forEach(draw);});draw(c);
}
function drag(e,mv,st,dbl){e.addEventListener('pointerdown',ev=>{ev.preventDefault();st();const y=ev.clientY;e.setPointerCapture(ev.pointerId);const m=v=>mv(v.clientY-y),u=()=>{e.removeEventListener('pointermove',m);e.removeEventListener('pointerup',u);};e.addEventListener('pointermove',m);e.addEventListener('pointerup',u);});e.addEventListener('dblclick',dbl);e.addEventListener('wheel',ev=>{ev.preventDefault();st();mv(ev.deltaY>0?4:-4);},{passive:false});}
const getG=c=>c.out?c.g:mixOf(sub).get(c);
function setG(c,v){v=Math.max(-60,Math.min(6,v));if(c.out){const d=v-c.g;c.g=v;if(c.mon&&c.s)mons.forEach(o=>{if(o!==c&&o.s){o.g=Math.max(-60,Math.min(6,o.g+d));draw(o);}});}else if(c.t){const d=v-getG(c);[mainMix,...mixes.values()].forEach(m=>m.set(c,Math.max(-60,Math.min(6,m.get(c)+d))));}else mixOf(sub).set(c,v);draw(c);side();}
function draw(c){const P=c.parts,g=getG(c),on=(b,v)=>b&&(b.classList.toggle('on',!!v),b.setAttribute('aria-pressed',!!v));
  P.th.style.top=(5+top_(g))+'px';P.v.textContent=dbt(g);P.th.setAttribute('aria-valuenow',Math.round(g));P.dot.style.transform='rotate('+c.pan*135+'deg)';P.pv.textContent=Math.round(Math.abs(c.pan)*50);
  on(P.m,c.m);on(P.s,c.s);on(P.t,c.t);on(P.w,c.w);on(P.fx,c.fx);on(P.d,c.d);on(P.st,c.st);
  if(!c.out){P.t.style.display=show.TRIM?'flex':'none';P.fx.style.display=P.d.style.display=show.FX?'flex':'none';}P.io.style.display=show.NAMES?'block':'none';
  P.fr.style.border=c===sub?'2px solid #FF9000':c===sel?'1px solid #01FCDC':'none';}
const rows=[];
function row(y,x,w,title,hint,list,purple){const r=$(W,'a',Object.assign(box(x,y,w,265),{background:'#1A1C1F',border:'1px solid '+(purple?'#A43DFF':'#4A4E57'),borderRadius:6,overflow:'hidden'}));const v=$(r,'a',box(0,0,w-2,247)),inr=$(v,'a',box(0,0,9999,247));v.style.overflow='hidden';
  const b=$(r,'a',Object.assign(box(0,247,w-2,16),{background:'#1E2024'}));const o={r,v,inr,list,x,y,w,off:0,min:0};o.ar=$(b,'t',{left:4,top:4,fontSize:8,color:'#B9B6AE',cursor:'pointer'},{text:'▾',tip:'Fold this row away',on:()=>{o.min^=1;o.ar.textContent=o.min?'▸':'▾';place();}});
  txt(b,18,3.5,0,title,9,'#B9B6AE',{fontWeight:600});if(w>400)txt(b,128,4,0,hint,8,'#B9B6AE',{opacity:.6});
  o.tr=$(b,'a',Object.assign(box(266,5.5,w-388,5),{background:'#1F2125',borderRadius:2}));o.tm=$(o.tr,'a',Object.assign(box(0,0,10,5),{background:'#6A6F7A',borderRadius:2}));
  o.pg=$(b,'t',{right:14,top:3.5,fontSize:9,color:'#B9B6AE',display:'flex',gap:7});r.addEventListener('wheel',e=>{if(e.shiftKey||Math.abs(e.deltaX)>Math.abs(e.deltaY)){e.preventDefault();o.off+=e.deltaX||e.deltaY;layout();}},{passive:false});
  list.forEach(c=>strip(inr,c));rows.push(o);return o;}
function layout(){rows.forEach(o=>{let x=0;o.list.forEach(c=>{const w=c.n?20:74;c.el.style.left=x+'px';c.el.style.width=w+'px';c.parts.full.style.display=c.n?'none':'block';c.parts.nar.style.display=c.n?'block':'none';c.parts.fr.style.width=w-1+'px';x+=w;});const vw=o.w-2;o.off=Math.max(0,Math.min(o.off,x-vw-0));o.inr.style.left=-o.off+'px';const many=x>vw+2;o.tr.style.display=o.pg.style.display=many?'flex':'none';o.tr.style.display=many?'block':'none';
  if(many){const tw=o.w-388;o.tm.style.width=tw*vw/x+'px';o.tm.style.left=(tw-tw*vw/x)*o.off/(x-vw)+'px';const n=Math.ceil(x/vw),cur=Math.min(n-1,Math.round(o.off/vw+(o.off>=x-vw-1?.49:0)));o.pg.innerHTML='';const p=(t,to,c)=>$(o.pg,'',{cursor:'pointer',color:c||'#B9B6AE'},{text:t,on:()=>{o.off=to;layout();}});p('◂',o.off-vw);for(let i=0;i<n;i++)p(i+1,i*vw,i===cur?'#01FCDC':0);p('▸',o.off+vw);}});}
function look(c,x,y,done){menu(W,x,y,['Icon ▸','Colour ▸','Narrow strip'],(t,i)=>{if(i===0)menu(W,x,Math.max(4,y-200),ICONS.map((q,k)=>k?q+'  '+INAMES[k]:q),(q,k)=>{c.icon=k?ICONS[k]:'';done();});else if(i===1)menu(W,x,y,['pink','orange','yellow','green','teal','blue','violet','grey'],(q,k)=>{c.col=['#FF7AB0','#FF9F5A','#FFD75E','#7EDC7E','#2FE3C8','#64B5F6','#B98CF0',GREY][k];done();});else{c.n=1;layout();}});}
const redo=c=>{strip(c.el.parentNode,c);layout();};
function lookMenu(c,x,y){look(c,x,y,()=>redo(c));}
// Right-click on an output: speaker A, B, C, D ... or none, the level meter, the look
function outMenu(c,x,y){const k=mons.indexOf(c);menu(W,x,y,[k<0?'Use as speaker ▸':'Speaker '+LET[k]+' ▸','Level meter ▸','Icon, colour ▸'],(t,i)=>{
  if(i===2)return look(c,x,y,()=>redo(c));
  if(i===1)return menu(W,x,y,['Stereo','Mono',c.six?'5.1 (six bars while it plays 5.1)':'5.1 (this output has two channels)'].map((q,n)=>(c.view===n?'✓ ':'')+q),(q,n)=>{if(n<2||c.six){c.view=n;redo(c);}});
  if(c.io==='software'&&!c.six)return menu(W,x,y,['Programs record this output, it reaches no speaker'],()=>{});
  const n=mons.length,it=[(k<0?'✓ ':'')+(k>=0&&n<2?'Not a speaker (one speaker has to stay)':'Not a speaker')];for(let j=0;j<Math.min(8,k<0?n+1:n);j++)it.push((j===k?'✓ ':'')+'Speaker '+LET[j]+(j?'':' (Main)')+(j<n&&j!==k?(k<0?', instead of ':', swap with ')+mons[j].name:''));
  menu(W,x,y,it,(q,j)=>setSpeaker(c,j-1));});}
function setSpeaker(c,r){const k=mons.indexOf(c),was=mons[play],main=mons[0];if(r<0){if(k<0||mons.length<2)return;mons.splice(k,1);}else if(k>=0){if(r===k)return;[mons[k],mons[r]]=[mons[r],mons[k]];}else{c.g=Math.min(c.g,was.g);mons[r]=c;}
  if(sub===main)sub=mons[0];play=Math.max(0,mons.indexOf(was)<0?Math.min(play,mons.length-1):mons.indexOf(was));outsAll.forEach(o=>{const m=mons.includes(o)?1:0;if(m!==(o.mon||0))o.s=0;o.mon=m;if(!m)mixes.delete(o);});
  rows[2].list=outsAll.filter(o=>!o.mon).sort((a,b)=>parseInt((a.io.match(/\d+/)||[99])[0])-parseInt((b.io.match(/\d+/)||[99])[0]));rows[3].list=mons.slice().reverse();rows[2].list.forEach(o=>strip(rows[2].inr,o));rows[3].list.forEach(o=>strip(rows[3].inr,o));speakers();}
function speakers(){const cw=Math.min(mons.length*74+2,584);rows[3].w=cw;rows[3].r.style.width=cw+'px';rows[3].r.lastChild.style.width=cw-2+'px';rows[3].v.style.width=cw-2+'px';rows[3].r.style.left=836-cw+'px';const ow=810-cw+1;rows[2].w=ow;rows[2].r.style.width=ow+'px';rows[2].r.lastChild.style.width=ow-2+'px';rows[2].v.style.width=ow-2+'px';rows[2].tr.style.width=Math.max(20,ow-388)+'px';layout();
  const n=mons.length,g=n>5?2:4,w=(138-g*(n-1))/n;LET.split('').forEach((t,i)=>{const b=sb[t],on=n>1&&i<n;b.style.display=on?'flex':'none';if(on){b.style.left=X+i*(w+g)+'px';b.style.width=w+'px';b.dataset.tip='Play speaker '+t+': '+mons[i].name;}});sb.link.style.display=n>1?'flex':'none';side();}
function place(){let y=106;const [i,p,o,c]=rows;i.r.style.top=y+'px';[i,p,o,c].forEach(r=>r.r.style.height=(r.min?18:265)+'px');[i,p,o,c].forEach(r=>{r.v.style.display=r.min?'none':'block';r.r.lastChild.style.top=r.min?0:'247px';});y+=(i.min?18:265)+6;p.r.style.top=y+'px';y+=(p.min?18:265)+6;o.r.style.top=c.r.style.top=y+'px';}
row(106,20,816,'HARDWARE INPUTS','window grows as channels are added',ins);row(377,20,816,'SOFTWARE PLAYBACK','playback from the computer',pbs);row(648,20,587,'HARDWARE OUTPUTS','outputs of the interface',outs);row(648,612,224,'CONTROL ROOM','',crs,1);layout();
// ---- side bar
const kept={};function master(k){const l=ins.concat(pbs);if(l.some(c=>c[k])){kept[k]=l.filter(c=>c[k]);l.forEach(c=>c[k]=0);}else(kept[k]||[]).forEach(c=>c[k]=1);l.forEach(draw);}
const S=$(W,'a',Object.assign(box(844,106,150,806),{background:'#22252A',border:'1px solid #4A4E57',borderRadius:6})),X=5;let sb={};
$(S,'a',Object.assign(box(X,5,138,22),{background:'#1E2024',color:'#ECEAE4',fontSize:'11px',textAlign:'center',lineHeight:'22px'}),{text:'Digiface USB, 48 kHz',tip:'Interface and connection status'});
btn(S,40,33,30,22,'↶','Undo',()=>{},{borderRadius:'11px',fontSize:'12px'});btn(S,76,33,30,22,'↷','Redo',()=>{},{borderRadius:'11px',fontSize:'12px'});
btn(S,38,61,22,22,'M','Master mute: switches off every mute, click again to bring them back',()=>master('m'),{borderRadius:'50%'});btn(S,86,61,22,22,'S','Master solo: switches off every solo, click again to bring them back',()=>master('s'),{borderRadius:'50%'});
const bar=(y,t)=>$(S,'a',Object.assign(box(X,y,138,18),{background:'#3308AF',borderRadius:3,fontWeight:600,paddingLeft:6,lineHeight:'18px'}),{text:t});
bar(91,'View options');$(S,'a',Object.assign(box(X,109,138,120),{background:'#774BF9'}));[['ROUTING MODE',115],['LEVEL METERS',147],['SHOW',179]].forEach(q=>txt(S,X,q[1],138,q[0],7,'#fff',{textAlign:'center',fontWeight:600}));
const vo=(x,y,w,t,tip,on)=>{const b=btn(S,x,y,w,16,t,tip,on,{borderRadius:'8px',background:'#3308AF',borderColor:'#3308AF',color:'#fff',fontSize:'8px'});b.style.setProperty('--on','#fff');b.style.setProperty('--onc','#3308AF');return b;};
sb.sub=vo(13,125,58,'SUBMIX','The faders show the mix of the output you click',()=>{free=0;side();});sb.free=vo(77,125,58,'FREE','Every fader shows its own mix',()=>{free=1;side();});
['PEAK','RMS','POST'].forEach((t,i)=>sb[t]=vo(13+42*i,157,38,t,['Peak meters','RMS meters','Meters after the effects'][i],()=>{meter=t;side();}));
[['FX',13,189],['TRIM',77,189],['2 ROW',13,207],['NAMES',77,207]].forEach(q=>sb[q[0]]=vo(q[1],q[2],58,q[0],{FX:'Show the FX and D buttons',TRIM:'Show the trim buttons','2 ROW':'Inputs and playback side by side',NAMES:'Show the names of the inputs and outputs'}[q[0]],()=>{if(q[0]==='2 ROW')two^=1;else show[q[0]]^=1;all.forEach(draw);side();}));
bar(237,'Snapshots');sb.snaps=$(S,'a',box(X,261,138,150));
const L=$(S,'a',Object.assign(box(X,426,138,62),{background:'#1E2024'}),{tip:'Loudness of the monitor that is playing: M = momentary, S = short term, I = integrated, TP = true peak. The bar is the correlation'});sb.l={};[['M',6,6],['S',72,6],['I',6,20],['TP',72,20]].forEach(q=>{txt(L,q[1],q[2]+1,0,q[0],8,'#B9B6AE');sb.l[q[0]]=$(L,'t mono',{left:q[1]+14,top:q[2],fontSize:8.5,color:'#FFD100'},{text:'--'});});txt(L,6,33,0,'LUFS',7.5,'#B9B6AE');txt(L,112,33,0,'dBTP',7.5,'#B9B6AE');$(L,'a',Object.assign(box(8,44,122,6),{background:'#3A3D44'}));sb.cor=$(L,'a',Object.assign(box(69,44,40,6),{background:'#01FCDC'}));txt(L,8,53,0,'-1',7,'#B9B6AE');txt(L,0,53,138,'correlation',7,'#B9B6AE',{textAlign:'center'});txt(L,122,53,0,'+1',7,'#B9B6AE');
btn(S,X,494,138,20,'Store','Keeps the whole mix as a snapshot',()=>{snaps.push({n:'Snap '+(snaps.length+1),s:JSON.stringify([[...mainMix.values()],outsAll.map(c=>c.g)])});snapOn=snaps.length-1;side();});
bar(520,'Control room');const cb=(x,y,w,t,tip,on,col)=>{const b=btn(S,x,y,w,18,t,tip,on);b.style.setProperty('--on',col||'#FF9000');return b;};
sb.dim=cb(X,542,66,'dim','Lowers the speaker that plays by 20 dB; with speaker C in 5.1 all six channels',()=>{dim^=1;side();});sb.mono=cb(77,542,66,'mono','Mono check of the speaker that plays',()=>{mono^=1;side();});
const kn=$(S,'a',Object.assign(box(14,566,30,30),{borderRadius:'50%',background:'#3A3E45',border:'2px solid #1A1C1F',cursor:'ns-resize'}),{tip:'Volume of the speaker that plays (also the volume keys)'});sb.dot=$(kn,'a',Object.assign(box(12,0,2.5,9),{background:'#FFD100',transformOrigin:'1.2px 13px'}));let k0=0;drag(kn,dy=>setG(mons[play],k0-dy/4),()=>k0=mons[play].g,()=>setG(mons[play],-20));
sb.link=cb(51,572,44,'link','Links the monitor outputs: their faders move together',()=>{const v=mons.every(m=>m.s)?0:1;mons.forEach(m=>{m.s=v;draw(m);});side();},'#2DD4BF');sb.noise=cb(99,572,44,'noise','Pink noise on the speaker that plays, to match A, B and C',()=>{noise^=1;side();},'#FF6AA5');
LET.split('').forEach((t,i)=>{sb[t]=cb(X,600,44,t,'Play this speaker; the others go silent',()=>{play=i;side();});sb[t].style.fontSize='11px';});
const tg=(x,y,w,t,tip)=>{const b=cb(x,y,w,t,tip,()=>{flags[t]^=1;side();});sb['f'+t]=b;return b;};
cb(X,622,66,'Recall','Sets the speaker that plays to your listening level (-10 dB)',()=>setG(mons[play],-10));tg(77,622,66,'Talkback','Talkback microphone to the phones');tg(X,644,66,'Ext. input','Plays the external input on the speakers instead of the mix');tg(77,644,66,'Mute FX','Mutes reverb and echo');
cb(X,666,90,'Main fed by ▾','Which output mix the monitors play',function(){menu(S,X,686,['Main','STREAM','PH 33/34'],()=>{});});tg(99,666,44,'REF','Hold to hear the reference track');cb(X,688,138,'Assign ▾','Which outputs are speaker A, B, C, phones and 5.1',function(){menu(S,X,500,mons.map((m,i)=>'Speaker '+LET[i]+': '+m.name).concat(['Right-click an output to make it a speaker']),()=>{});});
[['Groups ▸',716,'Fader, mute and solo groups'],['Layout presets ▸',738,'Which strips are shown'],['FX · Reverb / Echo ▸',760,'The reverb and echo page'],['Remote · MIDI / OSC ▸',782,'Remote control']].forEach(q=>btn(S,X,q[1],138,18,q[0],q[2],()=>{if(/^FX/.test(q[0]))document.querySelector('a[href^=WhiskerFX]').click();if(/^Rem/.test(q[0]))document.querySelector('a[href^=WhiskerSettings]').click();},{background:'#3308AF',borderColor:'#3308AF',color:'#fff',borderRadius:'3px',fontSize:'9px'}));
function side(){const on=(k,v)=>{sb[k].classList.toggle('on',!!v);sb[k].setAttribute('aria-pressed',!!v);};on('sub',!free);on('free',free);['PEAK','RMS','POST'].forEach(t=>on(t,meter===t));['FX','TRIM','NAMES'].forEach(t=>on(t,show[t]));on('2 ROW',two);on('dim',dim);on('mono',mono);on('noise',noise);on('link',mons.every(m=>m.s));LET.split('').forEach((t,i)=>on(t,play===i));['Talkback','Ext. input','Mute FX','REF'].forEach(t=>on('f'+t,flags[t]));
  sb.dot.style.transform='rotate('+((mons[play].g+60)/66*270-135)+'deg)';sb.snaps.innerHTML='';if(!snaps.length)txt(sb.snaps,6,0,126,'None yet. Store keeps the whole mix here; click it later to bring it back.',9,'#B9B6AE',{whiteSpace:'normal',lineHeight:1.15});
  snaps.forEach((s,i)=>{const r=$(sb.snaps,'a',Object.assign(box(4,i*15,130,14),{cursor:'pointer',fontSize:'9px',lineHeight:'14px',paddingLeft:16}),{text:s.n,tip:'Click to recall',on:()=>{const v=JSON.parse(s.s);[...mainMix.keys()].forEach((c,j)=>mainMix.set(c,v[0][j]));outsAll.forEach((c,j)=>c.g=v[1][j]);snapOn=i;all.forEach(draw);side();}});$(r,'a',Object.assign(box(2,3,8,8),{background:i===snapOn?'#774BF9':'#3A3E45'}));});}
// ---- a film in 5.1 and a stereo song play, so the meters show how each speaker gets them
const pw=v=>v<=-59.9?0:Math.pow(10,v/20),un=v=>v<1e-3?-60:20*Math.log10(v);let ph=0,smooth=new Map(),last=0;
function lev(c,v){if(c.out&&v.length===6&&c.view!==2)v=[Math.max(v[0],v[2],v[3],v[4]),Math.max(v[1],v[2],v[3],v[5])];if(c.out&&c.view===1)v=[Math.max(...v)];const k=v.length;let s=smooth.get(c);if(!s||s.length!==k)smooth.set(c,s=new Array(k).fill(-60));for(let i=0;i<k;i++){s[i]=v[i]>s[i]?v[i]:Math.max(v[i],s[i]-1.6);c.parts.bars[i].style.clipPath='inset('+top_(s[i])+'px 0 0 0)';}
  if(ph%8===0){const a=k===6?[Math.max(s[0],s[2],s[3],s[4]),Math.max(s[1],s[2],s[3],s[5])]:k===1?[s[0],-99]:s;c.parts.r.forEach((e,i)=>{const t=a[i]<-90?'':a[i]<=-59?inf:Math.round(a[i]);if(e.textContent!=t)e.textContent=t;});}}
function tick(now){requestAnimationFrame(tick);if(now-last<45)return;last=now;ph++;const w=(a,b)=>.5+.5*Math.sin(ph*a+b),beat=Math.pow(1-(ph%11)/11,2);
  const src=new Map();src.set(pbs[0],[.10+.22*beat,.09+.20*beat]);src.set(pbs[10],[.16*w(.09,0)+.05,.16*w(.08,2)+.05]);src.set(pbs[11],[.22*w(.21,1),.30*Math.pow(w(.05,3),4)]);src.set(pbs[12],[.10*w(.06,4)+.02,.10*w(.07,5)+.02]);
  const solo=ins.concat(pbs).some(c=>c.s),bus=[0,0,0,0,0,0],b=mons[play],c6=!!b.six,vol=pw(b.g)*(dim?.1:1)*(b.m?0:1);
  ins.concat(pbs).forEach(c=>{const v=src.get(c)||[0,0];lev(c,v.map(un));const g=pw(mainMix.get(c))*(c.m||(solo&&!c.s)?0:1),a=v[0]*g,z=v[1]*g;if(!a&&!z)return;
    if(c6){const o=(c.sur||1)*2-2;bus[o]+=a;bus[o+1]+=z;if(!c.sur){bus[4]+=a*.708;bus[5]+=z*.708;}}else if(c.sur===2){bus[0]+=a*.707;bus[1]+=a*.707;}else{const k=c.sur===3?.707:1;bus[0]+=a*k;bus[1]+=z*k;}});
  if(mono){const m=(bus[0]+bus[1])/2;bus[0]=bus[1]=m;}if(noise)for(let i=0;i<(c6?6:2);i++)bus[i]=.1+.02*Math.random();
  mons.forEach(m=>lev(m,(m.six&&c6?bus:bus.slice(0,2)).map(v=>m===b?un(v*vol):-60)));rows[2].list.forEach(o=>{const mx=mixes.get(o);let a=0,z=0;if(mx)src.forEach((v,c)=>{const g=pw(mx.get(c))*(c.m?0:1);a+=v[0]*g;z+=v[1]*g;});const g=o.m?0:pw(o.g);lev(o,[un(a*g),un(z*g)]);});
  if(ph%14===0){const l=un((bus[0]+bus[1])/2)-3;sb.l.M.textContent=l.toFixed(1);sb.l.S.textContent=(l-.8).toFixed(1);sb.l.I.textContent='-19.6';sb.l.TP.textContent='-6.2';sb.cor.style.width=(mono?61:28+20*w(.03,0))+'px';}}
speakers();requestAnimationFrame(tick);
