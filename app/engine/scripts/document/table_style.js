var a=args,t=+a.table||1,tables=B.GetDocument().GetAllTables(),tbl=tables[t-1];
if(!tbl){reply(false,'no_table',{table:t,tables:tables.length});return;}
var widths=a.columnWidths;
if(typeof widths==='string')widths=widths.split(',');
var rows=tbl.GetRowsCount(),cells=0;
for(var r=0;r<rows;r++){
  var count=tbl.GetRow(r).GetCellsCount();
  if(widths&&widths.length!==count){reply(false,'width_mismatch',{row:r+1,columns:count});return;}
  cells+=count;
}
edit(function(){
  var preset=a.preset,three=preset==='threeLine',grid=preset==='grid'||(!preset&&a.borderColor);
  var color=rgb(a.borderColor||'#334155'),tpr=tbl;
  if(preset||a.borderColor){
    ['Top','Bottom','Left','Right','InsideH','InsideV'].forEach(function(side){
      var on=grid||(three&&(side==='Top'||side==='Bottom'));
      tpr['SetTableBorder'+side](on?'single':'none',on?(three?12:4):0,0,color[0],color[1],color[2]);
    });
  }
  if(widths){tbl.SetTableLayout('fixed');tbl.SetWidth('percent',100);}
  var header=a.headerFill||(preset==='zebra'||grid?'#E2E8F0':'none');
  var stripe=a.stripeFill||(preset==='zebra'?'#F1F5F9':'none');
  for(var i=0;i<rows;i++){
    var row=tbl.GetRow(i);
    for(var j=0;j<row.GetCellsCount();j++){
      var cell=row.GetCell(j);
      if(widths)cell.SetWidth('percent',+widths[j]);
      if(preset||(i===0?a.headerFill:a.stripeFill)){
        var fill=i===0?header:(i%2===0?stripe:'none');
        if(fill==='none')cell.SetShd('nil',0,0,0);
        else{var c=rgb(fill);cell.SetShd('clear',c[0],c[1],c[2]);}
      }
      // HTML 粘贴的单元格有独立网格线，会覆盖表级边框。
      if(preset){
        ['Top','Bottom','Left','Right'].forEach(function(side){
          var outer=three&&((side==='Top'&&i===0)||(side==='Bottom'&&i===rows-1));
          var rule=(three||preset==='minimal')&&i===0&&side==='Bottom';
          var size=outer?12:rule?6:grid?4:0;
          cell['SetCellBorder'+side](size?'single':'none',size,0,color[0],color[1],color[2]);
        });
      }
      if(i===0&&preset){
        var content=cell.GetContent();
        for(var k=0;k<content.GetElementsCount();k++){
          var p=content.GetElement(k);
          if(p.GetClassType()==='paragraph'){p.SetBold(true);p.SetJc('center');}
        }
      }
    }
  }
  return {table:t,cells:cells};
},'formatted');
