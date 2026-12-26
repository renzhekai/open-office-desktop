if(api.asc_getCanRedo&&!api.asc_getCanRedo()){reply(false,'nothing_to_redo',null);return;}
api.Redo();reply(true,'redone',null);
