var sh=sheetOf(args.sheet);if(!sh){reply(false,'no_sheet',{sheet:args.sheet});return;}
edit(function(){
  if(has(args.sheet))sh.SetActive();
  var rows=+args.rows||0,cols=+(has(args.cols)?args.cols:args.columns)||0;
  if(bool(args.unfreeze))rows=cols=0;
  var panes=typeof sh.GetFreezePanes==='function'?sh.GetFreezePanes():null;
  var method=!rows&&!cols?'Unfreeze':!cols?'FreezeRows':!rows?'FreezeColumns':'FreezeAt';
  if(!panes||typeof panes[method]!=='function')return {refused:'freeze_unavailable'};
  if(!rows&&!cols)panes.Unfreeze();
  else if(!cols)panes.FreezeRows(rows);
  else if(!rows)panes.FreezeColumns(cols);
  // FreezeAt 冻结直到传入范围的右下角（含该格）。
  else panes.FreezeAt(sh.GetRange(name(rows-1,cols-1)));
  return {sheet:sh.GetName(),rows:rows,cols:cols,columns:cols};
},'frozen');
