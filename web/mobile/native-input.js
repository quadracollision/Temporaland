// Translate touch coordinates back to the original noVNC canvas event path.
export class NativeInput {
  constructor(iframe,allowed,requestControl) {
    this.iframe=iframe;this.allowed=allowed;this.requestControl=requestControl;
    this.held=new Map();this.modifiers=new Map();
  }
  canvas() {return this.iframe.contentDocument?.querySelector('#noVNC_container canvas');}
  mouse(type,x,y,button=0) {
    if(!this.allowed()) {this.release();if(type==='mousedown')this.requestControl();return false;}
    return this.dispatch(type,x,y,button);
  }
  dispatch(type,x,y,button=0) {
    const canvas=this.canvas();if(!canvas?.width)return false;
    const rect=canvas.getBoundingClientRect(),view=canvas.ownerDocument.defaultView;
    if(type==='mousedown')this.held.set(button,{x,y});
    if(type==='mousemove')for(const button of this.held.keys())this.held.set(button,{x,y});
    if(type==='mouseup')this.held.delete(button);
    const buttons=[...this.held.keys()].reduce((mask,b)=>mask|(b===2?2:b===1?4:1),0);
    canvas.dispatchEvent(new view.MouseEvent(type,{bubbles:true,cancelable:true,
      clientX:rect.left+x*rect.width/canvas.width,clientY:rect.top+y*rect.height/canvas.height,
      button,buttons,...Object.fromEntries(this.modifiers)}));
    return true;
  }
  wheel(x,y,deltaX,deltaY) {
    if(!this.allowed())return;
    const canvas=this.canvas();if(!canvas)return;
    const rect=canvas.getBoundingClientRect(),view=canvas.ownerDocument.defaultView;
    canvas.dispatchEvent(new view.WheelEvent('wheel',{bubbles:true,cancelable:true,
      clientX:rect.left+x*rect.width/canvas.width,clientY:rect.top+y*rect.height/canvas.height,
      deltaX,deltaY,deltaMode:0,...Object.fromEntries(this.modifiers)}));
  }
  key(key,code='',down) {
    if(!this.allowed() && down!==false)return;
    const canvas=this.canvas();if(!canvas)return;
    const view=canvas.ownerDocument.defaultView;
    for(const type of down===undefined?['keydown','keyup']:[down?'keydown':'keyup'])
      canvas.dispatchEvent(new view.KeyboardEvent(type,{key,code,bubbles:true,cancelable:true,
        ...Object.fromEntries(this.modifiers)}));
  }
  modifier(key,code,field,on) {
    this.modifiers.set(field,on);this.key(key,code,on);
  }
  release() {
    for(const [button,point] of [...this.held])this.dispatch('mouseup',point.x,point.y,button);
    for(const [field,key,code] of [['ctrlKey','Control','ControlLeft'],['shiftKey','Shift','ShiftLeft'],['altKey','Alt','AltLeft']])
      if(this.modifiers.get(field))this.modifier(key,code,field,false);
  }
}
