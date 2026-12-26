var p=kinds('paragraph')[args.paragraph-1];
if(!p){reply(false,'no_paragraph',null);return;}
var s=String(p.GetText({Numbering:false})||'').replace(/[\r\n]+$/,'');
reply(true,'ok',{text:s.slice(0,20000),length:s.length,truncated:s.length>20000,paragraphs:1});
