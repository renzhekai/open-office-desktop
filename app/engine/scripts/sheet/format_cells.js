// Borders: ApiRange.SetBorders only adds lines (a "None" side is skipped when it is merged into
// the cell's own), so borders:false clears every line of the range the way 无边框 does
// (Range.setBorder(null)), and the sides given are drawn after it: borders:false with
// borderTop, borderBottom and borderInsideH leaves horizontal lines only. Merging keeps one
// value, so a range with more than its first cell filled is not merged (nothing is lost);
// merging what is already merged as asked changes nothing.
var box=area(args.range);if(!box){reply(false,'bad_address',{range:args.range});return;}
var sh=sheetOf(args.sheet);if(!sh){reply(false,'no_sheet',{sheet:args.sheet});return;}
if(bool(args.merge)){var filled=[];for(var mr=box.r1;mr<=box.r2;mr++)for(var mc=box.c1;mc<=box.c2;mc++)
    if((mr!==box.r1||mc!==box.c1)&&valueAt(sh.worksheet,mr,mc)!=='')filled.push(name(mr,mc));
  if(filled.length){reply(false,'merge_would_lose',{range:boxName(box),filled:filled.slice(0,10)});return;}}
edit(function(){if(has(args.sheet))sh.SetActive();var g=sh.GetRange(boxName(box)),ws=sh.worksheet;
  if(has(args.gridlines))sh.SetDisplayGridlines(bool(args.gridlines));
  if(has(args.merge)){var done=ws.getMergedByCell(box.r1,box.c1);
    if(bool(args.merge)){if(!done||done.r1!==box.r1||done.c1!==box.c1||done.r2!==box.r2||done.c2!==box.c2)g.Merge(false);}
    else g.UnMerge();}
  if(has(args.bold))g.SetBold(bool(args.bold));
  if(has(args.italic))g.SetItalic(bool(args.italic));
  if(has(args.font))g.SetFontName(String(args.font));
  if(has(args.fontSize))g.SetFontSize(+args.fontSize);
  if(has(args.fill)){if(args.fill==='none')g.SetFillColor('No Fill');else{var b=rgb(args.fill);g.SetFillColor(C.CreateColorFromRGB(b[0],b[1],b[2]));}}
  if(has(args.align))g.SetAlignHorizontal(args.align);
  if(has(args.verticalAlign))g.SetAlignVertical(String(args.verticalAlign));
  if(has(args.numberFormat))g.SetNumberFormat(String(args.numberFormat));
  var line=has(args.borderColor)?rgb(args.borderColor):[0,0,0],ink=function(){return C.CreateColorFromRGB(line[0],line[1],line[2]);};
  if(has(args.borders)){if(bool(args.borders))g.SetBorders('All','Thin',ink());else g.range.setBorder(null);}
  var sides={borderTop:'Top',borderBottom:'Bottom',borderLeft:'Left',borderRight:'Right',borderInsideH:'InsideHorizontal',borderInsideV:'InsideVertical'},
    weights={thin:'Thin',medium:'Medium',thick:'Thick',double:'Double'};
  for(var key in sides)if(has(args[key])&&weights[args[key]])g.SetBorders(sides[key],weights[args[key]],ink());
  if(has(args.wrap))g.SetWrap(bool(args.wrap));
  // Every other row (the 2nd, 4th... of the range) lightly filled, the rest left as they are.
  if(has(args.bandFill)){var t=rgb(args.bandFill);for(var br=box.r1+1;br<=box.r2;br+=2)
    sh.GetRange(name(br,box.c1)+':'+name(br,box.c2)).SetFillColor(C.CreateColorFromRGB(t[0],t[1],t[2]));}
  if(has(args.color)){var c=rgb(args.color);g.SetFontColor(C.CreateColorFromRGB(c[0],c[1],c[2]));}
  if(has(args.rowHeight))g.SetRowHeight(+args.rowHeight);
  return {cells:(box.r2-box.r1+1)*(box.c2-box.c1+1),range:name(box.r1,box.c1)+':'+name(box.r2,box.c2)};},'formatted');
