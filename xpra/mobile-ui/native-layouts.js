// All rectangles refer to native GUI pixels. No app controls are recreated here.
export function application(window) {
  const value=(window?.class+' '+window?.title).toLowerCase();
  for(const [app,expression] of [['acid',/temporaman-acid|temporacid/],['sampler',/jojobeans|tempsamp/],
    ['figsynth',/figlibsampler|figsynth/],['tape',/temporatape|temptape/],['vintage',/temporamanvintage|vintage obscura/],
    ['downloader',/temporamandownloader|shrine downloader/],['speech',/temporamanspeech|temporaman speech/]])
    if(expression.test(value))return app;
  return '';
}

function region(x,y,w,h,name='',scale=1.6) {return {rect:[x,y,w,h],name,scale};}

export function nativeRegions(window, layout, whole=false) {
  if(whole || window.transient)return [region(0,0,window.width,window.height,'Whole window',1)];
  if(layout?.window) {
    const actual=layout.window;
    if(Math.abs(actual.x-window.x)>5 || Math.abs(actual.y-window.y)>5 ||
       Math.abs(actual.width-window.width)>5 || Math.abs(actual.height-window.height)>5)
      return [region(0,0,window.width,window.height,'Dialog',1.5)];
    if(layout.regions?.length)return layout.regions;
  }
  // The SDL applications render in a fixed logical space, independent of window size.
  const profile=layout?.profile;
  let regions;
  if(profile==='acid') {
    regions=[region(0,0,145,29,'TemporAcid',1.7),region(145,0,150,29,'Transport',2.4),region(295,0,105,29,'Tempo',2.4),
      region(0,29,90,26,'Channels',2.3),region(90,29,126,26,'Oscillators',2.3),
      region(216,29,184,26,'Mix and slice playback',2.3),
      region(0,55,158,28,'Import and export',2.3),region(158,55,114,28,'Audition',2.3),
      region(272,55,128,28,'Tape and input',2.3),
      {...region(0,83,400,42,'Waveform',1),fit:true},
      region(0,125,200,27,'Cutoff, resonance, envelope',2),region(200,125,200,27,'Decay, glide, accent',2)];
    for(let i=0;i<4;i++)regions.push({name:'Steps '+(i*4+1)+'–'+(i*4+4),scale:2,
      pieces:[{source:[10,152,56,84],at:[0,0]},{source:[66+i*20*4,152,80,84],at:[56,0]}],rect:[0,0,136,84]});
    regions.push(region(0,236,206,26,'Selected note',2.3),region(206,236,194,26,'Octave, root and clear',2.3),
      region(0,262,205,18,'Pages',2.6),region(320,262,80,18,'Automation',2.6),
      region(0,280,195,20,'Status',1.7),region(195,280,205,20,'Clear, play page and FX',2.6));
  } else if(profile==='sampler' || profile==='sampler-sequence') {
    regions=[region(0,0,320,60,'TempSamp',1.35),region(320,0,388,60,'Files',1.35),region(708,0,292,60,'Transport',1.35)];
    for(let i=0;i<4;i++)regions.push(region(16+i*160,60,160,54,'Tab '+(i+1),1.4));
    regions.push(region(664,60,336,54,'Tempo',1.4));
    if(profile==='sampler') {
      regions.push(region(0,114,276,524,'Pads',1.4),region(276,114,538,63,'Sample name',1.4),region(814,114,186,63,'Pad bank',1.5),
        {...region(276,177,724,167,'Waveform',1),fit:true});
      for(let i=0;i<3;i++)regions.push(region(276+i*240,344,i===2?244:240,134,'Sample controls '+(i+1),1.5));
      regions.push(region(276,478,724,160,'Sample actions',1.4));
    } else regions.push(region(0,114,1000,524,'Sequencer',1.3));
    regions.push({...region(0,638,1000,42,'Status',1),fit:true});
  } else return [region(0,0,window.width,window.height,'Window',1.25)];
  const x=window.width/layout.width,y=window.height/layout.height;
  return regions.map(item=>({...item,rect:[item.rect[0]*x,item.rect[1]*y,item.rect[2]*x,item.rect[3]*y],
    scale:item.scale/Math.max(x,y),pieces:item.pieces?.map(p=>({source:[p.source[0]*x,p.source[1]*y,p.source[2]*x,p.source[3]*y],at:[p.at[0]*x,p.at[1]*y]}))}));
}

export function locate(region,x,y) {
  if(region.pieces) {
    for(const piece of region.pieces) {
      const [sx,sy,w,h]=piece.source,[px,py]=piece.at;
      if(x>=px && x<px+w && y>=py && y<py+h)return {x:sx+x-px,y:sy+y-py};
    }
    return null;
  }
  return {x:region.rect[0]+x,y:region.rect[1]+y};
}
