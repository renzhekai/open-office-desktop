// 单次编辑，只修改原有段落和表格的属性，保留文字、域和图片。
var a=args,ps=kinds('paragraph'),tables=kinds('table');
var hasContent=tables.length>0;
for(var k=0;!hasContent&&k<ps.length;k++)if(String(ps[k].GetText()||'').trim())hasContent=true;
if(!hasContent){reply(false,'empty_document',null);return;}
edit(function(){
  var first=true;
  for(var i=0;i<ps.length;i++){
    var p=ps[i],st=p.GetStyle(),name=st?st.GetName():'',text=String(p.GetText()||'').trim();
    if(!text)continue;
    var heading=/^(?:heading|标题)\s*(\d+)/i.exec(name);
    var title=/^(?:title|标题)$/i.test(name)||(first&&!heading&&text.length<=48&&!/[。！？；]$/.test(text));
    first=false;
    var head=title||!!heading;
    var fmt={font:head?a.headingFont:a.bodyFont,fontSize:title?a.titleSize:heading?(+heading[1]===1?a.headingSize:a.subheadingSize):a.bodySize,
      color:head?a.ink:a.text,lineHeight:a.lineHeight,firstLineIndentChars:head?0:a.indent,spaceAfter:a.spaceAfter};
    if(head){fmt.bold=true;p.SetJc(title?a.titleAlign:'left');}
    if(heading&&a.headingRule){var c=rgb(a.rule);p.GetParaPr().SetBottomBorder('single',8,4,c[0],c[1],c[2]);}
    textFormat(p.GetRange(),fmt);paraLayout(p,fmt);
  }
  eachCell(tables,function(cell,i){
    var solid=!i&&a.header==='solid',bg=solid?a.primary:!i&&a.header==='tint'?a.tintStrong:i%2&&a.banded?a.tint:'#FFFFFF';
    var c=rgb(bg);cell.SetShd('clear',c[0],c[1],c[2]);
    formatCell(cell,{font:i?a.bodyFont:a.headingFont,fontSize:a.bodySize,bold:!i,color:i?a.text:solid?'#FFFFFF':a.ink,lineHeight:a.lineHeight});
  });
  pageColor(a.background);
  return{paragraphs:ps.length,tables:tables.length};
},'formatted');
