// Helpers for the structure and style commands. Built on the editor's document
// builder API (AscBuilder: the API of its macros and plugins). Changes run the way
// the editor runs a plugin command: runBuilderScript opens one undoable action,
// _afterEvalCommand recalculates and redraws, onEndBuilderScript closes it.
var blocks=function(){var d=B.GetDocument(),n=d.GetElementsCount(),out=[];for(var i=0;i<n;i++)out.push(d.GetElement(i));return out;};
var kinds=function(kind){var all=blocks(),out=[];for(var i=0;i<all.length;i++)if(all[i].GetClassType()===kind)out.push(all[i]);return out;};
var span=function(spec,count){var s=String(spec===undefined||spec===null?'all':spec).replace(/\s+/g,'');
  var out=[];if(s===''||s==='all'){for(var i=0;i<count;i++)out.push(i);return out;}
  var parts=s.split(',');for(var j=0;j<parts.length;j++){var m=/^(\d+)(?:-(\d+))?$/.exec(parts[j]);if(!m)return null;
    var a=+m[1],b=m[2]?+m[2]:a;if(a<1||b<a||b>count)return null;for(var k=a;k<=b;k++)if(out.indexOf(k-1)<0)out.push(k-1);}
  return out;};
var cellText=function(cell){return String(cell.GetContent().GetText({})||'').replace(/\r\n?/g,'\n').replace(/[\t\n]+$/,'');};
var hexOf=function(c){var x=function(v){v=(v|0).toString(16).toUpperCase();return v.length<2?'0'+v:v;};return '#'+x(c.r)+x(c.g)+x(c.b);};
var looks=function(range){var o={};if(!range)return o;try{var t=range.private_GetTextPr();
  if(t.Bold)o.bold=true;if(t.Italic)o.italic=true;if(t.Underline)o.underline=true;if(t.FontSize!==undefined)o.size=t.FontSize;
  if(t.Color&&!t.Color.Auto){var h=hexOf(t.Color);if(h!=='#000000')o.color=h;}if(t.HighLight&&t.HighLight!==-1)o.highlight=true;}catch(x){}return o;};
var paraLayout=function(p,a){var pr=p.GetParaPr();
  if(has(a.firstLineIndentChars)){var pt=a.fontSize||(looks(p.GetRange()).size||11);
    pr.SetIndFirstLine(Math.round(20*pt*a.firstLineIndentChars));}
  if(has(a.lineSpacingPt))pr.SetSpacingLine(Math.round(20*(+a.lineSpacingPt)),'exact');
  else if(has(a.lineHeight))pr.SetSpacingLine(Math.round(240*(+a.lineHeight)),'auto');
  if(has(a.spaceBefore))pr.SetSpacingBefore(Math.round(20*(+a.spaceBefore)),false);
  if(has(a.spaceAfter))pr.SetSpacingAfter(Math.round(20*(+a.spaceAfter)),false);};
var textFormat=function(range,a){if(!range)return 0;var n=0;
  if(has(a.font)){range.SetFontFamily(a.font);n++;}
  if(has(a.bold)){range.SetBold(bool(a.bold));n++;}
  if(has(a.italic)){range.SetItalic(bool(a.italic));n++;}
  if(has(a.underline)){range.SetUnderline(bool(a.underline));n++;}
  if(has(a.fontSize)){range.SetFontSize(Math.round(2*(+a.fontSize)));n++;}
  if(has(a.color)){var c=rgb(a.color);range.SetColor(c[0],c[1],c[2]);n++;}
  if(has(a.highlight)){range.SetHighlight(a.highlight);n++;}
  return n;};
var alignOf=function(v){return v==='justify'?'both':v;};
var eachCell=function(tables,visit){
  for(var t=0;t<tables.length;t++)for(var i=0;i<tables[t].GetRowsCount();i++){
    var row=tables[t].GetRow(i);
    for(var j=0;j<row.GetCellsCount();j++)visit(row.GetCell(j),i);
  }
};
var formatCell=function(cell,a){
  var content=cell.GetContent();
  textFormat(content.GetRange(),a);
  var ps=content.GetAllParagraphs()||[];
  for(var j=0;j<ps.length;j++){
    if(has(a.align))ps[j].SetJc(alignOf(a.align));
    paraLayout(ps[j],a);
  }
};
if(!B){reply(false,'editor_not_ready',null);return;}
// 与本机 asc_putPageColor 使用同一文档模型，沿用当前粘贴/页面设置的撤销记录。
function pageColor(hex){
  if(!hex)return;
  try{
    var doc=B.GetDocument();
    if(logic.IsSelectionLocked&&logic.IsSelectionLocked(AscCommon.changestype_Document_Settings))return;
    if(hex==='none'){
      logic.setBackgroundColor(null,null);
      if(logic.Redraw)logic.Redraw();
      return;
    }
    var c=rgb(hex);
    if(typeof doc.SetPageColor==='function')doc.SetPageColor(B.CreateRGBColor(c[0],c[1],c[2]));
    else if(logic.setBackgroundColor&&window.AscCommonWord&&AscCommonWord.CDocumentColor)
      logic.setBackgroundColor(new AscCommonWord.CDocumentColor(c[0],c[1],c[2],false),null);
    else return;
    if(logic.Redraw)logic.Redraw();
  }catch(ignored){}
}
