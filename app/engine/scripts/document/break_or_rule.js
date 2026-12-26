// 段落编号与 document.outline 一致，只计算正文的顶层段落。
var a=args,doc=B.GetDocument(),target=null;
if(a.position==='afterParagraph'){
  target=kinds('paragraph')[+a.paragraph-1];
  if(!target){reply(false,'no_paragraph',null);return;}
}
edit(function(){
  if(a.position==='end'){logic.RemoveSelection();logic.MoveCursorToEndPos(false);}
  if(target){target.Select();logic.MoveCursorRight(false,false);}
  if(!a.kind){
    var line=B.CreateParagraph(),c=rgb(a.color||'#CBD5E1');
    line.GetParaPr().SetBottomBorder('single',Math.round((a.widthPt||1)*8),4,c[0],c[1],c[2]);
    if(a.position==='end')doc.Push(line);
    else if(target)doc.AddElement(target.GetPosInParent()+1,line);
    else doc.InsertContent([line],true);
    return {code:'rule_inserted'};
  }
  var cp=logic.GetCurrentParagraph(),p=target||(cp&&B.GetByInternalId(cp.GetId()));
  if(!p)return {refused:'no_position'};
  if(a.kind==='section')doc.CreateSection(p);
  else if(!target&&a.position!=='end'){
    var split=B.CreateParagraph();
    if(a.kind==='column')split.AddColumnBreak();else split.AddPageBreak();
    doc.InsertContent([split],false);
  }else if(a.kind==='column')p.AddColumnBreak();else p.AddPageBreak();
  if(logic.GetTableOfContents())doc.UpdateAllTOC(true);
  return {kind:a.kind};
},'break_inserted');
