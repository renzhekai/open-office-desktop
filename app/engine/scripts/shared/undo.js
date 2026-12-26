if(api.asc_getCanUndo&&!api.asc_getCanUndo()){reply(false,'nothing_to_undo',null);return;}
api.Undo();reply(true,'undone',null);
