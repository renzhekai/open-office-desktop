// The editor's own "smart" replacement keeps each paragraph's and run's formatting; it needs at
// least as many new paragraphs as are selected, otherwise the HTML paste (merged into the last
// paragraph) is used.
var t=__text__,expected=__expected__;if(!logic||!B){reply(false,'editor_not_ready',null);return;}
if(!logic.IsSelectionUse()){reply(false,'no_selection',null);return;}
var norm=function(x){return String(x||'').replace(/\s+/g,'');};
if(expected!==null&&norm(api.asc_GetSelectedText(false,{}))!==norm(expected)){reply(false,'selection_changed',null);return;}
var r=B.GetDocument().GetRangeBySelect();var ps=r&&r.GetAllParagraphs();var n=ps&&ps.length?ps.length:1;
var parts=t.replace(/\r\n?/g,'\n').split('\n').filter(function(l){return l.trim()!=='';});
if(!parts.length){reply(false,'invalid_argument',null);return;}
var ok=function(){__collapse__;reply(true,'replaced_selection',{length:t.length,paragraphs:parts.length});};
var plugins=window.g_asc_plugins;
if(parts.length<n||!plugins||!api.pluginMethod_ReplaceTextSmart){pasteHtml(paras(parts.join('\n')),{MergeLast:true},ok);return;}
var old=plugins.onPluginMethodReturn,finished=false;
var finish=function(good){if(finished)return;finished=true;plugins.onPluginMethodReturn=old;
if(good)ok();else reply(false,'replace_timeout',null);};
plugins.onPluginMethodReturn=function(){finish(true);};
setTimeout(function(){finish(false);},12000);
api.pluginMethod_ReplaceTextSmart(parts,'\t','\r\n');
