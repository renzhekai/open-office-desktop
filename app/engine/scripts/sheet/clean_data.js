var ws=api.wbModel.getActiveWs(),sh=C.GetActiveSheet(),used=usedOf(ws);
var box=has(args.range)?area(args.range):used;
if(!box||box.r1<0||box.c1<0||box.r2>=1048576||box.c2>=16384){reply(false,'bad_address',null);return;}
var endRow=Math.min(used.r2,box.r2),endCol=Math.min(used.c2,box.c2);
var drop=bool(args.removeEmptyRows),trim=bool(args.trim),numbers=bool(args.numbers),sep=args.delimiter;
if((endRow-box.r1+1)*(drop?used.c2+1:Math.max(0,endCol-box.c1+1))>500000){
  reply(false,'clean_large',null);return;
}
var writes=[],remove=[],converted=0,split=0;
var occupied=function(cell){return cell.getFormula()||String(cell.getValueWithoutFormat()).trim()!=='';};
// 撤销和样式会扩大工作表的物理范围。仅删除数据边界以内的空行。
if(drop){
  var hasContent=function(row){
    for(var col=0;col<=used.c2;col++){
      var x=ws.getCell3(row,col);
      if(x.getFormula()||String(x.getValueWithoutFormat())!=='')return true;
    }
    return false;
  };
  while(endRow>=box.r1&&!hasContent(endRow))endRow--;
  if(!has(args.range))while(box.r1<=endRow&&!hasContent(box.r1))box.r1++;
}
for(var r=box.r1;r<=endRow;r++){
  var empty=drop,first=writes.length;
  for(var c=drop?0:box.c1;c<=(drop?used.c2:endCol);c++){
    var cell=ws.getCell3(r,c);
    if(occupied(cell))empty=false;
    if(c<box.c1||c>endCol||cell.getFormula()||cell.getType()!==AscCommon.CellValueType.String)continue;
    var raw=String(cell.getValueWithoutFormat()),parts=sep&&c===box.c1?raw.split(sep):[raw];
    if(parts.length>1)split++;
    for(var k=0;k<parts.length;k++){
      if(k){
        if(c+k>=16384){reply(false,'bad_address',null);return;}
        var target=ws.getCell3(r,c+k);
        if(target.getFormula()||String(target.getValueWithoutFormat())!==''||ws.getMergedByCell(r,c+k)){
          reply(false,'clean_occupied',{cell:name(r,c+k)});return;
        }
      }
      var text=trim?parts[k].trim():parts[k];
      // Numbers people type: 1,200  ￥300  $5.50  １２ (full width).
      var money=false,grouped=false,plain=text;
      if(numbers){
        plain=text.trim().replace(/[\uFF10-\uFF19\uFF0B\uFF0D\uFF0E\uFF0C\uFF04]/g,function(ch){return String.fromCharCode(ch.charCodeAt(0)-65248);})
          .replace(/^([+-]?)([\u00A5\uFFE5$])\s*/,function(all,sign,mark){money=mark==='$'?'$':'\u00A5';return sign;});
        if(/^[+-]?[1-9]\d{0,2}(?:,\d{3})+(?:\.\d+)?$/.test(plain)){grouped=true;plain=plain.replace(/,/g,'');}
      }
      var asNumber=numbers&&/^[+-]?(?:0|[1-9]\d*)(?:\.\d+)?$/.test(plain)
          &&plain.replace(/^[+-]?0*\.?0*/,'').replace('.','').length<=15&&isFinite(Number(plain));
      if(!asNumber&&parts.length===1&&text===raw)continue;
      if(ws.getMergedByCell(r,c)){reply(false,'clean_merged',{cell:name(r,c)});return;}
      var decimals=(plain.split('.')[1]||'').length;
      writes.push({r:r,c:c+k,text:asNumber?plain:text,num:asNumber,format:!money&&!grouped?'General'
        :(money?'"'+money+'"':'')+'#,##0'+(decimals?'.'+new Array(decimals+1).join('0'):'')});
      if(asNumber)converted++;
    }
  }
  if(empty){remove.push(r);writes.length=first;}
}
var counts={cells:writes.length,removed:remove.length,converted:converted,split:split};
if(!writes.length&&!remove.length){reply(true,'clean_data',counts);return;}
edit(function(){
  writes.forEach(function(w){
    var dst=sh.GetRangeByNumber(w.r,w.c);
    if(w.num){dst.SetNumberFormat(w.format);dst.SetValue(Number(w.text));}
    else if(w.text==='')dst.ClearContents();
    else dst.SetValue("'"+w.text);
  });
  for(var j=remove.length-1;j>=0;j--){
    var last=remove[j];
    while(j>0&&remove[j-1]===remove[j]-1)j--;
    sh.GetRange('A'+(remove[j]+1)+':A'+(last+1)).GetEntireRow().Delete('up');
  }
  return counts;
},'clean_data');
