var title='合并汇总',data=[],header='',count=0,budget=500000;
if(C.GetSheet(title)){reply(false,'sheet_exists',{name:title});return;}
for(var i=0;i<api.wbModel.getWorksheetCount();++i){
 var ws=api.wbModel.getWorksheet(i),box=usedOf(ws),rows=[],width=0;
 budget-=(1+box.r2)*(1+box.c2);
 if(budget<0){reply(false,'too_many_cells',null);return;}
 for(var r=0;r<=box.r2;r++){
   var row=[];
   for(var c=0;c<=box.c2;c++){
     var v=ws.getCell3(r,c).getValue();
     row.push(typeof v!=='string'?v:v.charAt(0)==='='?"'"+v:keepText(v));
   }
   while(row.length&&String(row[row.length-1])==='')row.pop();
   if(row.length){width=Math.max(width,row.length);rows.push(row);}
 }
 if(!rows.length)continue;
 var key=JSON.stringify(rows[0]);
 if(width!==rows[0].length||(count&&header!==key)){reply(false,'incompatible',null);return;}
 if(count++)rows.shift();header=key;
 rows.forEach(function(row){while(row.length<width)row.push('');data.push(row);});
}
if(count<2){reply(false,'incompatible',null);return;}
edit(function(){
 C.AddSheet(title);var made=C.GetSheet(title);made.SetActive();
 made.GetRange('A1:'+name(data.length-1,data[0].length-1)).SetValue(data);
 return {sheets:count,rows:data.length};
},'combined');
