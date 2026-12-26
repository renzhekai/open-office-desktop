var sh=sheetOf(args.sheet);if(!sh){reply(false,'no_sheet',{sheet:args.sheet});return;}
var box=area(args.range);if(!box){reply(false,'bad_address',{range:args.range});return;}
edit(function(){if(has(args.sheet))sh.SetActive();var fc=sh.GetRange(args.range).GetFormatConditions(),cond=null;
 var ops={greaterThan:'xlGreater',lessThan:'xlLess',between:'xlBetween',equal:'xlEqual',notEqual:'xlNotEqual',greaterOrEqual:'xlGreaterEqual',lessOrEqual:'xlLessEqual'};
 if(bool(args.wholeRow)&&args.rule!=='colorScale'&&args.rule!=='dataBar'){
   var ws=sh.worksheet,ci=-1;
   if(has(args.column))ci=columnIn(ws,{r1:Math.max(0,box.r1-1),c1:box.c1,r2:box.r2,c2:box.c2},args.column);
   if(ci<0||ci<box.c1||ci>box.c2){
     ci=box.c1;
     for(var cc=box.c2;cc>=box.c1;cc--){var foundNum=false;for(var rr=box.r1;rr<=box.r2;rr++)if(numeric(valueAt(ws,rr,cc))){foundNum=true;break;}if(foundNum){ci=cc;break;}}
   }
   var L=letterOf(ci),r1=box.r1+1,r2=box.r2+1,ref='$'+L+r1,expr='';
   var lit=function(v){return numeric(String(v))?String(v):'"'+String(v).replace(/"/g,'""')+'"';};
   if(args.rule==='greaterThan')expr='='+ref+'>'+args.value;
   else if(args.rule==='lessThan')expr='='+ref+'<'+args.value;
   else if(args.rule==='greaterOrEqual')expr='='+ref+'>='+args.value;
   else if(args.rule==='lessOrEqual')expr='='+ref+'<='+args.value;
   else if(args.rule==='equal')expr='='+ref+'='+lit(args.value);
   else if(args.rule==='notEqual')expr='='+ref+'<>'+lit(args.value);
   else if(args.rule==='between')expr='=AND('+ref+'>='+args.value+','+ref+'<='+args.value2+')';
   else if(args.rule==='textContains')expr='=ISNUMBER(SEARCH("'+String(args.value).replace(/"/g,'""')+'",'+ref+'))';
   else if(args.rule==='top10'){var k=Math.max(1,+args.value||1);expr=k===1?'='+ref+'=MAX($'+L+'$'+r1+':$'+L+'$'+r2+')':'='+ref+'>=LARGE($'+L+'$'+r1+':$'+L+'$'+r2+','+k+')';}
   if(expr)cond=fc.Add('xlExpression',undefined,expr);
 }else if(ops[args.rule])cond=fc.Add('xlCellValue',ops[args.rule],args.value,args.value2);
 else if(args.rule==='textContains')cond=fc.Add('xlTextString',undefined,args.value);
 else if(args.rule==='top10'){cond=fc.AddTop10();if(has(args.value)&&cond&&typeof cond.SetRank==='function')cond.SetRank(+args.value);}
 else if(args.rule==='colorScale')fc.AddColorScale(args.value==='2'?2:3);else {var bar=fc.AddDatabar();if(bar&&args.fillColor)bar.SetBarColor(color(args.fillColor));}
 function color(v){var x=rgb(v);return C.CreateColorFromRGB(x[0],x[1],x[2]);}
 if(cond&&has(args.fillColor)&&typeof cond.SetFillColor==='function')cond.SetFillColor(color(args.fillColor));
 var f=cond&&typeof cond.GetFont==='function'?cond.GetFont():null;if(f&&has(args.textColor))f.SetColor(color(args.textColor));if(f&&has(args.bold))f.SetBold(bool(args.bold));
 return {sheet:sh.GetName(),range:args.range};},'conditional_format');
