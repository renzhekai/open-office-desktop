var sh=sheetOf(args.sheet);if(!sh){reply(false,'no_sheet',null);return;}
var ws=sh.worksheet,box=usedOf(ws),g=columnIn(ws,box,args.groupBy),v=columnIn(ws,box,args.valueColumn);
if(g<box.c1||g>box.c2||v<box.c1||v>box.c2||box.r2<1){reply(false,'invalid_source',null);return;}
var target=args.targetSheet||'分组汇总';if(!sheetName(target)||C.GetSheet(target)){reply(false,'invalid_target',null);return;}
var groups=[],seen=Object.create(null);for(var r=1;r<=box.r2;r++){var key=valueAt(ws,r,g);if(key!==''&&!seen[key]){seen[key]=true;groups.push(key);}}
if(!groups.length){reply(false,'empty_source',null);return;}
// A pivot table takes the block of named columns around the two, not notes beside the table: every column needs a name.
var src={r1:0,r2:box.r2,c1:Math.min(g,v),c2:Math.max(g,v)},named=function(c){return valueAt(ws,0,c)!=='';};
if(args.mode==='pivot'){for(var c=src.c1;c<=src.c2;c++)if(!named(c)){reply(false,'pivot_failed',null);return;}
  while(src.c1>box.c1&&named(src.c1-1))src.c1--;while(src.c2<box.c2&&named(src.c2+1))src.c2++;
  while(src.r2>1&&valueAt(ws,src.r2,g)===''&&valueAt(ws,src.r2,v)==='')src.r2--;}
edit(function(){var ref="'"+sh.GetName().replace(/'/g,"''")+"'!";
if(args.mode==='pivot'){var pivot=C.InsertPivotNewWorksheet(sh.GetRange(boxName(src)),target);
  if(!pivot)return {refused:'pivot_failed'};
  pivot.AddFields({rows:[g-src.c1+1]});var field=pivot.AddDataField(v-src.c1+1);
  if(!field)return {refused:'pivot_failed'};
  if(args.agg==='count'||args.agg==='average')field.SetFunction(args.agg==='count'?'Count':'Average');
  return {sheet:target};}
C.AddSheet(target);var out=C.GetSheet(target);out.GetRange('A1').SetValue(args.groupBy);out.GetRange('B1').SetValue(args.valueColumn);
var gr=ref+letterOf(g)+'2:'+letterOf(g)+(box.r2+1),vr=ref+letterOf(v)+'2:'+letterOf(v)+(box.r2+1);
for(var i=0;i<groups.length;i++){var n=i+2;out.GetRange('A'+n).SetValue(keepText(groups[i]));out.GetRange('B'+n).SetValue('='+ (args.agg==='count'?'COUNTIF':args.agg==='average'?'AVERAGEIF':'SUMIF')+'('+gr+',A'+n+(args.agg==='count'?'':','+vr)+')');}
var h=out.GetRange('A1:B1');h.SetBold(true);h.SetFillColor(C.CreateColorFromRGB(40,57,78));h.SetFontColor(C.CreateColorFromRGB(255,255,255));out.SetColumnWidth(0,24);out.SetColumnWidth(1,24);out.SetActive();return {sheet:target,groups:groups.length};},'summary_created');
