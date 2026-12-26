var s=api.asc_GetSelectedText(false,{Numbering:true});
s=(s===undefined||s===null)?'':String(s);var n=0;
try{if(s&&logic&&B&&logic.IsSelectionUse()){var r=B.GetDocument().GetRangeBySelect();
var ps=r&&r.GetAllParagraphs();n=ps?ps.length:0;}}catch(e){}
reply(true,'ok',{text:s.slice(0,20000),length:s.length,truncated:s.length>20000,paragraphs:n});
