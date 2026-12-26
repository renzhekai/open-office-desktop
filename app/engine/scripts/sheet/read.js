var ws=has(args.sheet)?api.wbModel.getWorksheetByName(String(args.sheet)):api.wbModel.getActiveWs(),sheets=[];
if(!ws){reply(false,'no_sheet',{sheet:args.sheet});return;}
for(var i=0;i<api.wbModel.getWorksheetCount();i++)sheets.push(api.wbModel.getWorksheet(i).getName());
var used=usedOf(ws);
var box=has(args.range)?area(args.range):used;if(!box){reply(false,'bad_address',{range:args.range});return;}
var r2=Math.min(box.r2,box.r1+59),c2=Math.min(box.c2,box.c1+25),rows=[],formulas={},styles={};
for(var r=box.r1;r<=r2;r++){var row=[];for(var c=box.c1;c<=c2;c++){var cell=ws.getCell3(r,c),v=cell.getValue(),f=cell.getFormula();
    row.push(v);if(f)formulas[name(r,c)]='='+f;
    try{var g=ws.getRange3(r,c,r,c),font=g.getFont(),fill=g.getFill(),o={};
      if(font&&font.getBold&&font.getBold())o.bold=true;var bg=fill&&fill.bg?fill.bg():null;if(bg&&bg.rgb!==undefined&&(bg.rgb&0xFFFFFF)!==0xFFFFFF)o.fill=hexOfRgb(bg.rgb);
      var bd=g.getBorderFull(),side=function(s){return !!(s&&s.isEmpty&&!s.isEmpty());};if(bd&&side(bd.l)&&side(bd.r)&&side(bd.t)&&side(bd.b))o.border=true;
      if(o.bold||o.fill||o.border)styles[name(r,c)]=o;}catch(x){}}
  rows.push(row);}
var sel=null;try{var last=ws.selectionRange.getLast();sel=name(last.r1,last.c1)+(last.r2!==last.r1||last.c2!==last.c1?':'+name(last.r2,last.c2):'');}catch(x){}
var hidden=[];for(var h=box.r1;h<=r2;h++)if(ws.getRowHidden(h))hidden.push(h+1);
var widths={};for(var wc=box.c1;wc<=c2;wc++){var cw=ws.getColWidth(wc);if(cw>0)widths[letterOf(wc)]=Math.round(cw*10)/10;}
var charts=[];try{var all=C.GetSheet(ws.getName()).GetAllCharts();for(var k=0;k<all.length&&k<20;k++){var t=null;try{t=all[k].GetTitle();}catch(x){}
  charts.push({title:t?String(t).trim().slice(0,100):'',type:String(all[k].GetChartType?all[k].GetChartType():'')});}}catch(x){}
var filter=null;if(ws.AutoFilter&&ws.AutoFilter.Ref){var fr=ws.AutoFilter.Ref,off=0;for(var q=fr.r1+1;q<=fr.r2;q++)if(ws.getRowHidden(q))off++;
  filter={range:boxName(fr),hiddenRows:off};}
reply(true,'sheet',{sheet:ws.getName(),active:api.wbModel.getActiveWs().getName(),sheets:sheets,range:name(box.r1,box.c1)+':'+name(r2,c2),
  used:name(used.r1,used.c1)+':'+name(used.r2,used.c2),rows:rows,formulas:formulas,styles:styles,selection:sel,hiddenRows:hidden,
  charts:charts,filter:filter,widths:widths,truncated:r2<box.r2||c2<box.c2});
