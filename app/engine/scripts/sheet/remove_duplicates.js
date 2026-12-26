// Removing repeated rows (ApiRange.RemoveDuplicates, as 数据 > 删除重复项 does): the first stays.
var sh=sheetOf(args.sheet);if(!sh){reply(false,'no_sheet',{sheet:args.sheet});return;}
var ws=sh.worksheet,box=rangeOf(ws,args.range);if(!box){reply(false,'bad_address',{range:args.range});return;}
if(box.r2<=box.r1){reply(false,'too_few_rows',{range:boxName(box)});return;}
var columns=null;if(args.columns&&args.columns.length){columns=[];for(var i=0;i<args.columns.length;i++){var c=columnIn(ws,box,args.columns[i]);
  if(c<box.c1||c>box.c2){reply(false,'outside_range',{column:args.columns[i],range:boxName(box)});return;}columns.push(c-box.c1+1);}}
var header=headerOf(ws,box,args.header);
edit(function(){if(has(args.sheet))sh.SetActive();var removed=sh.GetRange(boxName(box)).RemoveDuplicates(columns||undefined,header?'xlYes':'xlNo');
  if(removed===null||removed===undefined)return {refused:'cannot_dedupe',range:boxName(box)};
  if(removed===0)return {code:'no_duplicates',range:boxName(box)};
  return {sheet:ws.getName(),range:boxName(box),removed:removed,header:header};},'deduped');
