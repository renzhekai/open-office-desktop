var found=B.GetDocument().Search(String(args.find),true)||[],list=[];
for(var i=0;i<found.length&&i<20;i++)list.push(looks(found[i]));
reply(found.length>0,found.length?'format_read':'not_found',{find:args.find,count:found.length,occurrences:list});
