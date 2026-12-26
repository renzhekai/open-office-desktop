var doc=B.GetDocument(),at=doc.GetElementsCount();
if(args.position!=='end'){
  var p=logic.GetCurrentParagraph();
  if(logic.IsSelectionUse()){
    var range=doc.GetRangeBySelect(),ps=range&&range.GetAllParagraphs();
    if(ps&&ps.length)p=ps[ps.length-1].Paragraph;
  }
  // 单元格内光标取其所在的顶层表，避免把单元格内的段号当作正文段号。
  var path=p&&p.GetDocumentPositionFromObject(),root=path&&path[0];
  if(!root||root.Class!==logic||root.Position<0||root.Position>=at){reply(false,'no_position',null);return;}
  at=root.Position+1;
}
edit(function(){
  var type=args.type==='barHorizontal'?'horizontalBar':args.type==='line'?'lineNormal':args.type;
  var round=type==='pie'||type==='doughnut',column=logic.GetColumnSize&&logic.GetColumnSize();
  var width=Math.round(Math.min(165,column&&column.W>0?column.W:160)*36000),height=Math.round(width*0.55);
  var values=args.series.map(function(s){return s.values;}),names=args.series.map(function(s){return s.name;});
  var chart=B.CreateChart(type,values,names,args.categories,width,height,2);
  if(!chart)throw new Error('当前引擎无法创建此图表');
  var colors=args.colors||logic.openOfficeChartColors||args.defaultColors;
  function fill(hex){var c=rgb(hex);return B.CreateSolidFill(B.CreateRGBColor(c[0],c[1],c[2]));}
  var none=B.CreateStroke(0,B.CreateNoFill());
  chart.SetTitle(args.title,24,true);
  chart.SetLegendPos(round||names.length>1?'bottom':'none');
  chart.SetFill(B.CreateNoFill());
  chart.SetOutLine(none);
  chart.SetPlotAreaFill(B.CreateNoFill());
  chart.SetPlotAreaOutLine(none);
  if(!round){
    chart.SetMajorVerticalGridlines(none);
    chart.SetMajorHorizontalGridlines(B.CreateStroke(4763,fill('#E2E8F0')));
  }
  for(var i=0;i<names.length;i++){
    var tone=fill(colors[i%colors.length]);
    if(type!=='lineNormal')chart.SetSeriesFill(tone,i,false);
    chart.SetSeriesOutLine(type==='lineNormal'?B.CreateStroke(25400,tone):none,i,false);
    if(round)for(var k=0;k<args.categories.length;k++)
      chart.SetDataPointFill(fill(colors[k%colors.length]),i,k,false);
  }
  var paragraph=B.CreateParagraph();
  paragraph.SetJc('center');
  if(!paragraph.AddDrawing(chart)||!doc.AddElement(at,paragraph))throw new Error('无法插入图表段落');
  logic.RemoveSelection();
  paragraph.Paragraph.SetThisElementCurrent();
  paragraph.Paragraph.MoveCursorToEndPos(false);
  return {title:args.title,type:args.type,series:names.length,categories:args.categories.length};
},'word_chart_added');
