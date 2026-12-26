// Builder 尺寸为 EMU，字体为半磅。角色名保存在 PPTX，可读回实际编辑后的文字。
edit(function(){
  var p=S.GetPresentation(), W=p.GetWidth(), H=p.GetHeight(), v=args.visual, layout=args.layout||'bullets';
  var index=p.GetSlidesCount(), at=args.position==='end'?index:Math.min(current()+1,index);
  var replace=args.replaceBlank===true&&index===1&&blankSlide(p.GetSlideByIndex(0));
  var slide=S.CreateSlide(), master=p.GetMaster(0);
  if(replace)at=1;
  p.AddSlide(slide,at);
  for(var i=0;master&&i<master.GetLayoutsCount();i++){
    var l=master.GetLayout(i);if(l.GetLayoutType()==='blank'){slide.ApplyLayout(l);break;}
  }
  slide.RemoveAllObjects();
  var serial=0,suffix=Date.now().toString(36),points=args.points||[],cards=args.cards||[],steps=args.steps||[];
  var split=v.coverStyle==='split',paper=v.coverStyle==='frame',linear=v.coverStyle==='linear',night=v.coverStyle==='keynote';
  var closing=layout==='ending'||layout==='summary',ink=v.ink,body=v.bodyInk||ink,muted=v.muted;
  var hero=v.dark?ink:v.primary,accent=v.accent,bg=v.canvas,surface=v.cardBg;
  if(closing&&split&&!args.backgroundColor&&!args.surfaceColor&&!args.primaryColor&&!args.accentColor&&!args.textColor){
    bg=v.primary;surface='#1B263C';ink=v.onPrimary;body=v.onPrimaryMuted;muted='#A5B6CE';accent='#96BBD8';
  }
  function color(hex){var n=parseInt(hex.slice(1),16);return S.CreateRGBColor(n>>16,(n>>8)&255,n&255);}
  function fill(hex){return hex?S.CreateSolidFill(color(hex)):S.CreateNoFill();}
  function X(x){return Math.round(x*W);}
  function Y(y){return Math.round(y*H);}
  function pad(n){return n<10?'0'+n:String(n);}
  function name(obj,role){obj.SetName('oo:'+layout+':'+role+':'+suffix+'-'+(++serial));}
  // 在画布、色块、标签和表格各自的实际底色上检查文字对比度。
  var surfaces=[];
  function under(x,y){
    for(var i=surfaces.length-1;i>=0;i--){
      var a=surfaces[i];
      if(x>=a.x&&x<=a.x+a.w&&y>=a.y&&y<=a.y+a.h)return a.tone;
    }
    return bg;
  }
  function luminance(hex){
    function channel(i){var c=parseInt(hex.slice(i,i+2),16)/255;return c<=.04045?c/12.92:Math.pow((c+.055)/1.055,2.4);}
    return .2126*channel(1)+.7152*channel(3)+.0722*channel(5);
  }
  function readable(tone,base){
    var a=luminance(tone)+.05,b=luminance(base)+.05;
    return Math.max(a,b)>=4.5*Math.min(a,b)?tone:b*b>=.0525?'#000000':'#FFFFFF';
  }
  function shape(role,x,y,w,h,tone,kind,edge,pt){
    if(tone)surfaces.push({x:x,y:y,w:w,h:h,tone:tone});
    var s=S.CreateShape(kind||'rect',X(w),Y(h),fill(tone),S.CreateStroke(edge?Math.round(12700*pt):0,fill(edge)));
    s.SetPosition(X(x),Y(y));slide.AddObject(s);s.SetShadow(null);name(s,role);
    if(kind==='roundRect'&&s.GetGeometry){
      var geometry=s.GetGeometry();
      if(geometry&&geometry.SetAdjValue)geometry.SetAdjValue('adj',role==='pill'?50000:Math.min(17000,Math.round(12000000000/Math.min(X(w),Y(h)))));
    }
    return s;
  }
  function card(x,y,w,h){shape('card',x,y,w,h,surface,'roundRect');}
  function rule(x,y,w,c){shape('rule',x,y,w,12700/H,c);}
  function units(value){
    return String(value).split('').reduce(function(n,c){return n+(c.charCodeAt(0)<128 ? .57:1);},0);
  }
  function run(para,str,size,tone,bold,base){
    tone=readable(tone,base);
    var r=S.CreateRun();r.AddText(String(str));r.SetFontFamily(bold?v.headingFont:v.bodyFont);
    r.SetFontSize(Math.round(size*2));r.SetBold(!!bold);r.SetColor(color(tone));para.AddElement(r);
  }
  function lead(value){
    var line=String(value),cut=line.indexOf('：');
    return cut>0&&cut<line.length-1&&line.indexOf('【待填')!==0?[line.slice(0,cut+1),line.slice(cut+1).trim()]:[line,''];
  }
  // 文字以半磅设置。只在实际宽高不足时收缩，普通正文不继承母版的粗体。
  function text(role,value,x,y,w,h,size,tone,bold,center,rich){
    if(value==null||!String(value).trim())return;
    var s=shape(role,x,y,w,h);s.SetPaddings(0,0,0,0);s.SetVerticalTextAlign('center');
    var para=s.GetDocContent().GetElement(0),length=units(value);
    para.SetJc(center?'center':'left');
    while(size>9&&Math.ceil(length*size*13000/X(w))*size*15900>Y(h))size-=.5;
    var pair=rich&&lead(value),base=under(x+w/2,y+h/2);
    if(pair&&pair[1]){
      run(para,pair[0],size,ink,true,base);run(para,pair[1],size,body,false,base);
    }else run(para,value,size,tone,bold,base);
    return s;
  }
  function disc(value,x,y,d,solid){
    var w=d*H/W;
    shape(solid?'accent':'tint',x,y,w,d,solid?accent:v.cardElevated,'ellipse');
    text('number',value,x,y,w,d,solid?17:12,solid?(v.dark||closing&&split?bg:'#FFFFFF'):hero,true,true);
  }
  function pill(role,value,x,y,w){
    if(!value)return;
    shape('pill',x,y,w,.052,v.pillBg,'roundRect');
    text(role,value,x+.005,y,w-.01,.052,11,v.pillText,true,true);
  }
  function seal(x,y){
    var d=.08,w=d*H/W;
    shape('accent',x,y,w,d,accent);
    text('seal','雅',x,y,w,d,19,'#FFFFFF',true,true);
  }
  function foot(x,y,w,center){
    text('footer',[args.note,args.footer].filter(Boolean).join('   ·   '),x,y,w,.068,11,muted,false,center);
  }
  function background(){
    var gradient=(layout==='cover'||closing&&!points.length)&&(linear||night||paper);
    if(!args.backgroundColor&&gradient&&S.CreateLinearGradientFill&&S.CreateGradientStop){
      var stops=linear?['#10222B',bg,'#26244D']:night?['#08101E',bg,'#102253']:[bg,bg,'#DFDFD5'];
      slide.SetBackground(S.CreateLinearGradientFill(stops.map(function(c,i){return S.CreateGradientStop(color(c),i*50000);}),linear?18900000:paper?5400000:0));
    }else slide.SetBackground(fill(bg));
    if(night&&layout==='cover'){
      // 极细交错轨道保留为独立可编辑椭圆。
      [-27,18,39].forEach(function(angle,j){
        var orbit=shape('orbit',.365-j*.008,.317+j*.018,.46-j*.032,.35,null,'ellipse','#162D4A',.45);
        orbit.SetRotation(angle);
      });
      [[.42,.349],[.685,.696],[.754,.389]].forEach(function(dot){
        shape('star',dot[0],dot[1],.009*H/W,.009,'#316184','ellipse');
      });
    }
    if(paper&&(layout==='cover'||closing&&!points.length))
      shape('frame',.039,.065,.922,.87,null,'rect',v.border,.75);
  }
  function cover(){
    if(split){
      shape('panel',0,0,.32,1,v.primary);rule(.05,.116,.04,accent);
      text('splitTag',args.eyebrow||'EXECUTIVE BRIEF',.05,.135,.24,.06,11,v.onPrimaryMuted,true);
      text('inverse',args.footer,.05,.71,.225,.16,12,v.onPrimaryMuted);
      text('title',args.title,.37,.2,.56,.235,v.coverSize,ink,true);
      text('subtitle',args.subtitle,.37,.45,.56,.14,16,muted);
      rule(.37,.625,.56,v.border);text('note',args.note,.37,.65,.56,.15,15,hero,true);
    }else if(linear){
      var items=cards.length?cards:points.slice(0,4).map(function(line){var p=lead(line);return {title:p[0],detail:p[1]};});
      var width=items.length ? .51:.81;
      pill('eyebrow',args.eyebrow||'PRODUCT BRIEF',.06,.185,.275);
      var titleWidth=width;
      if(units(args.title)*v.coverSize*12700>X(width))
        titleWidth=Math.min(width,Math.max(.355,units(args.title)*v.coverSize*7600/W));
      text('title',args.title,.06,.26,titleWidth,.25,v.coverSize,ink,true);
      text('subtitle',args.subtitle,.06,.52,width,.14,16,muted);
      if(items.length){
        card(.615,.185,.33,.64);
        text('badgeText',cards.length?'METRICS':'HIGHLIGHTS',.64,.21,.28,.055,10,v.accent2,true);
        items.forEach(function(item,j){
          var h=.51/items.length,y=.28+j*h,role='card'+j,offset=(h-.1)/2;
          shape('tint',.638,y,.284,h-.014,v.cardElevated,'roundRect');
          text(role+(item.value?'value':'title'),item.value||item.title||item.label,.654,y+offset,.25,.048,16,j%2?accent:v.accent2,true);
          text(role+'detail',[item.value&&(item.title||item.label),item.detail,item.tag].filter(Boolean).join(' · '),.654,y+offset+.046,.25,.042,11,muted);
        });
      }
      foot(.06,.85,.86);
    }else if(paper){
      seal(.086,.193);text('eyebrow',args.eyebrow,.147,.195,.72,.075,11,muted);
      text('title',args.title,.086,.315,.81,.248,v.coverSize,ink,true);
      text('subtitle',args.subtitle,.086,.564,.8,.107,16,body);foot(.086,.807,.81);
    }else{
      var gold=night?v.accent2:accent;
      text('eyebrow',args.eyebrow||'PRESENTATION',.12,.285,.76,.06,11,gold,true,true);
      rule(.455,.355,.09,gold);
      text('title',args.title,.057,.375,.886,.174,v.coverSize,ink,true,true);
      text('subtitle',args.subtitle,.11,.551,.78,.088,18,muted,false,true);foot(.1,.858,.8,true);
    }
  }
  function header(){
    var heads={agenda:'AGENDA',bullets:'KEY POINTS',compare:'COMPARISON',metrics:'METRICS',bento:'OVERVIEW',
               diagram:'PROCESS',timeline:'ROADMAP',table:'DATA',chart:'INSIGHTS'};
    text('eyebrow',args.eyebrow||heads[layout],.055,.049,.89,.05,11,accent,true);
    text('title',args.title,.055,.095,.89,.08,v.titleSize,ink,true);
    text('subtitle',args.subtitle,.055,.17,.89,.056,12.5,muted);
  }
  function metrics(){
    var step=.908/Math.max(1,cards.length),w=step-.018;
    cards.forEach(function(item,j){
      var x=.055+j*step,role='card'+j;
      card(x,.265,w,.51);disc(pad(j+1),x+.024,.31,.074,false);
      var numberSize=Math.min(v.numberSize,Math.floor(X(w-.048)/(13000*Math.max(1,units(item.value||'')))));
      text(role+'value',item.value,x+.024,.418,w-.048,.119,numberSize,hero,true);
      text(role+'label',item.label||item.title,x+.024,.529,w-.048,.071,16,ink,true);
      text(role+'detail',item.detail,x+.024,.595,w-.048,.151,13,muted);
    });
    text('note',args.note,.055,.81,.89,.085,14,v.highlight,true);
  }
  function bento(){
    var items=cards.length?cards:points.map(function(line){
      var p=lead(line);return {title:p[1]?p[0].slice(0,-1):p[0],detail:p[1]};
    });
    items.forEach(function(item,j){
      var x=.055+(j%2)*.457,y=.265+Math.floor(j/2)*.326,w=items.length===3&&j===2 ? .89:.433;
      var h=items.length===2 ? .49:.295,role='card'+j,tag=item.tag||item.value,tw=tag?Math.max(.078,units(tag)*.012+.026):0;
      card(x,y,w,h);disc(pad(j+1),x+.024,y+.04,.072,false);
      text(role+(item.title?'title':'label'),item.title||item.label,x+.079,y+.024,w-.112-tw,.106,17,ink,true);
      pill(role+(item.tag?'tag':'value'),tag,x+w-.022-tw,y+.05,tw);
      text(role+'detail',item.detail,x+.024,y+.131,w-.048,h-.158,14,body);
    });
  }
  function insights(lines,x,y,w,h,role){
    var pitch=h/Math.max(2,lines.length);
    lines.forEach(function(line,j){
      var top=y+j*pitch;
      text('badgeText','▸',x,top,.015,pitch-.008,13,accent,true,true);
      text(role,line,x+.023,top,w-.023,pitch-.008,14,body,false,false,true);
    });
  }
  function diagram(){
    var left=points.length||args.note,x=left ? .47:.18,w=left ? .475:.64;
    insights(points,.055,.255,.38,args.note ? .445:.61,'point');
    if(args.note){
      card(.055,.75,.38,.136);text('note',args.note,.073,.755,.344,.126,12,body);
    }
    card(x,.265,w,.625);
    var gap=.054,h=(.555-gap*(steps.length-1))/steps.length;
    steps.forEach(function(step,j){
      var y=.3+j*(h+gap),core=j===Math.floor(steps.length/2),tone=core?v.accent2:j===steps.length-1?v.accent3:accent;
      var role='step'+j,dx=x+.05,dw=w-.1;
      shape(core?'coreNode':'node',dx,y,dw,h,v.cardElevated,'roundRect',tone,1.5);
      var label=step.label ? .075:0,th=step.detail?h*.45:h;
      text(role+'label',step.label,dx+.008,y,label,th,10,body,true,true);
      text(role+'title',step.title,dx+.01+label,y,dw-.02-label,th,15,core?tone:ink,true,true);
      if(step.detail)text(role+'detail',step.detail,dx+.01,y+th,dw-.02,h-th,11,body,false,true);
      if(j<steps.length-1)text('connector','↓',x,y+h,w,gap,18,core?v.accent2:accent,true,true);
    });
  }

  function compare(){
    ['left','right'].forEach(function(side,j){
      var x=.055+j*.457,w=.433;
      card(x,.265,w,.62);
      text(side+'Title',args[side+'Title']||(j?'方案':'现状'),x+.026,.307,w-.052,.085,21,j?accent:hero,true);
      insights(args[side+'Points']||[],x+.022,.405,w-.044,.44,side+'Point');
    });
  }
  function timeline(){
    var pitch=.914/steps.length,w=pitch-.024;
    steps.forEach(function(step,j){
      var x=.055+j*pitch,role='step'+j;
      card(x,.27,w,.596);
      text('badgeText','STEP '+pad(j+1),x+.017,.303,w-.034,.046,11,j===steps.length-1?v.accent2:accent,true);
      text(role+'title',step.title,x+.017,.35,w-.034,.119,16,ink,true);
      text(role+'detail',step.detail,x+.017,.48,w-.034,.256,14,body);
      pill(role+'label',step.label,x+.017,.767,Math.min(w-.034,Math.max(.101,units(step.label||'')*.012+.025)));
      if(j<steps.length-1)text('connector','→',x+w,.513,.024,.076,16,muted,true,true);
    });
    if(points.length)text('point',points.join(' · '),.055,.868,.89,.055,12,body);
  }
  function table(){
    var data=[args.headers].concat(args.rows),cols=args.headers.length,rows=data.length;
    var tbl=S.CreateTable(rows,cols),width=X(.89),height=Y(Math.min(.56,.103*rows));
    if(!slide.AddObject(tbl))throw new Error('无法插入摘要表');
    name(tbl,'table');if(tbl.SetShadow)tbl.SetShadow(null);
    var numeric=[],weights=[],total=0;
    args.headers.forEach(function(head,c){
      var values=args.rows.map(function(row){return String(row[c]).trim();}).filter(Boolean);
      numeric[c]=values.length>0&&values.every(function(s){return /^[￥¥$€(（+\-−]*\s*\d[\d,.]*(?:%|％|万|亿|元|万元|亿元|倍|pp|x|×)?[)）]?$/.test(s);});
      var max=values.reduce(function(n,val){return Math.max(n,units(val));},units(head));
      weights[c]=Math.min(17,Math.max(7,max+2));total+=weights[c];
    });
    weights.forEach(function(weight,c){tbl.SetColumnWidth(c,Math.round(width*weight/total));});
    data.forEach(function(row,r){
      row.forEach(function(value,c){
        var cell=tbl.GetRow(r).GetCell(c),para=cell.GetContent().GetElement(0);
        paintCell(cell,r,rows,v,fill);
        para.SetJc(numeric[c]?'right':'left');
        if(numeric[c]&&cell.SetCellMarginRight)cell.SetCellMarginRight(245);
        if(cell.SetVerticalAlign)cell.SetVerticalAlign('center');
        run(para,value,rows>6?12:14,r?body:tableHeading(v),!r,cellSurface(v,r));
      });
      tbl.GetRow(r).SetHeight(Math.round(height/rows));
    });
    tbl.SetSize(width,height);tbl.SetPosition(X(.055),Y(.275));
    text('note',args.note,.055,.85,.89,.054,11,muted);
  }
  function chart(){
    var type=args.chartType||'bar',series=args.series,side=points.length||args.note;
    var ch=S.CreateChart(type,series.map(function(s){return s.values;}),series.map(function(s){return s.name;}),
                         args.categories,X(side ? .50:.89),Y(.64),2);
    ch.SetPosition(X(.055),Y(.265));slide.AddObject(ch);name(ch,'chart');paintChart(ch,v,series.length,type,args.categories.length);
    // 自动缩轴会夸大柱高差异。只对全非负的新柱图设置零基线，换主题不动用户的轴范围。
    if(type==='bar'&&ch.Chart&&ch.Chart.chart&&series.every(function(s){return s.values.every(function(n){return n>=0;});})){
      var axis=ch.Chart.chart.plotArea.getVerticalAxis();
      if(axis&&axis.scaling&&axis.scaling.setMin)axis.scaling.setMin(0);
    }
    text('note',args.note,.59,.266,.355,.094,15,hero,true);
    insights(points,.59,args.note ? .37:.26,.355,args.note ? .5:.62,'point');
  }
  function list(summary){
    var n=points.length,columns=!summary&&n>=2&&n<=3;
    var start=summary ? .348:.267,pitch=(.895-start)/Math.max(n,summary?3:2);
    points.forEach(function(line,j){
      var pair=lead(line);
      if(columns){
        var w=.912/n-.022,x=.055+j*(w+.022),h=pair[1] ? .49:.32;
        card(x,.29,w,h);disc(pad(j+1),x+.024,.34,.073,false);
        text(pair[1]?'pointLead':'point',pair[0],x+.024,.426,w-.048,pair[1] ? .105:.165,19,ink,true);
        text('point',pair[1],x+.024,.533,w-.048,.206,15,body);
      }else{
        var y=start+j*pitch,bh=pitch*.88,d=Math.min(.079,bh*.62),lx=summary ? .094:.055,rw=1-2*lx;
        card(lx,y,rw,bh);disc(j+1,lx+.023,y+(bh-d)/2,d,true);
        if(summary&&pair[1]){
          text('pointLead',pair[0],lx+.087,y+bh*.1,rw-.11,bh*.38,16,ink,true);
          text('point',pair[1],lx+.087,y+bh*.47,rw-.11,bh*.42,13,body);
        }else text('point',line,lx+.087,y,rw-.11,bh,summary?16:15,summary?ink:body,summary,false,true);
      }
    });
  }
  function ending(){
    if(points.length>=2||layout==='summary'&&points.length){
      text('eyebrow',args.eyebrow||'SUMMARY',.12,.083,.76,.059,11,accent,true,true);
      text('title',args.title,.07,.146,.86,.107,33,ink,true,true);
      text('subtitle',args.subtitle,.11,.246,.78,.063,14,muted,false,true);
      list(true);foot(.1,.891,.75,true);
    }else{
      text('eyebrow',args.eyebrow,.15,.226,.7,.056,12,accent,true,true);
      text('title',args.title,.065,.304,.87,.171,40,ink,true,true);
      text('subtitle',args.subtitle||points[0],.12,.482,.76,.088,17,muted,false,true);
      if(paper)seal(.5-.04*H/W,.615);else rule(.456,.622,.088,accent);
      foot(.12,.76,.76,true);
    }
  }
  background();
  if(layout==='cover')cover();
  else if(closing)ending();
  else if(layout==='section'){
    text('eyebrow',args.eyebrow,.105,.24,.78,.082,19,accent,true);
    text('title',args.title,.105,.33,.79,.19,36,ink,true);
    text('subtitle',args.subtitle,.105,.536,.79,.135,20,muted);
  }else{
    header();
    if(layout==='metrics')metrics();
    else if(layout==='bento')bento();
    else if(layout==='diagram')diagram();
    else if(layout==='compare')compare();
    else if(layout==='timeline')timeline();
    else if(layout==='table')table();
    else if(layout==='chart')chart();
    else list(false);
  }
  var removeFirst=replace&&p.GetSlidesCount()===2&&blankSlide(p.GetSlideByIndex(0));
  if(layout!=='cover')text('pageLabel',args.pageLabel||(removeFirst?'01 / 01':pad(at+1)+' / '+pad(p.GetSlidesCount())),.855,.928,.09,.043,9,muted,false,true);
  if(removeFirst){p.RemoveSlides(0,1);at=0;}
  refreshPageLabels(p);
  return {slide:at+1,layout:layout,count:p.GetSlidesCount()};},'slide_added');
