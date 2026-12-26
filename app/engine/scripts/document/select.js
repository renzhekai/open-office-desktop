var a=args;
if(has(a.find)){var f=B.GetDocument().Search(String(a.find),true);if(!f||!f.length){reply(false,'not_found',{find:a.find});return;}
  f[0].Select();reply(true,'selected',{what:'text'});return;}
if(has(a.paragraph)){var ps=kinds('paragraph'),p=ps[+a.paragraph-1];if(!p){reply(false,'no_paragraph',{paragraph:+a.paragraph,paragraphs:ps.length});return;}
  p.Select();reply(true,'selected',{what:'paragraph',paragraph:+a.paragraph});return;}
var tables=kinds('table'),e=tables[+a.table-1];if(!e){reply(false,'no_table',{table:+a.table,tables:tables.length});return;}
var r=+(a.row||1),c=+(a.column||1);
if(r>e.GetRowsCount()||c>e.GetRow(r-1).GetCellsCount()){reply(false,'no_cell',{table:+a.table,row:r,column:c});return;}
var range=e.GetRow(r-1).GetCell(c-1).GetContent().GetRange();if(range)range.Select();
reply(true,'selected',{what:'cell',table:+a.table,row:r,column:c});
