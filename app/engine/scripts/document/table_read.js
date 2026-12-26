var tables=kinds('table'),e=tables[+args.table-1];
if(!e){reply(false,'no_table',{table:+args.table,tables:tables.length});return;}
var rows=[],cells=0,columns=0;
for(var r=0;r<e.GetRowsCount();r++){var row=e.GetRow(r),list=[];columns=Math.max(columns,row.GetCellsCount());
  for(var c=0;c<row.GetCellsCount();c++){var cell=row.GetCell(c),p=cell.GetContent().GetElement(0),info={text:cellText(cell).slice(0,300)};
    if(++cells>2000){info.text='';}
    try{var run=p&&p.GetElement(0),cp=run&&run.Run&&run.Run.Get_CompiledPr&&run.Run.Get_CompiledPr(false);
      if(cp){if(cp.Bold)info.bold=true;if(cp.Italic)info.italic=true;}
      else if(run&&run.GetTextPr){var tp=run.GetTextPr();if(tp.GetBold())info.bold=true;if(tp.GetItalic())info.italic=true;}}catch(x){}
    try{var jc=p&&p.GetJc&&p.GetJc();if(jc&&jc!=='left')info.align=jc==='both'?'justify':jc;}catch(x){}
    try{var sh=cell.Cell&&cell.Cell.Get_Shd&&cell.Cell.Get_Shd();
      if(sh&&sh.Value===Asc.c_oAscShdClear&&sh.Color&&!sh.Color.Auto){var f=hexOf(sh.Color);if(f!=='#FFFFFF')info.fill=f;}}catch(x){}
    list.push(info);}
  rows.push(list);}
reply(true,'table',{table:+args.table,rowsCount:rows.length,columns:columns,rows:rows,truncated:cells>2000});
