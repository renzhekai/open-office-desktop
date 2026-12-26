var a=args,found=B.GetDocument().Search(String(a.find),true)||[];
if(!found.length){reply(false,'not_found',{find:a.find});return;}
edit(function(){var n=Math.min(found.length,100);for(var i=0;i<n;i++)textFormat(found[i],a);return{count:n,total:found.length};},'formatted');
