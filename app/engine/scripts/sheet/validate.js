var sh=sheetOf(args.sheet);if(!sh){reply(false,'no_sheet',{sheet:args.sheet});return;}
if(!area(args.range)){reply(false,'bad_address',{range:args.range});return;}
edit(function(){
  if(has(args.sheet))sh.SetActive();
  var g=sh.GetRange(args.range);
  if(g&&typeof g._checkProtection==='function'&&!g._checkProtection())return {refused:'validation_failed'};
  if(!g||typeof g.GetValidation!=='function')return {refused:'validation_unavailable'};
  var validation=g.GetValidation();
  if(!validation||typeof validation.Add!=='function')return {refused:'validation_unavailable'};
  // 不删除已设置的验证规则。Builder 接受列表数组并自行引用、转义与记录历史。
  if(Array.isArray(validation.validations)&&validation.validations.some(function(v){return v.ranges&&v.ranges.length;}))
    return {refused:'validation_exists'};
  var added=validation.Add('xlValidateList',undefined,undefined,args.list);
  if(!added||(typeof validation.GetType==='function'&&validation.GetType()!=='xlValidateList'))
    return {refused:'validation_failed'};
  return {sheet:sh.GetName(),range:args.range,items:args.list.length};
},'validated');
