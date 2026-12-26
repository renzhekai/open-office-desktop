var fillOf=function(hex){var n=parseInt(String(hex).replace('#',''),16);return S.CreateSolidFill(S.CreateRGBColor(n>>16,(n>>8)&255,n&255));};
var hexRgb=function(r,g,b){var h=function(v){var s=Math.max(0,Math.min(255,Math.round(v))).toString(16).toUpperCase();return s.length<2?'0'+s:s;};return '#'+h(r)+h(g)+h(b);};
var lum=function(hex){var c=rgb(hex).map(function(v){v/=255;return v<=0.03928?v/12.92:Math.pow((v+0.055)/1.055,2.4);});return 0.2126*c[0]+0.7152*c[1]+0.0722*c[2];};
var cr=function(a,b){var l1=lum(a),l2=lum(b);return (Math.max(l1,l2)+0.05)/(Math.min(l1,l2)+0.05);};
var ensureContrast=function(fg,bg){
  if(!fg||!bg||!/^#?[0-9A-Fa-f]{6}$/.test(fg)||!/^#?[0-9A-Fa-f]{6}$/.test(bg))return fg;
  if(cr(fg,bg)>=4.65)return fg;
  var darkBg=cr('#FFFFFF',bg)>cr('#000000',bg),target=darkBg?'#F8FAFC':'#0F172A';
  var f=rgb(fg),t=rgb(target);
  for(var s=1;s<=20;s++){var k=s/20,cand=hexRgb(f[0]+(t[0]-f[0])*k,f[1]+(t[1]-f[1])*k,f[2]+(t[2]-f[2])*k);if(cr(cand,bg)>=4.65)return cand;}
  return darkBg?'#FFFFFF':'#000000';
};
// 公开坐标单位为 EMU，底层 xfrm 则以毫米计。
var boundsOf=function(sh){
  try{
    var b={x:sh.GetPosX(),y:sh.GetPosY(),w:sh.GetWidth(),h:sh.GetHeight()};
    if([b.x,b.y,b.w,b.h].every(Number.isFinite)&&b.w>0&&b.h>0)return b;
  }catch(ignored){}
  try{
    var d=sh.Drawing||sh.Shape,t=d.getXfrm?d.getXfrm():d.spPr.xfrm;
    if([t.offX,t.offY,t.extX,t.extY].every(Number.isFinite)&&t.extX>0&&t.extY>0)
      return {x:t.offX*36000,y:t.offY*36000,w:t.extX*36000,h:t.extY*36000};
  }catch(ignored){}
  return null;
};
var shapeBgHex=function(sh){
  try{
    var f=sh.GetFill&&sh.GetFill();
    if(!f||!f.GetType||f.GetType()!=='solid')return '';
    if(f.UniFill&&f.UniFill.transparent===0)return '';
    var u=f.UniFill&&f.UniFill.fill&&f.UniFill.fill.color,c=u&&(u.color||u);
    if(c&&c.RGBA&&c.RGBA.R!==undefined)return hexRgb(c.RGBA.R,c.RGBA.G,c.RGBA.B);
    if(c&&c.r!==undefined)return hexRgb(c.r,c.g,c.b);
    var col=f.GetColor&&f.GetColor();
    if(col&&typeof col.GetHEX==='function'){var h=String(col.GetHEX()||'');if(/^[0-9A-Fa-f]{6}$/.test(h))return '#'+h.toUpperCase();}
  }catch(ignored){}
  return '';
};
var styleShape=function(sh,a){
  if(a.fillColor){if(typeof sh.SetFill==='function')sh.SetFill(fillOf(a.fillColor));else if(typeof sh.Fill==='function')sh.Fill(fillOf(a.fillColor));}
  var dc=sh.GetDocContent?sh.GetDocContent():sh.GetContent&&sh.GetContent();if(!dc)return;
  for(var j=0;j<dc.GetElementsCount();j++){var para=dc.GetElement(j);if(!para)continue;
    if(a.alignment&&typeof para.SetJc==='function')para.SetJc(a.alignment);
    for(var k=0;typeof para.GetElementsCount==='function'&&k<para.GetElementsCount();k++){
      var run=para.GetElement(k);if(!run)continue;
      if(a.fontFamily&&typeof run.SetFontFamily==='function')run.SetFontFamily(a.fontFamily);
      if(a.fontSizePt&&typeof run.SetFontSize==='function')run.SetFontSize(Math.round(a.fontSizePt*2));
      if(a.textColor&&typeof run.SetFill==='function')run.SetFill(fillOf(a.textColor));
      if(typeof a.bold==='boolean'&&typeof run.SetBold==='function')run.SetBold(a.bold);
    }
  }
};
var titleShape=function(sh,parts){var name=sh.GetName?sh.GetName():'';return !!(parts.title&&sh.GetInternalId()===parts.title.GetInternalId())||/^oo:[^:]+:(title|leftTitle|rightTitle)(:|$)/.test(name);};
var p=S.GetPresentation(),count=p.GetSlidesCount(),page=(args.slide||1)-1,pages=[],selected=[];
if(args.operation!=='slides.theme'&&(page<0||page>=count)){reply(false,'slide_not_found',null);return;}
if(args.operation==='slides.theme'){
  var range=args.slides||'all';
  if(range==='all'){for(var i=0;i<count;i++)pages.push(i);}
  else {var bad=false;range.split(',').forEach(function(part){var ends=part.split('-'),lo=+ends[0],hi=+(ends[1]||ends[0]);if(hi>count)bad=true;for(var n=lo;n<=hi;n++)if(pages.indexOf(n-1)<0)pages.push(n-1);});if(bad){reply(false,'slide_not_found',null);return;}}
}
if(args.operation==='slide.styleElement'){
  var slide=p.GetSlideByIndex(page),parts=partsOf(slide),target=args.target||'all';
  selected=slide.GetAllShapes().filter(function(sh){var title=titleShape(sh,parts);return target==='all'||(target==='title'?title:!title&&!!(sh.GetDocContent&&sh.GetDocContent()));});
  if(args.index){if(args.index>selected.length){reply(false,'element_not_found',null);return;}selected=[selected[args.index-1]];}
  if(!selected.length){reply(false,'element_not_found',null);return;}
}
edit(function(){
  if(args.operation==='slides.theme'){
    var palettes={businessBlue:['#F8FAFC','#0F2942','#334155','#1D4ED8'],darkTech:['#0F172A','#F8FAFC','#CBD5E1','#38BDF8'],warmEditorial:['#FAF7F2','#292524','#57534E','#B45309'],emeraldClean:['#F4FAF7','#064E3B','#334155','#059669']};
    var colors=palettes[args.palette||'businessBlue']||palettes.businessBlue;
    var v=args.visual;
    var fontOnly=args.fontFamily&&!args.palette&&!args.backgroundColor&&!args.titleColor&&!args.bodyColor&&!args.accentColor;
    if(fontOnly){
      pages.forEach(function(i){
        var sl=p.GetSlideByIndex(i);
        sl.GetAllShapes().forEach(function(sh){styleShape(sh,{fontFamily:args.fontFamily});});
        sl.GetAllTables().forEach(function(t){
          for(var r=0;r<t.GetRowsCount();r++)for(var c=0;c<t.GetRow(r).GetCellsCount();c++)
            t.GetRow(r).GetCell(c).GetContent().GetRange().SetFontFamily(args.fontFamily);
        });
      });
      return {slides:pages.length,fontFamily:args.fontFamily};
    }
    pages.forEach(function(i){
      var sl=p.GetSlideByIndex(i),parts=partsOf(sl),cover=i===0;
      var inverseEnd=v&&v.coverStyle==='split'&&sl.GetAllShapes().some(function(sh){return /^oo:(ending|summary):/.test(sh.GetName());});
      var slideBg=args.backgroundColor||(inverseEnd?v.primary:v?v.canvas:colors[0]);
      sl.SetBackground(fillOf(slideBg));
      var surfaces=[],texts=[];
      sl.GetAllShapes().forEach(function(sh,z){
        if(typeof sh.SetShadow==='function')sh.SetShadow(null);
        var shName=sh.GetName()||'',title=titleShape(sh,parts),role=shName.split(':')[2]||'',hasText=linesOf(sh).length;
        var existingBg=shapeBgHex(sh),box=boundsOf(sh);
        var a={fontFamily:args.fontFamily,textColor:title?(args.titleColor||colors[1]):(args.bodyColor||colors[2])};
        if(v){
          var hero=title&&cover,muted=/^(footer|subtitle|pageLabel|note|detail|card\d+detail)$/.test(role);
          a.fontFamily=args.fontFamily||(title?v.headingFont:v.bodyFont);
          a.textColor=title?(args.titleColor||(v.dark?v.ink:v.primary)):(args.bodyColor||(muted?v.muted:v.ink));
          if(hasText){
            if(role==='splitTitle'||role==='overview'||role==='splitTag'||role==='inverse'){a.textColor=v.onPrimary;}
            if(role==='badgeText'){a.textColor=v.ink;}
            if(role==='seal'){a.textColor='#FFFFFF';}
            if(/tag$|^step\dlabel$/.test(role)){var diag=/^oo:diagram:/.test(shName);a.textColor=diag?v.bodyInk:v.pillText;}
            if(role==='connector')a.textColor=v.accent;
            if(role==='note'&&/^oo:metrics:/.test(shName))a.textColor=v.highlight;
            if(role==='pointLead')a.textColor=v.ink;
            if(/value$|^eyebrow$|^number$/.test(role))a.textColor=v.accent;
            if(/^oo:cover:eyebrow:/.test(shName)&&v.coverStyle==='keynote')a.textColor=v.accent2;
            if(role==='number'){var onAccent=/^oo:(summary|ending|agenda|bullets):/.test(shName);a.textColor=onAccent?(v.dark?v.canvas:'#FFFFFF'):v.ink;}
            if(inverseEnd){a.textColor=role==='number'?v.primary:muted?v.onPrimaryMuted:v.onPrimary;}
            if(!/^oo:/.test(shName)){
              a.fontSizePt=hero?36:title?26:cover?20:18;
              a.bold=title;
              if(!kindOf(sh)&&!existingBg&&typeof sh.SetFill==='function')sh.SetFill(S.CreateNoFill());
            }
          }else if(!kindOf(sh)){
            a.fillColor=({card:v.cardBg,tint:v.cardElevated,rule:v.border,ring:v.cardElevated,pill:v.pillBg,node:v.cardElevated,coreNode:v.cardElevated,
                          panel:v.primary,green:v.accent2,orange:v.accent3})[role]||args.accentColor||v.accent;
            if(role==='ring'&&typeof sh.SetOutLine==='function')sh.SetOutLine(S.CreateStroke(9525,fillOf(v.border)));
            if(role==='card'&&sh.SetOutLine)sh.SetOutLine(S.CreateStroke(0,S.CreateNoFill()));
            if((role==='node'||role==='coreNode')&&sh.SetOutLine)
              sh.SetOutLine(S.CreateStroke(19050,fillOf(role==='coreNode'?v.accent2:v.accent)));
            if(inverseEnd&&role==='card')a.fillColor='#1B263C';
            if(inverseEnd&&role==='accent')a.fillColor='#96BBD8';
            if(role==='orbit'||role==='frame'){
              delete a.fillColor;sh.SetFill(S.CreateNoFill());sh.SetOutLine(S.CreateStroke(role==='orbit'?5715:9525,fillOf(v.border)));
            }
          }
        }else if(!kindOf(sh)&&!hasText){
          var panel=/^(card|tint|node|coreNode)$/.test(role);
          if(role==='orbit'||role==='frame'){sh.SetFill(S.CreateNoFill());existingBg='';}
          else a.fillColor=panel?(lum(slideBg)<0.25?'#1E293B':role==='card'?'#FFFFFF':'#F1F5F9'):(args.accentColor||colors[3]);
        }
        if(!hasText)styleShape(sh,a);
        var own=a.fillColor||shapeBgHex(sh);
        if(own&&box)surfaces.push({z:z,box:box,hex:own});
        if(hasText)texts.push({sh:sh,a:a,z:z,box:box,own:own});
      });
      // 只查文字下方的形状，避免把后来覆盖的前景对象当成底色。
      texts.forEach(function(t){
        var bg=t.own||slideBg;
        if(!t.own&&t.box){
          var x=t.box.x+t.box.w/2,y=t.box.y+t.box.h/2;
          for(var j=surfaces.length-1;j>=0;j--){
            var layer=surfaces[j],b=layer.box;
            if(layer.z<t.z&&x>=b.x&&x<=b.x+b.w&&y>=b.y&&y<=b.y+b.h){bg=layer.hex;break;}
          }
        }
        t.a.textColor=ensureContrast(t.a.textColor,bg);
        styleShape(t.sh,t.a);
      });
      if(!v)return;
      sl.GetAllDrawings().forEach(function(obj){
        if(typeof obj.SetShadow==='function'&&!(obj.GetDocContent))obj.SetShadow(null);
      });
      sl.GetAllTables().forEach(function(tbl){
        if(typeof tbl.SetShadow==='function')tbl.SetShadow(null);
        for(var r=0;r<tbl.GetRowsCount();r++)for(var c=0;c<tbl.GetColumnsCount();c++){
          var cell=tbl.GetRow(r).GetCell(c);if(!cell)continue;
          paintCell(cell,r,tbl.GetRowsCount(),v,fillOf);
          styleShape(cell,{fontFamily:args.fontFamily||v.bodyFont,textColor:ensureContrast(r?v.bodyInk:tableHeading(v),cellSurface(v,r)),bold:r===0});
        }
      });
      sl.GetAllCharts().forEach(function(ch){
        paintChart(ch,v,typeof ch.GetAllSeries==='function'?ch.GetAllSeries().length:1,
                      typeof ch.GetChartType==='function'?ch.GetChartType():'');
      });
    });
    return {slides:pages.length};
  }
  var sl=p.GetSlideByIndex(page),emu=function(key,fallback){return Math.round((has(args[key])?args[key]:fallback)*360000);};
  if(args.operation==='slide.styleElement'){selected.forEach(function(sh){styleShape(sh,args);});return {slide:page+1,elements:selected.length};}
  if(args.operation==='slide.insertShape'){
    var sh=S.CreateShape(args.shapeType==='arrowRight'?'rightArrow':args.shapeType,emu('widthCm',8),emu('heightCm',3),args.fillColor?fillOf(args.fillColor):S.CreateNoFill(),S.CreateStroke(args.strokeColor?12700:0,args.strokeColor?fillOf(args.strokeColor):S.CreateNoFill()));
    sh.SetPosition(emu('xCm',3),emu('yCm',5));
    if(has(args.text)){var para=sh.GetDocContent().GetElement(0),run=S.CreateRun();run.AddText(args.text);run.SetFontSize(40);if(args.textColor)run.SetFill(fillOf(args.textColor));para.AddElement(run);}
    sl.AddObject(sh);sh.SetShadow(null);return {slide:page+1,shapeType:args.shapeType};
  }
  var data=args.rows.map(function(row){return String(row).split(/[|,，]/);}),headers=args.headers||[];
  if(headers.length)data.unshift(headers);
  var tbl=S.CreateTable(data.length,data[0].length);
  if(!sl.AddObject(tbl))throw new Error('无法插入幻灯片表格');
  if(typeof tbl.SetShadow==='function')tbl.SetShadow(null);
  for(var r=0;r<data.length;r++)for(var c=0;c<data[r].length;c++){
    var cell=tbl.GetRow(r).GetCell(c),dc=cell.GetContent(),para=dc.GetElement(0),run=S.CreateRun();run.AddText(String(data[r][c]));run.SetFontSize(32);
    if(headers.length&&r===0){run.SetBold(true);if(typeof cell.SetShd==='function')cell.SetShd(fillOf(args.headerFill||'#DBEAFE'));}
    para.AddElement(run);
  }
  // 先挂到目标页，再按实际内容设置行列尺寸和位置，避免 resize 重置变换。
  for(var j=0;j<data[0].length;j++)tbl.SetColumnWidth(j,Math.round(emu('widthCm',27)/data[0].length));
  for(var i=0;i<data.length;i++)tbl.GetRow(i).SetHeight(Math.round(emu('heightCm',9)/data.length));
  tbl.SetSize(emu('widthCm',27),emu('heightCm',9));
  tbl.SetPosition(emu('xCm',3),emu('yCm',5));
  return {slide:page+1,rows:data.length,columns:data[0].length};
},'slide_updated');
