// Filtering (ApiRange.SetAutoFilter): the rows that do not fit are hidden, not deleted.
var sh=sheetOf(args.sheet);if(!sh){reply(false,'no_sheet',{sheet:args.sheet});return;}
var ws=sh.worksheet,ref=ws.AutoFilter&&ws.AutoFilter.Ref,box=ref?{r1:ref.r1,c1:ref.c1,r2:ref.r2,c2:ref.c2}:rangeOf(ws,args.range);
if(!box){reply(false,'bad_address',{range:args.range});return;}
if(!has(args.column)){
  var target=area(args.range);
  if(!target||target.r2<=target.r1){reply(false,'too_few_rows',{range:args.range});return;}
  // SetAutoFilter 无参数是开关。重复执行不能撤销已有筛选，或清空用户的条件。
  var existing=ref,parts=ws.TableParts||[];
  for(var p=0;p<parts.length;p++){
    var part=parts[p].Ref;
    if(part&&!(target.c2<part.c1||target.c1>part.c2||target.r2<part.r1||target.r1>part.r2)){
      if(!parts[p].AutoFilter){reply(false,'filter_conflict',null);return;}
      existing=part;break;
    }
  }
  if(existing){var same=boxName(existing)===boxName(target);
    reply(same,same?'filter_enabled':'filter_conflict',{range:boxName(existing)});return;}
  edit(function(){if(has(args.sheet))sh.SetActive();
    var range=sh.GetRange(boxName(target));
    // 当前 SDK 的无参数 SetAutoFilter 在新建后还会按未定义的列号清条件。
    if(ws.autoFilters&&typeof ws.autoFilters.addAutoFilter==='function'&&range.range&&typeof range._checkProtection==='function'){
      if(!range._checkProtection())return {refused:'not_filtered'};
      ws.autoFilters.addAutoFilter(null,range.range.bbox);
    }else range.SetAutoFilter();
    var current=ws.AutoFilter&&ws.AutoFilter.Ref;
    return current?{range:boxName(current)}:{refused:'not_filtered'};},'filter_enabled');
  return;
}
var kc=columnIn(ws,box,args.column);if(kc<0){reply(false,'no_column',{column:args.column});return;}
if(kc<box.c1||kc>box.c2){reply(false,'outside_range',{column:args.column,range:boxName(box)});return;}
if(box.r2<=box.r1){reply(false,'too_few_rows',{range:boxName(box)});return;}
var field=kc-box.c1+1,values=args.values||[];
edit(function(){if(has(args.sheet))sh.SetActive();var g=sh.GetRange(boxName(box));
  if(values.length)g.SetAutoFilter(field,values.map(String),'xlFilterValues');
  else if(has(args.top))g.SetAutoFilter(field,String(args.top),'xlTop10Items');
  else if(has(args.bottom))g.SetAutoFilter(field,String(args.bottom),'xlBottom10Items');
  else g.SetAutoFilter(field,String(args.condition).trim());
  var now=ws.AutoFilter&&ws.AutoFilter.Ref,hidden=0,rows=0;if(!now)return {refused:'not_filtered'};
  for(var r=now.r1+1;r<=now.r2;r++){rows++;if(ws.getRowHidden(r))hidden++;}
  return {sheet:ws.getName(),range:boxName(now),column:letterOf(kc),rows:rows,shown:rows-hidden,hidden:hidden};},'filtered');
