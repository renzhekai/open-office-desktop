var f=__find__,rp=__replace__;if(!logic){reply(false,'editor_not_ready',null);return;}
var clear=function(){try{if(logic.ClearSearch)logic.ClearSearch();}catch(e){}};
var props=new AscCommon.CSearchSettings();props.SetText(f);props.SetMatchCase(true);
var engine=logic.Search(props);var n=engine?engine.Count:0;
if(!n){clear();reply(false,'not_found',{find:f});return;}
logic.ReplaceSearchElement(rp,true,null,false);clear();reply(true,'replaced',{count:n});
