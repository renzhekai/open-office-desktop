var all=blocks(),out=[],tp=0,tt=0,cursor=null,curPara=null,curCell=null;
try{if(logic){var cp=logic.GetCurrentParagraph();var ap=cp&&B.GetByInternalId(cp.GetId());
  if(ap){var cc=ap.GetParentTableCell&&ap.GetParentTableCell();if(cc)curCell=cc;else curPara=ap.GetInternalId();}}}catch(x){}
for(var i=0;i<all.length;i++){var e=all[i],k=e.GetClassType();
  if(k==='paragraph'){tp++;if(out.length<400){var st=e.GetStyle(),t=String(e.GetText({Numbering:true})||'').replace(/[\r\n]+$/,'');
      var o={id:'P'+tp,style:st?st.GetName():'',text:t.slice(0,160),length:t.length},lk=t.length?looks(e.GetRange()):{};
      for(var k in lk)o[k]=lk[k];try{var jc=e.GetJc();if(jc&&jc!=='left')o.align=jc==='both'?'justify':jc;}catch(x){}
      try{var prop=e.Paragraph.Get_CompiledPr2(false).ParaPr.Spacing;
        if(typeof prop.Before==='number'&&typeof prop.After==='number')o.spacing=[prop.Before,prop.After];}catch(x){}
      try{var txt=e.GetRange().private_GetTextPr(),fonts=txt.RFonts;
        var font=fonts&&(/[\u3400-\u9fff]/.test(t)?fonts.EastAsia:fonts.Ascii);
        if(font&&font.Name)o.font=font.Name;}catch(x){}
      out.push(o);}
    if(curPara&&e.GetInternalId()===curPara)cursor={paragraph:tp};}
  else if(k==='table'){tt++;var rows=e.GetRowsCount(),cols=0,first=[];for(var r=0;r<rows;r++)cols=Math.max(cols,e.GetRow(r).GetCellsCount());
    var r0=e.GetRow(0);for(var c=0;c<r0.GetCellsCount();c++)first.push(cellText(r0.GetCell(c)).replace(/\n/g,' ').slice(0,40));
    var to={id:'T'+tt,rows:rows,columns:cols,firstRow:first};
    try{var s=B.GetDocument().GetFinalSection().Section,textMm=s.PageSize.W-s.PageMargins.Left-s.PageMargins.Right,
      grid=e.Table.TableGrid||[],sum=0;for(var g=0;g<grid.length;g++)sum+=+grid[g]||0;
      var tw=e.Table.Pr&&e.Table.Pr.TableW;
      if(sum>0&&textMm>0)to.width=Math.round(100*sum/textMm);else if(tw&&tw.Type===3)to.width=Math.round(tw.W);}catch(x){}
    if(out.length<400)out.push(to);
    if(curCell){var pt=curCell.GetParentTable();if(pt&&pt.GetInternalId()===e.GetInternalId())
      cursor={table:tt,row:curCell.GetRowIndex()+1,column:curCell.GetIndex()+1};}}}
var pages=0;try{pages=api.asc_getPagesCount?+api.asc_getPagesCount():(logic&&logic.Pages?logic.Pages.length:0);}catch(x){}
reply(true,'outline',{blocks:out,paragraphs:tp,tables:tt,pages:pages>0?pages:0,cursor:cursor,truncated:out.length>=400});
