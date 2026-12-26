// 默认在已用区域下方左对齐，右置时沿用原来的起点。后续图表避开已有图形。
// A single series needs no legend; a pie's legend names its slices.
var sh=sheetOf(args.sheet);if(!sh){reply(false,'no_sheet',{sheet:args.sheet});return;}
var ws=sh.worksheet,areas=String(args.range||'').split(',').map(function(t){return area(t.trim());});
if(!areas.length||areas.some(function(b){return !b;})){reply(false,'bad_address',{range:args.range});return;}
var types={column:'ColumnClustered',bar:'BarClustered',line:'LineMarkers',pie:'Pie',doughnut:'Doughnut',area:'Area',scatter:'XYScatter'};
var kind=has(args.type)?args.type:'column',type=types[kind];if(!type){reply(false,'bad_chart_type',{type:args.type});return;}
var all={r1:1e9,c1:1e9,r2:-1,c2:-1};areas.forEach(function(b){all.r1=Math.min(all.r1,b.r1);all.c1=Math.min(all.c1,b.c1);all.r2=Math.max(all.r2,b.r2);all.c2=Math.max(all.c2,b.c2);});
if(all.r2===all.r1&&all.c2===all.c1){reply(false,'too_few_cells',{range:args.range});return;}
// B-134-2：图表数据区没有有效数值（空白或全是公式错误）时拒绝插空图。
var validNums=0;
for(var ai=0;ai<areas.length;ai++){var ab=areas[ai];
  for(var rr=ab.r1;rr<=ab.r2&&validNums===0;rr++)for(var cc=ab.c1;cc<=ab.c2;cc++){
    var cv=valueAt(ws,rr,cc).trim();if(numeric(cv)&&cv.charAt(0)!=='#'){validNums++;break;}}}
if(validNums===0){reply(false,'chart_no_data',{range:args.range});return;}
var quote="'"+ws.getName().replace(/'/g,"''")+"'!",abs=function(b){return '$'+letterOf(b.c1)+'$'+(b.r1+1)+':$'+letterOf(b.c2)+'$'+(b.r2+1);};
var ref=areas.map(function(b){return quote+abs(b);}).join(',');
var inRows=areas.length===1&&(all.c2-all.c1)>(all.r2-all.r1);
// 以真实单元格宽度（毫米）计算并排所需空间。单锚点图形在调列宽后 to 可能过时。
var used=usedOf(ws),right=args.placement==='right',metrics=AscCommonExcel.oDefaultMetrics;
var colWidth=function(c){
  if(ws.getColHidden(c))return 0;
  var width=ws.getColWidth(c);
  return ws.modelColWidthToColWidth(width>0?width:metrics.ColWidthChars)*AscCommon.g_dKoef_pix_to_mm;
};
var nextVisible=function(index,count,max,hidden){
  while(index<max&&(count||hidden(index))){if(!hidden(index))count--;index++;}
  return index;
};
var afterCol=function(c){return nextVisible(c+1,1,16384,function(i){return ws.getColHidden(i);});};
var afterRow=function(r){return nextVisible(r+1,2,1048576,function(i){return ws.getRowHidden(i);});};
var lastCol=Math.max(used.c2,all.c2),lastRow=Math.max(used.r2,all.r2);
var col=right?afterCol(lastCol):0,row=right?all.r1:afterRow(lastRow);
var drawings=ws.Drawings||[],bounds=[],tableWidth=0;
for(var i=0;i<=lastCol&&i<16384;i++)tableWidth+=colWidth(i);
for(var i=0;i<drawings.length;i++){
  var d=drawings[i],to=d&&d.to;
  if(!d||!d.from||!to){reply(false,'chart_space',null);return;}
  var actual=d.ext&&d.ext.cx>0&&d.ext.cy>0&&typeof d.calculateModelTo==='function'?d.calculateModelTo():to;
  var edge={c:Math.max(to.col,actual.col),r:Math.max(to.row,actual.row)};
  if(!isFinite(edge.c)||!isFinite(edge.r)||edge.c<d.from.col||edge.r<d.from.row){reply(false,'chart_space',null);return;}
  bounds.push(edge);
}
// 右置一律在数据右侧。下置优先在表宽内排两张，放不下时移到所有相交图形下方。
var widthMM=Math.min(178,Math.max(120,tableWidth)),pairWidth=0;
if(!right&&tableWidth>=210){
  var before=0;
  for(var c=0;c<=lastCol;c++){
    var gap=colWidth(c);
    if(gap>0)pairWidth=Math.max(pairWidth,Math.min(before,tableWidth-before-gap));
    before+=gap;
    if(before>=tableWidth/2)break;
  }
  if(pairWidth>=105)widthMM=Math.min(150,pairWidth-1);
}
var endColumn=function(start){
  var left=widthMM;
  for(var c=start;c<16384;c++){left-=colWidth(c);if(left<=0)return c;}
  return 16384;
};
bounds.sort(function(a,b){return a.r-b.r;});
for(var i=0;i<bounds.length;i++){
  var edge=bounds[i];
  if(edge.c<col-1&&!ws.getColHidden(col-1))continue;
  var next=afterCol(edge.c);
  if(col>=next)continue;
  var below=afterRow(edge.r);
  if(row>=below)continue;
  if(!right&&endColumn(next)<=lastCol)col=next;
  else {row=below;if(!right)col=0;}
}
var compact=!right&&row<=14&&(kind==='column'||kind==='line'),heightEMU=compact?2380000:3200000;
var remainingMM=heightEMU/36000;
for(var r=row;r<1048576&&remainingMM>0;r++){
  if(ws.getRowHidden(r))continue;
  var height=ws.getRowHeight(r);
  remainingMM-=AscCommonExcel.convertPtToPx(height>0?height:metrics.RowHeight)*AscCommon.g_dKoef_pix_to_mm;
}
if(!(remainingMM<=0)||endColumn(col)>=16384){reply(false,'chart_space',null);return;}
var palette=args.colors||args.styleColors||ws.openOfficeChartColors||args.defaultColors;
edit(function(){if(has(args.sheet))sh.SetActive();
  var chart=sh.AddChart(ref,inRows,type,2,Math.round(widthMM*36000),heightEMU,col,0,row,0);
  if(!chart)return {refused:'no_chart'};
  if(args.styleColors)ws.openOfficeChartColors=args.styleColors;
  var series=chart.GetAllSeries?chart.GetAllSeries().length:0,round=kind==='pie'||kind==='doughnut';
  if(typeof C.CreateNoFill==='function'){
    if(typeof chart.SetFill==='function')chart.SetFill(C.CreateNoFill());
    if(typeof chart.SetPlotAreaFill==='function')chart.SetPlotAreaFill(C.CreateNoFill());
    if(typeof C.CreateStroke==='function'){
      if(typeof chart.SetOutLine==='function')chart.SetOutLine(C.CreateStroke(0,C.CreateNoFill()));
      if(typeof chart.SetPlotAreaOutLine==='function')chart.SetPlotAreaOutLine(C.CreateStroke(0,C.CreateNoFill()));
    }
  }
  if(typeof C.CreateSolidFill==='function'&&typeof C.CreateRGBColor==='function'){
    if(!round&&typeof chart.SetMajorHorizontalGridlines==='function'&&typeof C.CreateStroke==='function')
      chart.SetMajorHorizontalGridlines(C.CreateStroke(6350,C.CreateSolidFill(C.CreateRGBColor(226,232,240))));
    var seriesFill=function(index){var tone=rgb(palette[index%palette.length]);
      return C.CreateSolidFill(C.CreateRGBColor(tone[0],tone[1],tone[2]));};
    for(var j=0;j<series;j++){
      if(typeof chart.SetSeriesFill==='function')chart.SetSeriesFill(seriesFill(j),j,false);
      if(typeof chart.SetSeriesOutLine==='function'&&typeof C.CreateStroke==='function'&&typeof C.CreateNoFill==='function')
        chart.SetSeriesOutLine(kind==='line'?C.CreateStroke(25400,seriesFill(j)):C.CreateStroke(0,C.CreateNoFill()),j,false);
    }
    if(round&&series&&typeof chart.SetDataPointFill==='function'){
      var count=inRows?all.c2-all.c1:all.r2-all.r1;
      for(var k=0;k<Math.min(count,500);k++)chart.SetDataPointFill(seriesFill(k),0,k,false);
    }
  }
  // No title given: one series is named by its header ("销售额"), the way a person would title it.
  var title=has(args.title)?String(args.title):'';
  if(!title&&series===1&&!inRows){var last=areas[areas.length-1],head=valueAt(ws,last.r1,last.c2).trim();if(head&&!numeric(head))title=head;}
  if(title)chart.SetTitle(title,title.length>24?20:24,true);
  chart.SetLegendPos(round?'right':series<=1?'none':'bottom');
  if((round||series>1)&&chart.SetLegendFontSize)chart.SetLegendFontSize(18);
  if(!round&&chart.SetHorAxisLabelsFontSize)chart.SetHorAxisLabelsFontSize(18);
  if(!round&&chart.SetVertAxisLabelsFontSize)chart.SetVertAxisLabelsFontSize(18);
  return {sheet:ws.getName(),type:kind,range:areas.map(boxName).join(','),at:name(row,col),series:series,title:title,charts:sh.GetAllCharts().length};},'chart_added');
