// Printing scaled so all the columns fit `pagesWide` pages across (1 by default), as many pages
// down as it takes; 0 back to 100%. Through the worksheet view, the way 页面设置 > 缩放 does
// (setPrintScale; fitToHeight is 1 unless set, which would squeeze a long table onto one page).
var sh=sheetOf(args.sheet);if(!sh){reply(false,'no_sheet',{sheet:args.sheet});return;}
var ws=sh.worksheet,pages=has(args.pagesWide)?+args.pagesWide:1;
var view=ws.workbook&&ws.workbook.oApi&&ws.workbook.oApi.wb&&ws.workbook.oApi.wb.getWorksheet(ws.getIndex());
if(!view||typeof view.setPrintScale!=='function'){reply(false,'editor_not_ready',null);return;}
edit(function(){if(has(args.sheet))sh.SetActive();
  if(has(args.landscape))sh.SetPageOrientation(bool(args.landscape)?'xlLandscape':'xlPortrait');
  view.setPrintScale(pages,0,100);
  var setup=ws.PagePrintOptions.pageSetup;
  return {sheet:sh.GetName(),pagesWide:setup.asc_getFitToWidth(),pagesTall:setup.asc_getFitToHeight(),scale:setup.asc_getScale()};},'print_fit');
