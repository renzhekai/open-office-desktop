var a=args,t=+a.table,tables=kinds('table'),e=tables[t-1];
if(!e){reply(false,'no_table',{table:t,tables:tables.length});return;}
var rows=span(a.rows,e.GetRowsCount());if(!rows||!rows.length){reply(false,'bad_range',{what:'rows'});return;}
var targets=[];for(var i=0;i<rows.length;i++){var row=e.GetRow(rows[i]),cols=span(a.columns,row.GetCellsCount());
  if(!cols){reply(false,'bad_range',{what:'columns'});return;}for(var j=0;j<cols.length;j++)targets.push(row.GetCell(cols[j]));}
if(!targets.length){reply(false,'bad_range',{what:'columns'});return;}
edit(function(){for(var i=0;i<targets.length;i++){var cell=targets[i],content=cell.GetContent();
    textFormat(content.GetRange(),a);
    if(has(a.align))for(var q=0;q<content.GetElementsCount();q++){var el=content.GetElement(q);if(el.GetClassType()==='paragraph')el.SetJc(alignOf(a.align));}
    if(has(a.fill)){if(a.fill==='none')cell.SetShd('nil',255,255,255,true);else{var f=rgb(a.fill);cell.SetShd('clear',f[0],f[1],f[2],false);}}}
  return{table:t,cells:targets.length};},'formatted');
