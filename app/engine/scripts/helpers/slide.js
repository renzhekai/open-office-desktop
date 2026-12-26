// Presentations, through the editor's presentation builder API (AscBuilder.Slide.Api).
var S=window.AscBuilder&&AscBuilder.Slide&&AscBuilder.Slide.Api;
if(!S){reply(false,'editor_not_ready',null);return;}
var kindOf=function(shape){try{var ph=shape.GetPlaceholder&&shape.GetPlaceholder();return ph?String(ph.GetType()):'';}catch(x){return '';}};
var isTitle=function(k){return k==='title'||k==='ctrTitle';};
var isBody=function(k){return k==='body'||k==='unknown'||k==='object';};
var linesOf=function(shape){var dc=shape.GetDocContent&&shape.GetDocContent();if(!dc)return [];var out=[];
  for(var i=0;i<dc.GetElementsCount();i++){var e=dc.GetElement(i);if(e&&e.GetText){
    var t=String(e.GetText({Numbering:false})).replace(/[\r\n]+$/,'').replace(/^[\u2022\u00B7\u25AA\u25E6\u25CF\u25A0\u2013\u2014]\s*/,'');
    if(t.trim()!=='')out.push(t);}}return out;};
// 只允许替换空占位符页，无法确认内容时保留原页。
var blankSlide=function(sl){
  try{
    var shapes=sl.GetAllShapes(),notes=sl.GetNotesPage();
    if(notes&&String(notes.GetBodyShapeText()||'').trim())return false;
    if(sl.GetAllDrawings().length!==shapes.length||sl.GetAllTables().length||sl.GetAllCharts().length||
       sl.GetAllImages().length||sl.GetAllOleObjects().length)return false;
    var raw=sl.Slide;
    if(raw&&(raw.cSld.spTree.length!==shapes.length||raw.cSld.Bg||
        (raw.slideComments&&raw.slideComments.comments&&raw.slideComments.comments.length)))return false;
    return shapes.every(function(sh){
      var k=kindOf(sh);
      return (isTitle(k)||k==='subTitle'||isBody(k))&&!linesOf(sh).length;
    });
  }catch(e){return false;}
};
function paintChart(ch,v,count,type,categories){
  function solid(hex){var n=parseInt(hex.slice(1),16);return S.CreateSolidFill(S.CreateRGBColor(n>>16,(n>>8)&255,n&255));}
  var none=S.CreateStroke(0,S.CreateNoFill()),colors=[v.accent,v.accent2,v.accent3];
  if(typeof ch.SetShadow==='function')ch.SetShadow(null);
  if(typeof ch.SetFill==='function')ch.SetFill(S.CreateNoFill());
  if(typeof ch.SetOutLine==='function')ch.SetOutLine(none);
  if(typeof ch.SetPlotAreaFill==='function')ch.SetPlotAreaFill(S.CreateNoFill());
  if(typeof ch.SetPlotAreaOutLine==='function')ch.SetPlotAreaOutLine(none);
  if(typeof ch.SetMajorHorizontalGridlines==='function'&&type!=='pie')
    ch.SetMajorHorizontalGridlines(S.CreateStroke(4763,solid(v.chartGrid)));
  if(type!=='pie'&&ch.SetMajorVerticalGridlines)ch.SetMajorVerticalGridlines(none);
  // 原生图表默认使用浅色主题的深灰轴标签，在深底上不可读。
  if(type!=='pie'&&ch.Chart&&ch.Chart.chart&&ch.Chart.chart.plotArea){
    var plot=ch.Chart.chart.plotArea;
    ch.SetHorAxisLabelsFontSize(26);
    ch.SetVertAxisLabelsFontSize(24);
    [plot.getHorizontalAxis(),plot.getVerticalAxis()].forEach(function(axis){
      if(!axis||!axis.txPr||!axis.txPr.content)return;
      var p=axis.txPr.content.Content[0],pr=p.Pr.Copy();
      if(pr.DefaultRunPr){pr.DefaultRunPr.Unifill=solid(v.muted).UniFill;p.Set_Pr(pr);}
    });
  }
  for(var i=0;i<count;i++){
    if(typeof ch.SetSeriesFill==='function')ch.SetSeriesFill(solid(colors[i%3]),i,false);
    if(ch.SetSeriesOutLine)ch.SetSeriesOutLine(type==='lineNormal'?S.CreateStroke(25400,solid(colors[i%3])):none,i,false);
  }
  var pie=type==='pie';
  if((pie||type==='bar'&&count===1)&&ch.SetDataPointFill){
    if(!categories&&ch.Chart&&ch.Chart.getAllSeries){
      var series=ch.Chart.getAllSeries()[0];categories=series&&series.getNumPts?series.getNumPts().length:0;
    }
    var tones=pie?colors.concat([v.muted,v.dark?v.bodyInk:v.primary]):[v.muted,v.accent,v.accent3,v.accent2];
    for(var k=0;k<categories;k++)ch.SetDataPointFill(solid(tones[k%tones.length]),0,k,false);
  }
  if(ch.SetLegendPos)ch.SetLegendPos(count>1||pie?'bottom':'none');
  if((count>1||pie)&&ch.SetLegendFontSize){
    ch.SetLegendFontSize(22);
    var legend=ch.Chart&&ch.Chart.chart&&ch.Chart.chart.legend;
    if(legend&&legend.txPr&&legend.txPr.content){
      var para=legend.txPr.content.Content[0],pr=para.Pr.Copy();
      if(pr.DefaultRunPr){pr.DefaultRunPr.Unifill=solid(v.bodyInk).UniFill;para.Set_Pr(pr);}
    }
  }
}
function tableHeading(v){return v.coverStyle==='frame'?v.onPrimary:v.dark?v.accent:v.primary;}
function cellSurface(v,r){
  if(r)return r%2?v.canvas:v.cardBg;
  return v.coverStyle==='frame'?v.primary:v.dark?v.cardElevated:v.cardBg;
}
function paintCell(cell,r,rows,v,fill){
  var line=v.dark?v.muted:v.primary;
  cell.SetShd(fill(cellSurface(v,r)));
  // 表格宽度以毫米计，形状描边则以 EMU 计。
  cell.SetCellBorderLeft('none',0,S.CreateNoFill());
  cell.SetCellBorderRight('none',0,S.CreateNoFill());
  cell.SetCellBorderTop(r?'none':'single',r?0:.55,r?S.CreateNoFill():fill(line));
  cell.SetCellBorderBottom('single',r===rows-1 ? .55:r===0 ? .32:.12,fill(!r||r===rows-1?line:v.border));
}
var setLines=function(shape,lines){var dc=shape.GetDocContent();dc.RemoveAllElements();
  var first=dc.GetElementsCount()>0?dc.GetElement(0):null;
  for(var i=0;i<lines.length;i++){if(i===0&&first){first.AddText(String(lines[0]));continue;}var p=S.CreateParagraph();p.AddText(String(lines[i]));dc.Push(p);}};
// 仅重排自动数字页码，保留用户文案和原有文本格式。
function refreshPageLabels(p){
  var total=p.GetSlidesCount(),pad=function(n){return n<10?'0'+n:String(n);};
  for(var i=0;i<total;i++){
    p.GetSlideByIndex(i).GetAllShapes().forEach(function(sh){
      if(!/^oo:[^:]+:pageLabel:/.test(sh.GetName()))return;
      var old=linesOf(sh).join('\n').trim(),next=pad(i+1)+' / '+pad(total);
      if(!/^\d+\s*\/\s*\d+$/.test(old)||old===next)return;
      var para=sh.GetDocContent().GetElement(0),first=true;
      for(var j=0;j<para.GetElementsCount();j++){
        var run=para.GetElement(j);
        if(!run||!run.SetText||!run.GetText||!run.GetText())continue;
        run.SetText(first?next:'');first=false;
      }
    });
  }
}
var current=function(){try{return api.WordControl.m_oLogicDocument.CurPage;}catch(x){return 0;}};
// A slide's parts: its placeholders; on a slide made of plain text boxes (no title placeholder),
// the first box with text is the title and the second the body, the way people read them.
var partsOf=function(slide){var shapes=slide.GetAllShapes(),parts={title:null,subtitle:null,body:null,others:[]},boxes=[];
  shapes.forEach(function(shape){var k=kindOf(shape);var dc=shape.GetDocContent&&shape.GetDocContent();if(!dc)return;
    if(isTitle(k)&&!parts.title)parts.title=shape;else if(k==='subTitle'&&!parts.subtitle)parts.subtitle=shape;
    else if(isBody(k)&&!parts.body)parts.body=shape;else if(!k&&linesOf(shape).length)boxes.push(shape);else parts.others.push(shape);});
  boxes=boxes.filter(function(sh){
    var m=/^oo:[^:]+:(title|splitTitle|subtitle|point):/.exec(sh.GetName());
    if(!m)return true;
    var key=m[1]==='point'?'body':m[1]==='splitTitle'?'title':m[1];
    if(parts[key])return true;
    parts[key]=sh;return false;
  });
  if(!parts.title&&!parts.subtitle&&!parts.body){parts.title=boxes.shift()||null;parts.body=boxes.shift()||null;}
  parts.others=parts.others.concat(boxes);return parts;};
