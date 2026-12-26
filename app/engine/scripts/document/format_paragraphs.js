var a=args,ps=kinds('paragraph'),idx=span(a.paragraphs,ps.length);
var tables=(has(a.includeTables)?bool(a.includeTables):String(a.paragraphs).trim()==='all')?kinds('table'):[];
if(!idx||(!idx.length&&!tables.length)){reply(false,'bad_range',{what:'paragraphs',paragraphs:ps.length});return;}
var style=null;if(has(a.style)){style=B.GetDocument().GetStyle({heading1:'Heading 1',heading2:'Heading 2',heading3:'Heading 3',normal:'Normal'}[a.style]);
  if(!style){reply(false,'no_style',{style:a.style});return;}}
edit(function(){
  var lvl=null;
  if(a.listType&&a.listType!=='none')lvl=B.GetDocument().CreateNumbering(a.listType==='multilevel'?'numbered':a.listType).GetLevel(a.listLevel||0);
  var sides=['Top','Bottom','Left','Right'],allBorders=(has(a.borderColor)||has(a.borderWidthPt))&&
    !sides.some(function(side){return has(a['border'+side]);});
  var color=rgb(a.borderColor||'#000000'),size=Math.round((a.borderWidthPt||1)*8);
  var allScope=String(a.paragraphs).trim()==='all';
  var protectAllNormal=allScope&&a.style==='normal';
  var isHeadingPara=function(p){
    var props=p.GetParaPr(),level=props.GetOutlineLvl&&props.GetOutlineLvl();
    var old=props.GetStyle&&props.GetStyle(),nm=old&&old.GetName&&old.GetName();
    if((level>=1&&level<=9)||/^(heading|标题)\s*[1-9]$/i.test(nm||''))return true;
    var t=String(p.GetText&&p.GetText()||'').trim();
    return t.length>0&&t.length<=25&&!/[。！？；;]$/.test(t)
      &&/^(?:[一二三四五六七八九十]+[、.．]|（[一二三四五六七八九十]+）|\([一二三四五六七八九十]+\)|第[一二三四五六七八九十0-9]+[章节条部分]|\d+\.\d+\s)/.test(t);
  };
  // B-134-6：非“全文”且包含正文与小标题混合的多段正文排版（如首行缩进/行距/正文字体且非加粗非设标题）自动跳过小标题，避免模型数错段落号把小标题盖成正文。
  var bodyLike=!allScope&&idx.length>=2&&(!has(a.style)||a.style==='normal')&&!bool(a.bold)
    &&(has(a.firstLineIndentChars)||a.style==='normal'||(!has(a.align)&&(has(a.lineHeight)||has(a.lineSpacingPt)||has(a.font))));
  var hasNonHeading=false;
  if(bodyLike){for(var chk=0;chk<idx.length;chk++)if(!isHeadingPara(ps[idx[chk]])){hasNonHeading=true;break;}}
  var protectMixedHeadings=bodyLike&&hasNonHeading,changed=0,skippedHeadings=0;
  for(var i=0;i<idx.length;i++){
    var p=ps[idx[i]];
    if(protectAllNormal){
      var props=p.GetParaPr(),level=props.GetOutlineLvl&&props.GetOutlineLvl();
      var old=props.GetStyle&&props.GetStyle(),name=old&&old.GetName&&old.GetName();
      if((level>=1&&level<=9)||/^(heading|标题)\s*[1-9]$/i.test(name||''))continue;
    }
    if(protectMixedHeadings&&isHeadingPara(p)){skippedHeadings++;continue;}
    changed++;
    if(style)p.SetStyle(style);
    if(a.listType)p.SetNumbering(lvl);
    if(has(a.align))p.SetJc(alignOf(a.align));
    textFormat(p.GetRange(),a);paraLayout(p,a);
    var pr=p.GetParaPr();
    if(a.shading==='none')pr.SetShd('nil',0,0,0);
    else if(a.shading){var sh=rgb(a.shading);pr.SetShd('clear',sh[0],sh[1],sh[2]);}
    sides.forEach(function(side){
      var enabled=a['border'+side],set='Set'+side+'Border';
      if(allBorders||bool(enabled))pr[set]('single',size,4,color[0],color[1],color[2]);
      else if(has(enabled))pr[set]('none',0,0,0,0,0);
    });
    if(has(a.leftIndentChars)||has(a.rightIndentChars)||has(a.hangingIndentChars)){
      var unit=20*(a.fontSize||looks(p.GetRange()).size||11),hanging=Math.round(unit*(a.hangingIndentChars||0));
      if(has(a.leftIndentChars)||has(a.hangingIndentChars))pr.SetIndLeft(Math.round(unit*(a.leftIndentChars||0))+hanging);
      if(has(a.rightIndentChars))pr.SetIndRight(Math.round(unit*a.rightIndentChars));
      if(has(a.hangingIndentChars))pr.SetIndFirstLine(-hanging);
    }
    if(has(a.letterSpacingPt))p.SetSpacing(Math.round(a.letterSpacingPt*20));
  }
  eachCell(tables,function(cell){formatCell(cell,a);});
  return{paragraphs:changed,tables:tables.length,skippedHeadings:skippedHeadings};},'formatted');
