var a=args,r=B.GetDocument().GetRangeBySelect();
if(!r||!String(r.GetText()||'').replace(/\s+/g,'')){reply(false,'no_selection',null);return;}
var style=null;if(has(a.style)){style=B.GetDocument().GetStyle({heading1:'Heading 1',heading2:'Heading 2',heading3:'Heading 3',normal:'Normal'}[a.style]);
  if(!style){reply(false,'no_style',{style:a.style});return;}}
var ps=r.GetAllParagraphs()||[],tables=[],cells=[],all=blocks();
var whole=logic&&typeof logic.IsSelectedAll==='function'&&logic.IsSelectedAll();
var selection=logic&&logic.Selection,lo=selection&&Math.min(selection.StartPos,selection.EndPos),
    hi=selection&&Math.max(selection.StartPos,selection.EndPos);
for(var j=0;j<all.length;j++){
  if(all[j].GetClassType()!=='table')continue;
  var table=all[j],raw=table.Table;
  if(whole||(j>lo&&j<hi)||(raw&&typeof raw.IsSelectedAll==='function'&&raw.IsSelectedAll())){
    tables.push(table);continue;
  }
  // 部分选中的边界表格只处理选区内的单元格，避免改动整张表。
  var sel=raw&&raw.Selection;
  if((j===lo||j===hi)&&sel&&sel.Use&&Array.isArray(sel.Data)){
    sel.Data.forEach(function(pos){
      if(!pos||!Number.isInteger(pos.Row)||!Number.isInteger(pos.Cell)||pos.Row<0||pos.Row>=table.GetRowsCount())return;
      var row=table.GetRow(pos.Row);
      if(pos.Cell>=0&&pos.Cell<row.GetCellsCount())cells.push(row.GetCell(pos.Cell));
    });
  }
}
edit(function(){
  textFormat(r,a);
  for(var i=0;i<ps.length;i++){
    if(style)ps[i].SetStyle(style);
    if(has(a.align))ps[i].SetJc(alignOf(a.align));
    textFormat(ps[i].GetRange(),a);
    paraLayout(ps[i],a);
  }
  eachCell(tables,function(cell){formatCell(cell,a);});
  cells.forEach(function(cell){formatCell(cell,a);});
  return{selection:true};},'formatted');
