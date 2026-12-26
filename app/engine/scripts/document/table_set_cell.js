var t=+args.table,r=+args.row,c=+args.column,text=String(args.text);
edit(function(){var tables=kinds('table'),e=tables[t-1];
  if(!e)return{refused:'no_table',table:t,tables:tables.length};
  if(r>e.GetRowsCount()||c>e.GetRow(r-1).GetCellsCount())return{refused:'no_cell',table:t,row:r,column:c};
  var cell=e.GetRow(r-1).GetCell(c-1),content=cell.GetContent(),first=content.GetElement(0),before=cellText(cell);
  if(before===text.replace(/\r\n?/g,'\n'))return{code:'unchanged',table:t,row:r,column:c};
  var pr=null;try{var run=first.GetElement(0);if(run&&run.GetTextPr)pr=run.GetTextPr();}catch(x){}
  while(content.GetElementsCount()>1)content.RemoveElement(1);
  first.RemoveAllElements();
  var put=function(p,line){var run=B.CreateRun();run.AddText(line);if(pr)run.SetTextPr(pr);p.AddElement(run);};
  var lines=text.replace(/\r\n?/g,'\n').split('\n');put(first,lines[0]);
  for(var i=1;i<lines.length;i++){var np=B.CreateParagraph();put(np,lines[i]);content.Push(np);}
  return{table:t,row:r,column:c,before:before.slice(0,200)};},'cell_set');
