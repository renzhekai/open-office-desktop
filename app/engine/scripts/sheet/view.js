var sh=sheetOf(args.sheet);if(!sh){reply(false,'no_sheet',{sheet:args.sheet});return;}
edit(function(){
  if(has(args.sheet))sh.SetActive();
  sh.SetDisplayGridlines(bool(args.gridlines));
  if(args.chartColors)sh.worksheet.openOfficeChartColors=args.chartColors;
  return {gridlines:bool(args.gridlines)};
},'sheet_view');
