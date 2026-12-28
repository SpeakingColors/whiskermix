// Shared by the pages built here: small DOM helpers, info bubbles, menus.
const UL={lineHeight:1,opacity:1,fontWeight:1,zIndex:1};
const $=(p,c,s,x={})=>{const e=document.createElement(x.tag||'div');e.className=c;if(s)for(const k in s)e.style[k]=typeof s[k]==='number'&&!UL[k]?s[k]+'px':s[k];if(x.text!=null)e.textContent=x.text;if(x.tip){e.dataset.tip=x.tip;if(x.tag==='button')e.setAttribute('aria-label',(x.text||'')+' '+x.tip);}if(x.on)e.addEventListener('click',x.on);p.appendChild(e);return e;};
const box=(x,y,w,h)=>({left:x,top:y,width:w,height:h});
const btn=(p,x,y,w,h,text,tip,on,st)=>{const q=Object.assign({},st),e=$(p,'b',box(x,y,w,h),{tag:'button',text,tip,on});for(const[k,n]of[['background','--bg'],['borderColor','--bc'],['color','--fc']])if(q[k]!=null){e.style.setProperty(n,q[k]);delete q[k];}for(const k in q)e.style[k]=typeof q[k]==='number'&&!UL[k]?q[k]+'px':q[k];e.type='button';return e;};
const txt=(p,x,y,w,text,size,color,st)=>$(p,'t',Object.assign({left:x,top:y,fontSize:size,color},w?{width:w}:{},st||{}),{text});
const tipEl=document.body.appendChild(Object.assign(document.createElement('div'),{id:'tip'}));let tipT=0;
document.addEventListener('mouseover',e=>{const t=e.target.closest&&e.target.closest('[data-tip]');clearTimeout(tipT);tipEl.style.display='none';if(!t)return;tipT=setTimeout(()=>{tipEl.textContent=t.dataset.tip;tipEl.style.display='block';const r=t.getBoundingClientRect(),W=document.documentElement.clientWidth,H=931;let x=r.left,y=r.bottom+6;x=Math.max(4,Math.min(x,W-tipEl.offsetWidth-6));if(y+tipEl.offsetHeight>H-4)y=r.top-tipEl.offsetHeight-6;tipEl.style.left=x+'px';tipEl.style.top=Math.max(4,y)+'px';},450);});
document.addEventListener('mousedown',()=>{clearTimeout(tipT);tipEl.style.display='none';});
let popEl=null;const closePop=()=>{if(popEl){popEl.remove();popEl=null;}};
function menu(p,x,y,items,pick){closePop();const m=popEl=$(p,'pop',{left:x,top:y});items.forEach((t,i)=>$(m,'',{}, {text:t,on:e=>{e.stopPropagation();closePop();pick(t,i);}}));const r=m.offsetTop+m.offsetHeight;if(r>925)m.style.top=Math.max(4,925-m.offsetHeight)+'px';if(m.offsetLeft+m.offsetWidth>1008)m.style.left=(1008-m.offsetWidth)+'px';}
const inf='-∞';
document.addEventListener('mousedown',e=>{if(popEl&&!popEl.contains(e.target))closePop();});document.addEventListener('keydown',e=>{if(e.key==='Escape')closePop();});
