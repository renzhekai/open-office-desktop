var p=S.GetPresentation(),n=p.GetSlidesCount(),out=[];
for(var i=0;i<n;i++){var sl=p.GetSlideByIndex(i),parts=partsOf(sl),o={slide:i+1,title:'',body:[]},other=[];
  if(n===1)o.blank=blankSlide(sl);
  var semantic=false,pendingLead='';
  p.GetSlideByIndex(i).GetAllShapes().forEach(function(s){
    var m=/^oo:(cover|agenda|section|bullets|compare|metrics|bento|diagram|timeline|table|chart|summary|ending):([a-zA-Z0-9]+)(?::.+)?$/.exec(s.GetName());if(!m)return;
    semantic=true;o.layout=m[1];var key=m[2],lines=linesOf(s),value=lines.join(' ');if(!value)return;
    if(key==='seal'||key==='badgeText'||key==='number'||key==='overview'||key==='connector')return;
    if(key==='inverse'){if(o.layout!=='cover')return;key='footer';}
    if(key==='pointLead'){pendingLead=value;return;}
    if(key==='point'&&pendingLead){lines[0]=pendingLead+lines[0];pendingLead='';}
    if(key==='splitTitle')key='title';
    if(key==='splitTag')key='eyebrow';
    var step=/^step([0-3])(label|title|detail)$/.exec(key);
    if(step){if(!o.steps)o.steps=[];var t=+step[1];o.steps[t]=o.steps[t]||{};o.steps[t][step[2]]=value;
      if(step[2]!=='label')o.body.push(value);return;}
    if(key==='point'){o.points=(o.points||[]).concat(lines);o.body=o.body.concat(lines);return;}
    if(key==='leftPoint'||key==='rightPoint'){var list=key+'s';o[list]=(o[list]||[]).concat(lines);o.body=o.body.concat(lines);return;}
    var card=/^card([0-3])(value|label|title|tag|detail)$/.exec(key);
    if(card){if(!o.cards)o.cards=[];var j=+card[1];o.cards[j]=o.cards[j]||{};o.cards[j][card[2]]=value;o.body.push(value);return;}
    if(key!=='rule')o[key]=value;
  });
  sl.GetAllTables().forEach(function(tbl){
    var rows=[];
    for(var r=0;r<tbl.GetRowsCount();r++){
      var row=[];
      for(var c=0;c<tbl.GetColumnsCount();c++){
        var cell=tbl.GetRow(r).GetCell(c);
        row.push(cell?String(cell.GetContent().GetText()||'').trim():'');
      }
      rows.push(row);other.push(row.join(' / '));
    }
    if(rows.length){o.headers=rows.shift();o.rows=rows;}
  });
  sl.GetAllCharts().forEach(function(ch){
    if(typeof ch.GetChartType==='function')o.chartType=ch.GetChartType();
    // 读取可编辑图表的当前缓存，避免把创建时的旧值作为新材料。
    if(!ch.Chart||typeof ch.Chart.getAllSeries!=='function')return;
    o.series=[];o.categories=[];
    ch.Chart.getAllSeries().forEach(function(ser){
      if(!ser.getNumPts)return;
      var name=ser.getSeriesName?ser.getSeriesName():'',values=[];
      ser.getNumPts().forEach(function(pt,k){
        if(pt.val==null||pt.val===''||!isFinite(+pt.val))return;
        values.push(+pt.val);
        if(!o.series.length&&ser.getCatName)o.categories.push(ser.getCatName(pt.idx==null?k:pt.idx));
      });
      if(values.length){o.series.push({name:name,values:values});other.push(name+' '+values.join(' / '));}
    });
    if(o.categories.length)other.push(o.categories.join(' / '));
  });
  if(semantic){
    sl.GetAllShapes().forEach(function(sh){if(!/^oo:/.test(sh.GetName()))other=other.concat(linesOf(sh));});
    if(other.length)o.other=other;out.push(o);continue;
  }
  if(parts.title)o.title=linesOf(parts.title).join(' ');
  if(parts.subtitle){var st=linesOf(parts.subtitle);if(st.length)o.subtitle=st.join(' ');}
  if(parts.body)o.body=linesOf(parts.body).slice(0,20);
  parts.others.forEach(function(shape){other=other.concat(linesOf(shape));});
  if(other.length)o.other=other.slice(0,20);out.push(o);}
reply(true,'slides',{count:n,current:current()+1,slides:out,truncated:false});
