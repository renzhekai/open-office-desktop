var start=cellAt(args.start);if(!start){reply(false,'bad_address',{start:args.start});return;}
var sh=sheetOf(args.sheet);if(!sh){reply(false,'no_sheet',{sheet:args.sheet});return;}
var widest=args.rows.reduce(function(n,row){return Math.max(n,(row||[]).length);},1);
if(!inSheet(start.r+args.rows.length-1,start.c+widest-1)){reply(false,'outside_sheet',{start:args.start});return;}
var why={'-309':'reference','-300':'parentheses','-308':'parentheses','-301':'operator','-307':'operand','-302':'arguments','-303':'arguments'};
var definedSet={};
try{var dn=api.wbModel&&api.wbModel.DefinedNames&&api.wbModel.DefinedNames.Names;
  if(Array.isArray(dn))for(var di=0;di<dn.length;di++)if(dn[di]&&dn[di].Name)definedSet[String(dn[di].Name).toLowerCase()]=1;}catch(x){}
var sheetSet={};
try{for(var si=0;si<api.wbModel.getWorksheetCount();si++)sheetSet[String(api.wbModel.getWorksheet(si).getName()).toLowerCase()]=1;}catch(x){}
var formulaCells=[];
for(var fr=0;fr<args.rows.length;fr++){var cellsOf=args.rows[fr]||[];for(var fc=0;fc<cellsOf.length;fc++){var text=cellsOf[fc];
  if(typeof text!=='string'||text.charAt(0)!=='='||text.length<2)continue;
  var at=name(start.r+fr,start.c+fc),parsed=null,result=null;
  // B-134-2 写入前拦截未定义中文/裸名称（如 =收入*0.42、=预算-实际），排除字符串字面量、工作表名前缀与已定义名称。
  var bare=text.slice(1).replace(/"(?:""|[^"])*"/g,'').replace(/'(?:''|[^'])*'!/g,'');
  var cjkMatch=/([^\s+\-*/^=<>(),:&!%]+[\u4E00-\u9FFF][^\s+\-*/^=<>(),:&!%]*)/.exec(bare);
  if(cjkMatch){
    var tok=cjkMatch[1],afterIdx=cjkMatch.index+tok.length;
    var isSheetRef=(afterIdx<bare.length&&bare.charAt(afterIdx)==='!')&&!!sheetSet[tok.toLowerCase()];
    if(!isSheetRef&&!definedSet[tok.toLowerCase()]){
      reply(false,'bad_formula',{cell:at,formula:text.slice(0,200),why:'name',name:tok});return;
    }
  }
  try{parsed=new AscCommonExcel.parserFormula(text.slice(1),null,sh.worksheet);result=new AscCommonExcel.ParseResult([]);}catch(x){parsed=null;}
  if(!parsed)continue;
  if(!parsed.parse(false,null,result)){reply(false,'bad_formula',{cell:at,formula:text.slice(0,200),why:why[String(result.error)]||'syntax'});return;}
  var unknown=(parsed.outStack||[]).filter(function(e){return e instanceof AscCommonExcel.cUnknownFunction;});
  if(unknown.length){reply(false,'bad_formula',{cell:at,formula:text.slice(0,200),why:'function',function:String(unknown[0].name)});return;}
  formulaCells.push({r:start.r+fr,c:start.c+fc,cell:at,formula:text.slice(0,200)});}}
edit(function(){if(has(args.sheet))sh.SetActive();var n=0,f=0,width=0,texts=0,dates=[];
  for(var r=0;r<args.rows.length;r++){var row=args.rows[r]||[];width=Math.max(width,row.length);
    for(var c=0;c<row.length;c++){var v=row[c];if(v===null||v===undefined)continue;v=String(v);
      var kept=keepText(v);if(kept!==v)texts++;
      sh.GetRangeByNumber(start.r+r,start.c+c).SetValue(kept);n++;if(v.charAt(0)==='=')f++;
      // As in Excel, 1-2 and 3/4 become dates. That is said, in case a text was meant.
      if(/^[0-9]{1,2}[-\/][0-9]{1,2}$/.test(v)&&valueAt(sh.worksheet,start.r+r,start.c+c)!==v)dates.push({cell:name(start.r+r,start.c+c),text:v});}}
  return {sheet:sh.GetName(),cells:n,formulas:f,texts:texts,dates:dates.length,firstDate:dates[0],start:name(start.r,start.c),end:name(start.r+args.rows.length-1,start.c+Math.max(width,1)-1)};},'cells_set',
  function(res){
    if(!formulaCells.length)return res;
    var ws=sh.worksheet,errCount=0,firstErr=null,div0Count=0,firstDiv0=null;
    for(var i=0;i<formulaCells.length;i++){
      var fc=formulaCells[i],v=valueAt(ws,fc.r,fc.c).trim();
      if(/^#(NAME\?|REF!|VALUE!|N\/A)$/.test(v)){errCount++;if(!firstErr)firstErr={cell:fc.cell,formula:fc.formula,error:v};}
      else if(v==='#DIV/0!'){div0Count++;if(!firstDiv0)firstDiv0=fc.cell;}
    }
    if(errCount>0)return {refused:'formula_error',sheet:res.sheet,cells:res.cells,formulas:res.formulas,
      errorCount:errCount,firstCell:firstErr.cell,firstFormula:firstErr.formula,firstError:firstErr.error};
    if(div0Count>0){res.div0Count=div0Count;res.firstDiv0=firstDiv0;}
    return res;
  });
