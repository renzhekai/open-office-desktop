var title=String(args.name||'').trim();
if(!sheetName(title)){reply(false,'bad_sheet_name',{name:args.name});return;}
if(C.GetSheet(title)){reply(false,'sheet_exists',{name:title});return;}
edit(function(){var list=C.GetSheets();if(list.length)list[list.length-1].SetActive(); // a new sheet goes last
  C.AddSheet(title);var made=C.GetSheet(title);if(!made)return {refused:'not_added',name:title};
  made.SetActive();return {name:title,sheets:C.GetSheets().map(function(s){return s.GetName();})};},'sheet_added');
