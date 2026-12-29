import assert from 'node:assert/strict';
import {readFile} from 'node:fs/promises';

const moduleFrom=async path=>import('data:text/javascript;base64,'+Buffer.from(await readFile(new URL(path,import.meta.url),'utf8')).toString('base64'));
const {nativeRegions,locate,application}=await moduleFrom('../../web/mobile/native-layouts.js');
const {NativeInput}=await moduleFrom('../../web/mobile/native-input.js');

assert.equal(application({class:'figLibSampler',title:'FigSynth2'}),'figsynth');
assert.equal(application({class:'Tape_editor.py',title:'test — TempTape'}),'tape');
const window={x:100,y:200,width:400,height:300};
const regions=nativeRegions(window,{width:400,height:300,profile:'acid'});
// Native rectangles from acid_ui.c. Buttons must never be sliced across two panels.
for(const [x,y,w,h] of [[151,5,42,19],[195,5,36,19],[237,5,53,19],[297,5,18,19],[372,5,18,19],
  [10,34,36,20],[50,34,36,20],[92,34,58,20],[152,34,58,20],[328,34,62,20],
  [10,59,62,19],[78,59,76,19],[160,59,108,19],[272,59,58,19],[334,59,56,19],
  [57,242,45,18],[107,242,22,18],[133,242,22,18],[162,242,40,18],[206,242,40,18],
  [283,242,20,18],[336,242,20,18],[357,242,33,18],[48,263,80,15],[166,263,35,15],[328,263,30,15],
  [195,282,58,16],[257,282,87,16],[349,282,41,16]]) {
  assert(regions.some(r=>!r.pieces && x>=r.rect[0] && y>=r.rect[1] && x+w<=r.rect[0]+r.rect[2] && y+h<=r.rect[1]+r.rect[3]),'Native control crosses a panel edge: '+[x,y,w,h]);
}
const sequence=regions.filter(r=>r.pieces);
assert.equal(sequence.length,4);
assert.deepEqual(locate(sequence[3],56+10,30),{x:316,y:182});
const modal=nativeRegions(window,{profile:'window'});
assert.equal(modal.length,1);
assert.deepEqual(modal[0].rect,[0,0,400,300]);
const dialog=nativeRegions(window,{window:{x:0,y:0,width:1000,height:500},regions:[{rect:[0,0,5,5]}]});
assert.deepEqual(dialog[0].rect,[0,0,400,300]);

const events=[];
class Event {constructor(type,options){this.type=type;Object.assign(this,options);}}
const canvas={width:1400,height:900,getBoundingClientRect:()=>({left:10,top:20,width:700,height:450}),
  ownerDocument:{defaultView:{MouseEvent:Event,KeyboardEvent:Event,WheelEvent:Event}},dispatchEvent:e=>events.push(e)};
let allowed=true,requested=0;
const input=new NativeInput({contentDocument:{querySelector:()=>canvas}},()=>allowed,()=>requested++);
input.mouse('mousedown',400,300);
assert.equal(events.at(-1).clientX,210);assert.equal(events.at(-1).clientY,170);
input.mouse('mousemove',450,350);
input.modifier('Control','ControlLeft','ctrlKey',true);
allowed=false;input.mouse('mousedown',1,1);
assert.equal(requested,1);assert.equal(input.held.size,0);
assert(events.some(e=>e.type==='mouseup' && e.clientX===235 && e.clientY===195));
assert(events.some(e=>e.type==='keyup' && e.key==='Control'));
console.log('Native panel boundaries, step hit maps, dialogs, coordinate scaling and input release passed.');
