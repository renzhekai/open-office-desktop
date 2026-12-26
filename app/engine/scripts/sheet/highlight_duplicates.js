var box=rangeOf(api.wbModel.getActiveWs(),args.range);
if(has(args.range))box=area(args.range);
if(!box){reply(false,'bad_address',null);return;}
edit(function(){
 var range=boxName(box),rule=C.GetActiveSheet().GetRange(range).GetFormatConditions().AddUniqueValues();
 rule.SetDupeUnique('xlDuplicate');rule.SetFillColor(C.CreateColorFromRGB(255,209,204));
 return {range:range};
},'conditional_format');
