#!/usr/bin/env python3
"""Viewer browser regression checks against a private fixture, never the live studio.

Start a disposable Chrome with remote debugging on localhost:14878, then run this
script. Requires Python websockets. The fixture binds only localhost:14879.
"""
import asyncio,json,sys,threading,time,urllib.request,unittest
from http.server import BaseHTTPRequestHandler,ThreadingHTTPServer
from pathlib import Path
import websockets
stage=Path(__file__).resolve().parents[2]
window_state={'x':200,'y':100,'width':400,'height':300,'id':'one','popups':[]}
fail_geometry=False
class Chrome:
    def __init__(self, socket):
        self.socket, self.next_id = socket, 0
        self.errors=[]
    async def call(self, method, params=None):
        self.next_id+=1
        ident=self.next_id
        await self.socket.send(json.dumps({"id":ident,"method":method,"params":params or {}}))
        while True:
            message=json.loads(await self.socket.recv())
            if message.get("method")=="Runtime.exceptionThrown":
                self.errors.append(message["params"])
            if message.get("id")==ident:
                if "error" in message: raise RuntimeError(message["error"])
                return message.get("result",{})
    async def evaluate(self, code):
        result=await self.call("Runtime.evaluate",{"expression":code,"returnByValue":True,"awaitPromise":True})
        if result.get("exceptionDetails"): raise RuntimeError(result["exceptionDetails"])
        return result.get("result",{}).get("value")
    async def wait(self, code):
        for _ in range(60):
            if await self.evaluate(code): return
            await asyncio.sleep(.1)
        raise AssertionError((code, await self.evaluate("({url:location.href, text:document.body?.innerText.slice(0,500)})") ))
    async def size(self,width,height,touch=True):
        await self.call("Emulation.setDeviceMetricsOverride",{"width":width,"height":height,"deviceScaleFactor":1,"mobile":touch})
        await self.call("Emulation.setTouchEmulationEnabled",{"enabled":touch})

class Handler(BaseHTTPRequestHandler):
 def do_GET(self):
  path=self.path.split('?',1)[0]
  kind='text/html'
  if path=='/temporaman/collab.js':
   time.sleep(2)
   data=(stage/'xpra/collab.js').read_bytes();kind='text/javascript'
  elif path=='/temporaman/workspace.css':
   data=(stage/'xpra/workspace.css').read_bytes();kind='text/css'
  elif path=='/temporaman/active-window':

   if fail_geometry:
    self.send_response(503);self.end_headers();return
   data=json.dumps(window_state).encode();kind='application/json'
  elif path=='/temporaman/vnc.html':
   data=b'<style>html,body{margin:0;height:100%}canvas{width:100%;height:100%;touch-action:none}</style><div id="noVNC_container"><canvas width="1280" height="800"></canvas></div><script>const c=document.querySelector("canvas"),x=c.getContext("2d");x.fillStyle="black";x.fillRect(0,0,1280,800);x.strokeStyle="white";x.lineWidth=5;x.strokeRect(200,100,400,300)</script>'
  elif path in ['/temporaman/audio-input.js','/temporaman/midi-input.js','/temporaman/work-view.js']:
   data=b'';kind='text/javascript'
  else:
   html=(stage/('xpra/login.html' if self.path.startswith('/login-test') else 'xpra/shrine.html')).read_text()
   setup='''<script>window.WebSocket=class {static OPEN=1;constructor(){this.readyState=1;queueMicrotask(()=>this.onopen?.())}send(){}close(){}};
Object.defineProperty(navigator,'maxTouchPoints',{value:TOUCH});
const originalMatch=window.matchMedia.bind(window);window.matchMedia=q=>q.includes('pointer: coarse')?{matches:TOUCH===1}:originalMatch(q);
</script>'''.replace('TOUCH','1' if 'phone' in self.path else '0')
   html=html.replace('<script>\ntry {',setup+'<script>\ntry {',1)
   data=html.encode()
  self.send_response(200);self.send_header('Content-Type',kind);self.send_header('Cache-Control','no-store');self.end_headers();self.wfile.write(data)
 def do_POST(self):
  self.rfile.read(int(self.headers.get('Content-Length','0')))
  self.send_response(200);self.send_header('Content-Length','0');self.end_headers()
 def log_message(self,*args):pass

async def main():
 target=json.load(urllib.request.urlopen('http://127.0.0.1:14878/json/list'))[0]
 async with websockets.connect(target['webSocketDebuggerUrl'],max_size=8*1024*1024) as ws:
  c=Chrome(ws);await c.call('Page.enable');await c.call('Runtime.enable')
  for mobile,w,h in [(True,390,844),(False,1280,800)]:
   await c.call('Page.navigate',{'url':'about:blank'})
   await c.wait("location.href==='about:blank'")
   await c.size(w,h,mobile)
   await c.call('Page.navigate',{'url':'http://127.0.0.1:14879/?'+('phone' if mobile else 'desktop')})
   await c.wait("!!document.querySelector('.tm-toolbar')")
   before=await c.evaluate("(()=>{const b=document.querySelector('.tm-toolbar'),a=document.querySelector('#audio');return {ready:!!document.querySelector('.tm-panel'),height:b.getBoundingClientRect().height,bg:getComputedStyle(b).backgroundColor,radius:getComputedStyle(a).borderRadius,audio:getComputedStyle(a).backgroundColor}})()")
   assert not before['ready'],before
   assert before['height']==(38 if mobile else 48),before
   assert before['radius']=='0px' and before['bg']=='rgb(34, 36, 41)',before
   await c.wait("!!document.querySelector('.tm-panel')")
   after=await c.evaluate("(()=>{const b=document.querySelector('.tm-toolbar'),a=document.querySelector('#audio');return {height:b.getBoundingClientRect().height,bg:getComputedStyle(b).backgroundColor,radius:getComputedStyle(a).borderRadius,audio:getComputedStyle(a).backgroundColor,chat:getComputedStyle(document.querySelector('.tm-panel')).display}})()")
   for key in ['height','bg','radius','audio']:assert after[key]==before[key],(key,before,after)
   assert after['chat']==('none' if mobile else 'flex'),after
   if mobile:
    await c.evaluate("document.querySelector('.tm-chat-toggle').click()")
    assert await c.evaluate("document.querySelector('.tm-panel').getBoundingClientRect().top===38 && document.querySelector('.tm-panel').getBoundingClientRect().height>=visualViewport.height-40")
    await c.evaluate("document.querySelector('.tm-chat-close').click()")
   assert await c.evaluate("!document.querySelector('.nm-shell,.mm-shell')")
   if mobile:
    await c.wait("document.querySelector('iframe').contentDocument.querySelector('canvas')?.width===1280")
    await c.evaluate("document.querySelector('.tm-fullscreen-button').click();document.querySelector('.tm-focus-window').click()")
    await c.wait("document.querySelector('.tm-desktop-layer').style.clipPath.startsWith('inset(')")
    assert await c.evaluate("history.state.temporamanWindowFocus==='window' && !document.querySelector('.nm-shell')")
    assert await c.evaluate("document.querySelector('.tm-focus-actions').hidden && document.querySelector('iframe').clientWidth===1280 && document.querySelector('iframe').clientHeight===800")
    async def matrix():return await c.evaluate("(()=>{const m=new DOMMatrix(document.querySelector('.tm-desktop-layer').style.transform),v=document.querySelector('.tm-desktop-viewport');return {a:m.a,e:m.e,f:m.f,w:v.clientWidth,h:v.clientHeight}})()")
    def fits(m,r):
     assert m['e']+r['x']*m['a']>=-1,(m,r)
     assert m['f']+r['y']*m['a']>=-1,(m,r)
     assert m['e']+(r['x']+r['width'])*m['a']<=m['w']+1,(m,r)
     assert m['f']+(r['y']+r['height'])*m['a']<=m['h']+1,(m,r)
    await c.wait("Math.abs(new DOMMatrix(document.querySelector('.tm-desktop-layer').style.transform).a-.975)<.01")
    baseline=await matrix();fits(baseline,window_state)
    await c.call('Input.dispatchTouchEvent',{'type':'touchStart','touchPoints':[{'x':150,'y':420},{'x':230,'y':420}]})
    await c.call('Input.dispatchTouchEvent',{'type':'touchMove','touchPoints':[{'x':100,'y':420},{'x':280,'y':420}]})
    await asyncio.sleep(.1)
    enlarged=await matrix();assert enlarged['a']>baseline['a']*1.8,(baseline,enlarged)
    await c.call('Input.dispatchTouchEvent',{'type':'touchMove','touchPoints':[{'x':120,'y':420},{'x':300,'y':420}]})
    await asyncio.sleep(.1)
    panned=await matrix();assert abs(panned['e']-enlarged['e']-20)<2,(enlarged,panned)
    await c.call('Input.dispatchTouchEvent',{'type':'touchEnd','touchPoints':[]})
    await c.evaluate("document.querySelector('.tm-focus-controls-toggle').click();[...document.querySelectorAll('.tm-focus-actions button')].find(b=>b.textContent==='Fit').click()")
    reset=await matrix();assert abs(reset['a']-baseline['a'])<.02,(baseline,reset)
    assert await c.evaluate("document.querySelector('.tm-focus-actions').hidden")
    window_state['popups']=[{'x':580,'y':350,'width':200,'height':200}]
    await asyncio.sleep(.7)
    fits(await matrix(),{'x':200,'y':100,'width':580,'height':450})
    window_state['popups']=[]
    await asyncio.sleep(.6)
    for width,height in [(844,390),(390,844)]:
     await c.size(width,height);await asyncio.sleep(.2)
     fits(await matrix(),window_state)
     assert await c.evaluate("document.querySelector('iframe').clientWidth===1280 && document.querySelector('iframe').contentDocument.querySelector('canvas').width===1280")
    frozen=await matrix()
    global fail_geometry
    fail_geometry=True
    await asyncio.sleep(.7)
    assert await matrix()==frozen
    fail_geometry=False
    print('Fullscreen pinch, two-finger pan, Fit reset, menus outside the window, rotation, fixed framebuffer and transient errors passed.',flush=True)
    await c.evaluate('history.back()')
    await c.wait("!document.body.classList.contains('tm-workspace-fullscreen')")
   print(('Phone' if mobile else 'Computer')+' cold load: final header style before delayed JS; chat default correct; complete app view preserved.',flush=True)
  for mobile,w,h in [(True,390,844),(False,1280,800)]:
   await c.call('Page.navigate',{'url':'about:blank'})
   await c.wait("location.href==='about:blank'")
   await c.size(w,h,mobile)
   await c.call('Page.navigate',{'url':'http://127.0.0.1:14879/login-test?'+('phone' if mobile else 'desktop')})
   await c.wait("typeof openStudio==='function'")
   await c.evaluate("document.querySelector('#password').value='fixture';document.querySelector('#login').requestSubmit()")
   await c.wait("!!document.querySelector('.tm-panel')")
   result=await c.evaluate("(()=>{const b=document.querySelector('.tm-toolbar'),a=document.querySelector('#audio');return {height:b.getBoundingClientRect().height,bg:getComputedStyle(b).backgroundColor,radius:getComputedStyle(a).borderRadius,legacy:!!document.querySelector('.studio-bar,.studio-button,.bar,.button'),text:document.title}})()")
   assert result['height']==(38 if mobile else 48),result
   assert result['bg']=='rgb(34, 36, 41)' and result['radius']=='0px' and not result['legacy'],result
   print(('Phone' if mobile else 'Computer')+' login transition: shared toolbar only, no legacy classes.',flush=True)
  assert not c.errors,c.errors
  await c.call('Page.navigate',{'url':'about:blank'})
class MobileViewerBrowserTests(unittest.TestCase):
 def test_workspace_and_login(self):
  server=ThreadingHTTPServer(('127.0.0.1',14879),Handler)
  threading.Thread(target=server.serve_forever,daemon=True).start()
  try:asyncio.run(main())
  finally:
   server.shutdown()
   server.server_close()

if __name__=='__main__':unittest.main()
