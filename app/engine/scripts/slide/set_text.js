edit(function(){var p=S.GetPresentation(),slide=p.GetSlideByIndex(+args.slide-1);if(!slide)return {refused:'no_slide',slide:+args.slide};
  var tagged=slide.GetAllShapes().filter(function(s){return /^oo:/.test(s.GetName());});
  var target=tagged.length?tagged.filter(function(s){
    var key=s.GetName().split(':')[2];return key===args.part||(args.part==='title'&&key==='splitTitle');
  })[0]:partsOf(slide)[args.part];
  if(!target&&args.part==='body'){
    target=tagged.find(function(s){return /^oo:[^:]+:(point|leftPoint|rightPoint|card\d+detail|step\d+detail):/.test(s.GetName());})
      ||tagged.find(function(s){return /^oo:[^:]+:(card\d+(title|label|value)|step\d+title):/.test(s.GetName());});
  }
  if(!target)return {refused:'no_placeholder',slide:+args.slide,part:args.part};
  var lines=args.points?args.points:String(args.text).replace(/\r\n?/g,'\n').split('\n');
  // 在现有文字段上改字，保留字号、颜色、对齐和导语层次。
  function replaceText(sh,line){
    var dc=sh.GetDocContent(),para=dc.GetElement(0),runs=[];
    for(var i=0;para&&i<para.GetElementsCount();i++){
      var run=para.GetElement(i);
      if(run&&run.SetText&&run.GetText&&run.GetText())runs.push(run);
    }
    if(!runs.length||dc.GetElementsCount()!==1){setLines(sh,[line]);return;}
    var cut=runs.length>1?line.indexOf('：'):-1;
    runs[0].SetText(cut>0?line.slice(0,cut+1):line);
    for(var j=1;j<runs.length;j++)runs[j].SetText(j===1&&cut>0?line.slice(cut+1):'');
  }
  function replaceField(sh,line){
    var preceding=tagged[tagged.indexOf(sh)-1],cut=line.indexOf('：');
    if(preceding&&preceding.GetName().split(':')[2]==='pointLead'&&cut>0){
      replaceText(preceding,line.slice(0,cut+1));line=line.slice(cut+1);
    }
    replaceText(sh,line);
  }
  if(tagged.length&&lines.length===1)replaceField(target,String(lines[0]));
  else if(tagged.length&&args.part==='body'&&args.points&&lines.length>1){
    var fields=tagged.filter(function(s){return /^oo:[^:]+:(point|leftPoint|rightPoint|card\d+detail):/.test(s.GetName());});
    if(fields.length===lines.length)fields.forEach(function(s,j){replaceField(s,String(lines[j]));});
    else setLines(target,lines);
  }else setLines(target,lines);
  return {slide:+args.slide,part:args.part,lines:lines.length};},'slide_text_set');
