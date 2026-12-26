var a=args,doc=B.GetDocument(),sec=doc.GetFinalSection();
edit(function(){
  if(has(a.differentFirstPage))sec.SetTitlePage(bool(a.differentFirstPage));
  var update=function(content,text,number){
    if(!content)return;
    if(text!==undefined)content.RemoveAllElements();
    var p=content.GetElement(0);
    if(!p||p.GetClassType()!=='paragraph'){p=B.CreateParagraph();content.Push(p);}
    if(a.alignment)p.SetJc(a.alignment);
    if(text)p.AddText(text+(bool(number)?'  ':''));
    if(has(number)){
      // 仅切换页码时保留页脚的文字、段落及其他域。
      for(var j=0;j<content.GetElementsCount();j++){
        var para=content.GetElement(j);
        if(para.GetClassType()!=='paragraph')continue;
        for(var n=para.GetElementsCount()-1;n>=0;n--){
          var item=para.GetElement(n),type=item&&item.GetClassType();
          if(type==='pageNumber'||type==='pageNum'||(type==='field'&&item.GetFieldCode&&/^\s*PAGE\b/i.test(item.GetFieldCode())))
            para.RemoveElement(n);
        }
      }
      if(bool(number))p.AddPageNumber();
    }
  };
  var header=a.headerText!==undefined,footer=a.footerText!==undefined||has(a.pageNumbers);
  // 水印锚定在页眉段落，替换页眉文字后恢复原有水印。
  var mark=header?doc.GetWatermarkSettings():null;
  if(header||(a.alignment&&!footer))update(sec.GetHeader('default',header),a.headerText);
  if(mark&&mark.GetType()!=='none')doc.SetWatermarkSettings(mark);
  if(footer||(a.alignment&&!header))update(sec.GetFooter('default',footer),a.footerText,a.pageNumbers);
  return {};
},'header_footer');
