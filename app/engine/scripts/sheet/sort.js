// Sorting rows by one column (ApiRange.SetSort, the way 数据 > 排序 does); a header row stays on top.
var sh=sheetOf(args.sheet);if(!sh){reply(false,'no_sheet',{sheet:args.sheet});return;}
var ws=sh.worksheet,box=rangeOf(ws,args.range);if(!box){reply(false,'bad_address',{range:args.range});return;}
if(has(args.keys)){
 var items=Array.isArray(args.keys)?args.keys:String(args.keys).split(','), cols=[];
 for(var j=0;j<items.length;j++){var p=String(items[j]).trim().split(':'),c=columnIn(ws,box,p[0]);if(c<box.c1||c>box.c2){reply(false,'no_column',{column:p[0]});return;}cols.push({c:c,order:p[1]==='desc'?'xlDescending':'xlAscending'});}
 var head=headerOf(ws,box,has(args.hasHeader)?args.hasHeader:args.header);
 edit(function(){if(has(args.sheet))sh.SetActive();var range=sh.GetRange(boxName(box));function sort(part){var a=[];part.forEach(function(k){a.push(name(box.r1,k.c),k.order);});while(a.length<6)a.push(null);a.push(head?'xlYes':'xlNo','xlSortColumns');range.SetSort.apply(range,a);}
 if(cols.length>3)sort(cols.slice(3));sort(cols.slice(0,3));return {sheet:ws.getName(),range:boxName(box),keys:items.join(', '),rows:box.r2-box.r1+(head?0:1)};},'sorted');return;
}
var kc=columnIn(ws,box,args.by);if(kc<0){reply(false,'no_column',{by:args.by});return;}
if(kc<box.c1||kc>box.c2){reply(false,'outside_range',{by:args.by,range:boxName(box)});return;}
var header=headerOf(ws,box,has(args.hasHeader)?args.hasHeader:args.header),top=box.r1+(header?1:0),desc=args.order==='desc';
if(box.r2-top<1){reply(false,'too_few_rows',{range:boxName(box)});return;}
edit(function(){if(has(args.sheet))sh.SetActive();
  sh.GetRange(boxName(box)).SetSort(name(box.r1,kc),desc?'xlDescending':'xlAscending',null,null,null,null,header?'xlYes':'xlNo');
  var keys=[];for(var r=top;r<=box.r2;r++)keys.push(valueAt(ws,r,kc));
  if(keys.every(numeric))for(var i=1;i<keys.length;i++)if(desc?Number(keys[i])>Number(keys[i-1]):Number(keys[i])<Number(keys[i-1]))return {refused:'not_sorted',range:boxName(box)};
  return {sheet:ws.getName(),range:boxName(box),by:letterOf(kc),order:desc?'desc':'asc',header:header,rows:box.r2-top+1,first:keys.slice(0,5)};},'sorted');
