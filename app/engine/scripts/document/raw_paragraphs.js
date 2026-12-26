if(!B || !wordDoc()){reply(false,'editor_not_ready',null);return;}
var lines=B.GetDocument().GetAllParagraphs().map(function(p){
  // 只计入正文中的制表符与换行，不让引擎在段尾或表格单元格间补字符。
  return String(p.Paragraph.GetText({Numbering:false,ParaSeparator:'',TableCellSeparator:'',
    TableRowSeparator:'',TabSymbol:'\t',NewLineSeparator:'\n'})||'');
});
reply(true,'raw_paragraphs',{lines:lines});
