var sh=sheetOf(args.sheet);if(!sh){reply(false,'no_sheet',{sheet:args.sheet});return;}
var ws=sh.worksheet,ref=ws.AutoFilter&&ws.AutoFilter.Ref;if(!ref){reply(false,'no_filter',{sheet:ws.getName()});return;}
var box={r1:ref.r1,c1:ref.c1,r2:ref.r2,c2:ref.c2};
edit(function(){if(has(args.sheet))sh.SetActive();sh.GetRange(boxName(box)).SetAutoFilter();
  var hidden=0;for(var r=box.r1+1;r<=box.r2;r++)if(ws.getRowHidden(r))hidden++;
  return {sheet:ws.getName(),range:boxName(box),hidden:hidden};},'unfiltered');
