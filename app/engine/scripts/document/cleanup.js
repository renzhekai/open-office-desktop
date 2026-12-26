edit(function(){
  var doc=B.GetDocument(),empty=false,removed=0,spaces=0,converted=0,drop=[];
  blocks().forEach(function(p,index){
    if(p.GetClassType()!=='paragraph'||p.Paragraph.SectPr||p.Paragraph.GetNumPr()){
      empty=false;return;
    }
    var runs=[],text='';
    for(var i=0;i<p.GetElementsCount();i++){
      var r=p.GetElement(i);
      if(!r||r.GetClassType()!=='run'||!r.Run.Content.every(function(e){return e.IsText()||e.IsSpace();})){
        empty=false;return;
      }
      var s=r.GetText();runs.push({r:r,start:text.length,s:s});text+=s;
    }
    var first=text.search(/[^ 　]/),last=text.replace(/[ 　]+$/,'').length;
    if(first<0&&empty){drop.push(index);return;}
    empty=first<0;
    runs.forEach(function(a){
      var s=a.s.slice(Math.max(0,first-a.start),Math.max(0,last-a.start));
      spaces+=a.s.length-s.length;
      if(bool(args.halfWidth))s=s.replace(/[Ａ-Ｚａ-ｚ０-９]/g,function(c){converted++;return String.fromCharCode(c.charCodeAt(0)-65248);});
      if(s!==a.s){a.r.ClearContent();if(s)a.r.AddText(s);}
    });
  });
  drop.reverse().forEach(function(i){if(doc.RemoveElement(i))removed++;});
  return {removed:removed,spaces:spaces,converted:converted};
},'cleaned');
