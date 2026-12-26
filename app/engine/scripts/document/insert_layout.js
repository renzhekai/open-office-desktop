                var before=paraIds(), initial=logic.GetCurrentParagraph();
                var container=document.createElement('div');container.innerHTML=h;
                var bodyTexts=new Set(Array.from(container.children).filter(function(e){return e.tagName==='P';}).map(function(e){return e.textContent.trim();}));
                var tables=args.keepRows?B.GetDocument().GetAllTables():[];
                var existing=new Set(tables.map(function(t){return t.GetInternalId();}));
                var sourceTables=Array.from(container.querySelectorAll('table'));
                pasteHtml(h,{},function(){try{
                  if(args.chartColors)logic.openOfficeChartColors=args.chartColors;
                  pageColor(args.pageBackground);
                  if(args.keepRows){
                    var added=B.GetDocument().GetAllTables().filter(function(t){return !existing.has(t.GetInternalId());});
                    // HTML 导入会识别 thead，但不会把 CSS 的 avoid 写成 Word 的 cantSplit/keepNext。
                    if(added.length===sourceTables.length)added.forEach(function(t,index){
                      var src=sourceTables[index];
                      if(!src.rows.length||src.rows.length!==t.GetRowsCount())return;
                      for(var i=0;i<src.rows.length;i++){
                        var row=t.GetRow(i),css=src.rows[i].style;
                        // 导入器直接设置 Pr.TableHeader，桌面保存重放历史时需要一条对应的变更。
                        if(i===0&&src.tHead&&row.Row){
                          var Header=AscDFH.changesFactory[AscDFH.historyitem_TableRow_TableHeader];
                          if(row.Row.Pr.TableHeader&&Header)
                            AscCommon.History.Add(new Header(row.Row,undefined,true));
                          else if(row.Row.SetHeader)row.Row.SetHeader(true);
                        }
                        if((css.breakInside==='avoid'||src.style.breakInside==='avoid')&&row.Row&&row.Row.SetCanSplit)
                          row.Row.SetCanSplit(false);
                        if(i===0&&css.breakAfter==='avoid')for(var c=0;c<row.GetCellsCount();c++)
                          row.GetCell(c).GetContent().GetAllParagraphs().forEach(function(p){p.GetParaPr().SetKeepNext(true);});
                      }
                    });
                  }
                  if(has(args.font)||has(args.fontSize)||has(args.firstLineIndentChars)||has(args.lineHeight)||has(args.lineSpacingPt)||has(args.spaceBefore)||has(args.spaceAfter)){
                    logic.GetAllParagraphs({All:true}).forEach(function(p){
                      if(before[p.GetId()]&&p!==initial)return;
                      var para=B.GetByInternalId(p.GetId());if(!para)return;
                      // 光标段可能混有原文，只有整段为新内容时才改整段。
                      if(p===initial&&pos!=='replaceDocument'&&!bodyTexts.has(String(para.GetText()).trim()))return;
                      textFormat(para.GetRange(),args);paraLayout(para,args);
                    });
                  }
                  done();
                }catch(e){reply(false,'edit_failed',String(e));}})
