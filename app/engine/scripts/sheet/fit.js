// Column widths to fit what is in the range's rows only (ApiRange.AutoFit measures whole
// columns, so a title above a table widened its first column: the worksheet view's own fit
// takes the rows), then a character and a half more: a width the view finds just enough
// printed dates as ######## (measured 2026-12-05), and numbers ran into the right line (the
// aesthetic acceptance report asked for 1.3-1.5, 2026-12-06). A column that would grow wider
// than about 50 characters stays at 50 and wraps its text instead, and a row whose long text
// wraps there goes back to the automatic height (a row height set by cells.format would cut
// the second line off). A column the fit left at the sheet's default has no width of its own
// (-1), so it is read from the view rather than set to 0. The view's fit opens no undo step
// of its own inside edit()'s transaction.
var sh=sheetOf(args.sheet);if(!sh){reply(false,'no_sheet',{sheet:args.sheet});return;}
var ws=sh.worksheet,box=has(args.range)?area(args.range):usedOf(ws);if(!box){reply(false,'bad_address',{range:args.range});return;}
edit(function(){if(has(args.sheet))sh.SetActive();
  var view=ws.workbook&&ws.workbook.oApi&&ws.workbook.oApi.wb&&ws.workbook.oApi.wb.getWorksheet(ws.getIndex());
  if(view&&typeof view._autoFitColumnsWidth==='function'&&window.Asc&&Asc.Range)view._autoFitColumnsWidth([new Asc.Range(box.c1,box.r1,box.c2,box.r2)]);
  else sh.GetRange(boxName(box)).AutoFit(false,true);
  var capped=[],tall={};
  for(var c=box.c1;c<=box.c2;c++){var w=ws.getColWidth(c);
    if(!(w>0)&&view&&typeof ws.charCountToModelColWidth==='function')w=ws.charCountToModelColWidth(view.getColumnWidthInSymbols(c));
    if(!(w>0))continue;
    var label=valueAt(ws,box.r1,c);
    // 给千分位、货币符号和公式重算后的大数留出空间，不依赖当前缓存值的宽度。
    var amount=/金额|单价|营收|销售额|利润|毛利|成本|预算|收入|费用|余额|MRR|ARR|KPI|[¥￥]/i.test(label);
    var width=Math.max(w+(amount||w>=12?3:1.5),amount?18:0);
    if(width>50){sh.SetColumnWidth(c,50);
    sh.GetRange(name(box.r1,c)+':'+name(box.r2,c)).SetWrap(true);capped.push(letterOf(c));
      for(var r=box.r1;r<=box.r2;r++){var text=valueAt(ws,r,c),shown=0;for(var k=0;k<text.length;k++)shown+=text.charCodeAt(k)>=0x2E80?2:1;
        if(shown>48&&ws.getRowCustomHeight(r))tall[r]=true;}}else sh.SetColumnWidth(c,width);}
  var grown=[];for(var tr in tall){ws.setRowBestFit(true,AscCommonExcel.oDefaultMetrics.RowHeight,+tr,+tr);grown.push(+tr+1);}
  return {range:boxName(box),columns:box.c2-box.c1+1,capped:capped,rowsAuto:grown};},'fitted');
