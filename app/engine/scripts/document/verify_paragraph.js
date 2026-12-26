var target=kinds('paragraph')[args.paragraph-1];
if(!target || !args.expected || String(target.GetText({Numbering:false})||'').replace(/[\r\n]+$/,'')!==args.expected){
  reply(false,'selection_changed',null);return;}
target.Select();
