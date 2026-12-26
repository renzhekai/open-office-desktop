var doc=B.GetDocument(),levels=+args.levels||3;
var ps=kinds('paragraph');
var hasHeadingStyle=function(p){
  var props=p.GetParaPr&&p.GetParaPr(),lvl=props&&props.GetOutlineLvl&&props.GetOutlineLvl();
  var st=props&&props.GetStyle&&props.GetStyle(),nm=st&&st.GetName&&st.GetName();
  return (lvl>=1&&lvl<=9)||/^(heading|标题)\s*[1-9]$/i.test(nm||'');
};
var looksSubheading=function(p){
  var t=String(p.GetText&&p.GetText()||'').trim();
  return t.length>0&&t.length<=25&&!/[。！？；;]$/.test(t)
    &&/^(?:[一二三四五六七八九十]+[、.．]|（[一二三四五六七八九十]+）|\([一二三四五六七八九十]+\)|第[一二三四五六七八九十0-9]+[章节条部分]|\d+\.\d+\s)/.test(t);
};
var headingCount=0,candidates=[];
for(var i=0;i<ps.length;i++){
  if(hasHeadingStyle(ps[i]))headingCount++;
  else if(looksSubheading(ps[i]))candidates.push(ps[i]);
}
if(headingCount===0&&candidates.length===0){reply(false,'no_headings',null);return;}
edit(function(){
  if(headingCount===0&&candidates.length>0){
    var h2=doc.GetStyle('Heading 2');
    if(h2)for(var k=0;k<candidates.length;k++)candidates[k].SetStyle(h2);
  }
  logic.RemoveSelection();
  if(args.position!=='cursor')logic.MoveCursorToStartPos(false);
  // 此版本的 Builder 未提供 GetTablesOfContents，改用编辑器的原生目录操作。
  var options=new Asc.CTableOfContentsPr();
  options.put_OutlineRange(1,levels);
  var rawTitle=String(args.title||'').trim();
  var tocTitle=(!rawTitle||(rawTitle.length>10&&!/目录|contents/i.test(rawTitle)))?'目录':rawTitle;
  logic.AddTableOfContents(tocTitle,options);
  if(!logic.GetTableOfContents())throw new Error('未能插入目录');
  return {levels:levels,autoPromoted:headingCount===0?candidates.length:0};
},'toc_inserted');
