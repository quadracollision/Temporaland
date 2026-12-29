import {application,nativeRegions,locate} from './native-layouts.js';
import {NativeInput} from './native-input.js';

const element=(tag,props={},children=[])=>{const node=document.createElement(tag);for(const [key,value] of Object.entries(props)) {
  if(key==='text')node.textContent=value;else if(key==='class')node.className=value;else node.setAttribute(key,value);
}node.append(...children);return node;};

export function mount({iframe,bar,allowed,requestControl}) {
  if(document.querySelector('.nm-shell'))return;
  document.head.append(element('link',{rel:'stylesheet',href:'/temporaman/mobile/native-mobile.css?v=2'}));
  const input=new NativeInput(iframe,allowed,requestControl);
  const open=element('button',{class:'tm-collab-button nm-open',type:'button',text:'Mobile layout','aria-pressed':'false'});
  bar.append(open);
  const shell=element('section',{class:'nm-shell','aria-label':'Original application mobile layout',hidden:''});
  const toolbar=element('div',{class:'nm-tools'}),title=element('span',{class:'nm-title',text:'Native application'});
  const panels=element('div',{class:'nm-panels'});
  const notice=element('p',{class:'nm-notice',hidden:'',text:'Save and reopen this app once to enable its mobile panel layout. Its original window remains usable below.'});
  shell.append(toolbar,notice,panels);document.body.append(shell);
  const keyboard=element('textarea',{class:'nm-keyboard','aria-label':'Type into the Linux application',autocapitalize:'off',autocomplete:'off',spellcheck:'false'});
  shell.append(keyboard);
  const popup=element('div',{class:'nm-popup',hidden:''}),popupCanvas=element('canvas');
  const popupClose=element('button',{class:'nm-popup-close',text:'Close menu',type:'button'});
  popup.append(popupClose,popupCanvas);shell.append(popup);
  let windowInfo=null,layout=null,signature='',tiles=[],whole=false,pan=false,right=false,zoom=1;
  let timer=0,frame=0,lastPaint=0,version=0,lastPoint={x:12,y:100},popupInfo=null,fullscreen=false,externalFocus=false;
  const pointers=new Map();
  function button(label,handler,props={}) {const node=element('button',{type:'button',text:label,...props});node.addEventListener('click',handler);toolbar.append(node);return node;}
  button('Linux desktop',()=>show(false));toolbar.append(title);
  const wholeButton=button('Whole window',()=>{input.release();whole=!whole;wholeButton.textContent=whole?'Panels':'Whole window';signature='';build();});
  button('−',()=>resizeZoom(.8),{'aria-label':'Smaller native controls'});
  button('+',()=>resizeZoom(1.25),{'aria-label':'Larger native controls'});
  const panButton=button('Move view',()=>{pan=!pan;input.release();shell.classList.toggle('nm-pan',pan);panButton.setAttribute('aria-pressed',String(pan));},{'aria-pressed':'false'});
  const rightButton=button('Right click',()=>{right=!right;rightButton.setAttribute('aria-pressed',String(right));},{'aria-pressed':'false'});
  button('Keyboard',()=>{keyboard.focus({preventScroll:true});});
  const moreKeys=element('select',{'aria-label':'Special keys'});
  for(const [value,text] of [['','Keys…'],['Escape','Esc'],['Enter','Enter'],['Tab','Tab'],['Backspace','Backspace'],['Delete','Delete'],
    ['ArrowLeft','←'],['ArrowRight','→'],['ArrowUp','↑'],['ArrowDown','↓'],['Control','Ctrl'],['Shift','Shift'],['Alt','Alt']])
    moreKeys.append(element('option',{value,text}));
  moreKeys.addEventListener('change',()=>{
    const key=moreKeys.value;
    const modifier={Control:['ControlLeft','ctrlKey'],Shift:['ShiftLeft','shiftKey'],Alt:['AltLeft','altKey']}[key];
    if(modifier) {const on=!input.modifiers.get(modifier[1]);input.modifier(key,modifier[0],modifier[1],on);moreKeys.querySelector(`[value="${key}"]`).textContent=key+(on?' ✓':'');}
    else if(key)input.key(key,key);
    moreKeys.value='';
  });toolbar.append(moreKeys);
  const exit=button('Exit full screen',leaveFullscreen,{class:'nm-exit-fullscreen',hidden:''});
  const extras=element('div',{class:'nm-extra',hidden:''});
  for(let node=wholeButton.nextSibling;node && node!==exit;) {
    const next=node.nextSibling;extras.append(node);node=next;
  }
  const more=button('⋯',()=>{extras.hidden=!extras.hidden;more.setAttribute('aria-expanded',String(!extras.hidden));},
    {'aria-label':'Zoom, touch and keyboard controls','aria-expanded':'false'});
  toolbar.append(more,exit,extras);
  const historyKey='temporamanNativeMobile';
  function applyFullscreen() {
    const desktopExpanded=document.body.classList.contains('tm-workspace-fullscreen');
    if(externalFocus && !desktopExpanded) {externalFocus=false;fullscreen=false;show(false);}
    fullscreen=Boolean(history.state?.[historyKey]) || (externalFocus && desktopExpanded);
    shell.classList.toggle('nm-fullscreen',fullscreen);exit.hidden=!fullscreen;
    if(!fullscreen && document.fullscreenElement===document.documentElement)document.exitFullscreen().catch(()=>{});
    resize();
  }
  function leaveFullscreen() {
    if(externalFocus) {externalFocus=false;fullscreen=false;show(false);document.querySelector('.tm-exit-fullscreen')?.click();}
    else if(history.state?.[historyKey])history.back();
  }
  window.addEventListener('temporaman-mobile-focus',event=>{
    event.preventDefault();externalFocus=true;show(true);applyFullscreen();
  });
  window.addEventListener('popstate',applyFullscreen);
  bar.querySelector('.tm-fullscreen-button')?.addEventListener('click',event=>{
    if(shell.hidden)return;
    event.preventDefault();event.stopImmediatePropagation();
    history.pushState({...history.state,[historyKey]:true},'');applyFullscreen();
    document.documentElement.requestFullscreen?.({navigationUI:'hide'}).catch(()=>{});
  },true);
  document.addEventListener('fullscreenchange',()=>{if(fullscreen && !document.fullscreenElement)leaveFullscreen();});
  function show(visible) {
    input.release();shell.hidden=!visible;open.setAttribute('aria-pressed',String(visible));
    open.textContent=visible?'Linux desktop':'Mobile layout';
    version++;clearTimeout(timer);cancelAnimationFrame(frame);pointers.clear();popup.hidden=true;
    if(visible){applyFullscreen();refresh();frame=requestAnimationFrame(paint);}
    else if(externalFocus) {externalFocus=false;fullscreen=false;}
    else if(fullscreen)leaveFullscreen();
  }
  open.addEventListener('click',()=>show(shell.hidden));
  async function refresh() {
    const serial=version;
    const controller=new AbortController(),timeout=setTimeout(()=>controller.abort(),2500);
    try {
      const response=await fetch('/temporaman/active-window',{cache:'no-store',signal:controller.signal});
      const info=response.ok?await response.json():null;
      if(serial!==version || shell.hidden)return;
      const old=windowInfo;
      windowInfo=info;
      const app=application(info);
      layout=null;
      if(app && app!=='speech' && !info.transient) {
        const result=await fetch('/temporaman/mobile-api/layout?app='+app,{cache:'no-store',signal:controller.signal});
        if(result.ok)layout=(await result.json()).layout || null;
      }
      if(serial!==version || shell.hidden)return;
      notice.hidden=!(app && app!=='speech' && !info.transient && !layout);
      if(old?.id!==info?.id) {input.release();signature='';whole=false;wholeButton.textContent='Whole window';panels.scrollTop=0;}
      title.textContent=info?.title || 'Open an application on the Linux desktop';
      build();updatePopup();
    } catch(error) {if(serial===version && !windowInfo)panels.replaceChildren(element('p',{class:'nm-empty',text:'Connecting to the Linux desktop…'}));}
    finally {clearTimeout(timeout);if(serial===version && !shell.hidden)timer=setTimeout(refresh,500);}
  }
  function build() {
    if(!windowInfo) {panels.replaceChildren(element('p',{class:'nm-empty',text:'Open an application on the Linux desktop, then tap Mobile layout.'}));signature='';tiles=[];return;}
    const regions=nativeRegions(windowInfo,layout,whole);
    const next=JSON.stringify([windowInfo.id,windowInfo.width,windowInfo.height,regions]);
    if(next===signature)return;
    if(input.held.size) return; // Keep the hit map stable until a native drag is released.
    signature=next;tiles=[];panels.replaceChildren();
    for(const region of regions) {
      const panel=element('div',{class:'nm-panel'}),canvas=element('canvas',{tabindex:0,'aria-label':region.name || 'Native application controls'});
      panel.append(canvas);panels.append(panel);
      const tile={region,panel,canvas};tiles.push(tile);bind(tile);
    }
    resize();
  }
  function resizeZoom(amount) {input.release();zoom=Math.max(.65,Math.min(4,zoom*amount));resize();}
  function resize() {
    for(const tile of tiles) {
      const [,,w,h]=tile.region.rect;
      const scale=(tile.region.fit?tile.panel.clientWidth/w:Math.max(tile.region.scale || 1.5,Math.min(2.2,tile.panel.clientWidth/w)))*zoom;
      tile.scale=scale;
      tile.canvas.style.width=Math.ceil(w*scale)+'px';tile.canvas.style.height=Math.ceil(h*scale)+'px';
      tile.panel.style.height=Math.ceil(h*scale)+(w*scale>tile.panel.clientWidth?16:0)+'px';
      const ratio=Math.min(devicePixelRatio || 1,2,Math.sqrt(2_000_000/(w*h*scale*scale)));
      tile.canvas.width=Math.ceil(w*scale*ratio);tile.canvas.height=Math.ceil(h*scale*ratio);
    }
  }
  function draw(canvas,region,origin) {
    const source=input.canvas();if(!source?.width || !windowInfo)return;
    const ctx=canvas.getContext('2d',{alpha:false});ctx.imageSmoothingEnabled=false;
    ctx.fillStyle='#11151b';ctx.fillRect(0,0,canvas.width,canvas.height);
    const sx=canvas.width/region.rect[2],sy=canvas.height/region.rect[3];
    for(const piece of region.pieces || [{source:region.rect,at:[0,0]}]) {
      const [x,y,w,h]=piece.source,[dx,dy]=piece.at;
      ctx.drawImage(source,origin.x+x,origin.y+y,w,h,dx*sx,dy*sy,w*sx,h*sy);
    }
  }
  function paint(time) {
    if(shell.hidden)return;
    if(!document.hidden && windowInfo && time-lastPaint>=66) {
      lastPaint=time;
      for(const tile of tiles) {const rect=tile.panel.getBoundingClientRect();if(rect.bottom>0 && rect.top<innerHeight)draw(tile.canvas,tile.region,windowInfo);}
      if(popupInfo)draw(popupCanvas,{rect:[0,0,popupInfo.width,popupInfo.height]},popupInfo);
    }
    frame=requestAnimationFrame(paint);
  }
  function point(tile,event) {
    const rect=tile.canvas.getBoundingClientRect();
    const p=locate(tile.region,(event.clientX-rect.left)*tile.region.rect[2]/rect.width,(event.clientY-rect.top)*tile.region.rect[3]/rect.height);
    const origin=tile.origin || windowInfo;
    return p?{x:origin.x+p.x,y:origin.y+p.y}:null;
  }
  function bind(tile) {
    const canvas=tile.canvas;
    canvas.addEventListener('contextmenu',event=>event.preventDefault());
    let drag=null,gesture=null;
    canvas.addEventListener('pointerdown',event=>{
      if(pan)return;
      event.preventDefault();canvas.setPointerCapture(event.pointerId);
      pointers.set(event.pointerId,{x:event.clientX,y:event.clientY});
      if(pointers.size>=2) {input.release();drag=null;gesture={points:[...pointers.values()],left:tile.panel.scrollLeft,top:panels.scrollTop,zoom};return;}
      const p=point(tile,event);if(!p)return;
      lastPoint={x:event.clientX,y:event.clientY};
      const button=right || event.button===2?2:0;
      if(input.mouse('mousemove',p.x,p.y,button) && input.mouse('mousedown',p.x,p.y,button))drag={id:event.pointerId,button};
      if(right) {right=false;rightButton.setAttribute('aria-pressed','false');}
    });
    canvas.addEventListener('pointermove',event=>{
      if(!pointers.has(event.pointerId))return;
      pointers.set(event.pointerId,{x:event.clientX,y:event.clientY});
      if(gesture && pointers.size>=2) {
        const [a,b]=[...pointers.values()],[c,d]=gesture.points;
        const distance=Math.hypot(a.x-b.x,a.y-b.y),initial=Math.hypot(c.x-d.x,c.y-d.y);
        if(initial>0 && Math.abs(distance-initial)>8) {zoom=Math.max(.65,Math.min(4,gesture.zoom*distance/initial));resize();}
        tile.panel.scrollLeft=gesture.left+(c.x+d.x-a.x-b.x)/2;
        panels.scrollTop=gesture.top+(c.y+d.y-a.y-b.y)/2;
      } else if(drag?.id===event.pointerId) {const p=point(tile,event);if(p)input.mouse('mousemove',p.x,p.y,drag.button);}
    });
    const release=event=>{
      pointers.delete(event.pointerId);
      if(drag?.id===event.pointerId) {const p=point(tile,event);if(p)input.mouse('mouseup',p.x,p.y,drag.button);else input.release();drag=null;}
      if(!pointers.size)gesture=null;
    };
    canvas.addEventListener('pointerup',release);canvas.addEventListener('pointercancel',release);
    canvas.addEventListener('lostpointercapture',release);
    canvas.addEventListener('wheel',event=>{const p=point(tile,event);if(p){event.preventDefault();input.wheel(p.x,p.y,event.deltaX,event.deltaY);}},{passive:false});
  }
  function updatePopup() {
    const rect=windowInfo?.popups?.at(-1);
    popupInfo=rect || null;popup.hidden=!rect;
    if(!rect)return;
    const scale=1.8;
    popupCanvas.width=Math.ceil(rect.width*scale);popupCanvas.height=Math.ceil(rect.height*scale);
    popupCanvas.style.width=popupCanvas.width+'px';popupCanvas.style.height=popupCanvas.height+'px';
    popup.style.left=Math.max(8,Math.min(lastPoint.x,innerWidth-Math.min(rect.width*scale,innerWidth-16)-8))+'px';
    popup.style.top=Math.max(8,Math.min(lastPoint.y,innerHeight-Math.min(rect.height*scale+44,innerHeight*.7)-8))+'px';
    const region={rect:[0,0,rect.width,rect.height]};
    if(!popupCanvas._bound) {
      popupCanvas._bound=true;
      const tile={canvas:popupCanvas,panel:popup,region,origin:rect};popupCanvas._tile=tile;bind(tile);
    } else {popupCanvas._tile.region=region;popupCanvas._tile.origin=rect;}
  }
  popupClose.addEventListener('click',()=>{
    input.key('Escape','Escape');
    // Tk's explicitly posted assignment menu closes on an outside click.
    if(windowInfo) {
      input.mouse('mousemove',windowInfo.x+2,windowInfo.y+2);
      input.mouse('mousedown',windowInfo.x+2,windowInfo.y+2);
      input.mouse('mouseup',windowInfo.x+2,windowInfo.y+2);
    }
    popup.hidden=true;
  });
  keyboard.addEventListener('input',event=>{if(event.isComposing)return;for(const char of keyboard.value)input.key(char);keyboard.value='';});
  keyboard.addEventListener('keydown',event=>{if(event.key.length>1 && event.key!=='Unidentified' && event.key!=='Process') {input.key(event.key,event.code);event.preventDefault();}});
  document.addEventListener('keydown',event=>{
    if(shell.hidden || event.target===keyboard || /INPUT|TEXTAREA|SELECT/.test(event.target.tagName))return;
    input.key(event.key,event.code,true);event.preventDefault();
  });
  document.addEventListener('keyup',event=>{if(!shell.hidden && event.target!==keyboard)input.key(event.key,event.code,false);});
  window.addEventListener('resize',resize);window.addEventListener('blur',()=>input.release());
  document.addEventListener('visibilitychange',()=>{if(document.hidden)input.release();});
  window.addEventListener('pagehide',()=>{input.release();clearTimeout(timer);cancelAnimationFrame(frame);});
}
