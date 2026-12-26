var sh=sheetOf(args.sheet);if(!sh){reply(false,'no_sheet',{sheet:args.sheet});return;}
var title=String(args.name||'').trim(),before=sh.GetName();
if(!sheetName(title)){reply(false,'bad_sheet_name',{name:args.name});return;}
if(title===before){reply(false,'unchanged_name',{name:title});return;}
if(C.GetSheet(title)){reply(false,'sheet_exists',{name:title});return;}
edit(function(){sh.SetName(title);if(sh.GetName()!==title)return {refused:'not_renamed',name:title};return {before:before,name:title};},'sheet_renamed');
