// Top-level paragraphs and tables, without touching the selection: headings keep a Markdown
// marker, list numbers stay, table rows become "| a | b |" lines.
if(!B){reply(false,'editor_not_ready',null);return;}
var d=B.GetDocument(),out=[],n=d.GetElementsCount();
for(var i=0;i<n;i++){var e=d.GetElement(i),k=e.GetClassType();
if(k==='paragraph'){var st=e.GetStyle(),nm=st?st.GetName():'';var m=/^(?:heading|\u6807\u9898)\s*(\d)/i.exec(nm);
var x=e.GetText({Numbering:true}).replace(/[\r\n]+$/,'');out.push((m?new Array(+m[1]+1).join('#')+' ':'')+x);}
else if(k==='table'){for(var r=0;r<e.GetRowsCount();r++){var row=e.GetRow(r),cells=[];
for(var c=0;c<row.GetCellsCount();c++)cells.push(row.GetCell(c).GetContent().GetText({}).replace(/[\r\n]+/g,' ').trim());
out.push('| '+cells.join(' | ')+' |');}}
else{try{out.push(e.GetContent().GetText({}).replace(/[\r\n]+$/,''));}catch(x){}}}
var text=out.join('\n');
reply(true,'read',{text:text.slice(0,40000),tail:text.length>40000?text.slice(-950):undefined,length:text.length,truncated:text.length>40000,blocks:n});
