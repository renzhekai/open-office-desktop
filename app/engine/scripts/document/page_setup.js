var a=args,doc=B.GetDocument(),sections=doc.GetAllSections&&doc.GetAllSections();
if(!sections||!sections.length)sections=[doc.GetFinalSection()];
var paper={A4:[11906,16838],A3:[16838,23811],B5:[10319,14570],Letter:[12240,15840]};
var sides=['Left','Top','Right','Bottom'],cm=function(n){return Math.round(n*567);};
var margins=sides.some(function(s){return has(a['margin'+s+'Cm']);});
edit(function(){
  for(var i=0;i<sections.length;i++){
    var sec=sections[i],raw=sec.Section||{};
    if(a.paperSize||a.orientation){
      var page=raw.PageSize||{},w=sec.GetPageWidth?sec.GetPageWidth():Math.round(page.W*1440/25.4);
      var h=sec.GetPageHeight?sec.GetPageHeight():Math.round(page.H*1440/25.4);
      var dims=paper[a.paperSize]||(w&&h?[Math.min(w,h),Math.max(w,h)]:paper.A4);
      var portrait=a.orientation?a.orientation==='portrait':!(w>h);
      sec.SetPageSize(dims[portrait?0:1],dims[portrait?1:0],portrait);
    }
    if(margins){
      var old=sec.GetPageMargins&&sec.GetPageMargins();
      var values=sides.map(function(side,index){
        var v=a['margin'+side+'Cm'],getter='GetPageMargin'+side;
        if(has(v))return cm(v);
        if(sec[getter])return sec[getter]();
        if(old){
          if(has(old[side]))return old[side];
          if(has(old[side.toLowerCase()]))return old[side.toLowerCase()];
          if(has(old[index]))return old[index];
        }
        return raw.PageMargins&&has(raw.PageMargins[side])?Math.round(raw.PageMargins[side]*1440/25.4):1440;
      });
      sec.SetPageMargins(values[0],values[1],values[2],values[3]);
    }
    if(has(a.columns)||has(a.columnSpacingCm)){
      var count=+a.columns||(sec.GetColumnsCount&&sec.GetColumnsCount())||(raw.Columns&&raw.Columns.Num)||1;
      sec.SetEqualColumns(count,has(a.columnSpacingCm)?cm(a.columnSpacingCm):720);
    }
  }
  if(a.watermark==='none')doc.RemoveWatermark();else if(a.watermark)doc.InsertWatermark(a.watermark,true);
  pageColor(a.pageBackground);
  return {sections:sections.length};
},'page_setup');
