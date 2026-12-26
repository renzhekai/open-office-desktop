edit(function(){var p=S.GetPresentation(),m=p.GetMaster(0),points=args.points||[],want=points.length?'content':has(args.subtitle)?'cover':'title';
  var layout=null,layoutName='';
  for(var i=0;m&&i<m.GetLayoutsCount()&&!layout;i++){var l=m.GetLayout(i),kinds=l.GetAllShapes().map(kindOf);
    var titles=kinds.filter(isTitle).length,bodies=kinds.filter(isBody).length,subs=kinds.filter(function(k){return k==='subTitle';}).length,pics=kinds.filter(function(k){return k==='picture';}).length;
    if((want==='content'&&kinds.indexOf('title')>=0&&bodies===1&&!pics)||(want==='cover'&&kinds.indexOf('ctrTitle')>=0&&subs===1)
       ||(want==='title'&&kinds.indexOf('title')>=0&&!bodies&&!subs&&!pics)){layout=l;layoutName=l.GetName?l.GetName():'';}}
  var slide=S.CreateSlide();p.AddSlide(slide);if(layout)slide.ApplyLayout(layout);
  var index=p.GetSlidesCount()-1;
  if(args.position!=='end'){var at=Math.min(current()+1,index);if(at<index&&slide.MoveTo)slide.MoveTo(at);index=at;}
  var shapes=slide.GetAllShapes(),title=null,body=null,sub=null;
  shapes.forEach(function(shape){var k=kindOf(shape);if(isTitle(k)&&!title)title=shape;else if(isBody(k)&&!body)body=shape;else if(k==='subTitle'&&!sub)sub=shape;});
  var W=p.GetWidth(),H=p.GetHeight();
  var box=function(lines,y,h,size,bold){var s=S.CreateShape('rect',W-W/6,h,S.CreateNoFill(),S.CreateStroke(0,S.CreateNoFill()));
    s.SetPosition(W/12,y);var dc=s.GetDocContent();dc.RemoveAllElements();var first=dc.GetElementsCount()>0?dc.GetElement(0):null;
    for(var i=0;i<lines.length;i++){var run=S.CreateRun();run.AddText(String(lines[i]));run.SetFontSize(size*2);if(bold)run.SetBold(true);
      if(i===0&&first){first.AddElement(run);continue;}var para=S.CreateParagraph();para.AddElement(run);dc.Push(para);}
    slide.AddObject(s);return s;};
  if(title)setLines(title,[args.title]);else box([args.title],H/12,H/6,32,true);
  if(points.length){if(body)setLines(body,points);else box(points,H/4,H*2/3,20,false);}
  if(has(args.subtitle)){if(sub)setLines(sub,[args.subtitle]);else if(body&&!points.length)setLines(body,[args.subtitle]);else box([args.subtitle],H/2,H/6,20,false);}
  refreshPageLabels(p);
  return {slide:index+1,layout:layoutName,points:points.length,count:p.GetSlidesCount()};},'slide_added');
