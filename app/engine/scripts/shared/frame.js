// Every command runs inside this frame: it answers the host through
// AscDesktopEditor.execCommand("openoffice:command"), which arrives as an EXECUTE_COMMAND event
// of the same view, and never throws into the page.
//
// pasteHtml: the editor's HTML paste gives each new paragraph's mark (the look its list number or
// bullet takes) the HTML's font and size without a change record, and the desktop save and PDF
// export replay the change records over the file, so the marks were lost there: list numbers came
// out in 11pt 等线 beside 16pt 仿宋 text (seen 2026-12-06). keepMarks records each new paragraph's
// mark as it already is, inside the paste's own undo step (an undo shows nothing different); only if
// that step was already handed to the save does it get its own.
(function(){var id=__id__;
function reply(ok,code,value){try{window.AscDesktopEditor.execCommand('openoffice:command',
JSON.stringify({id:id,ok:ok,code:code,value:value}));}catch(e){}}
try{var api=(window.Asc&&window.Asc.editor)||window.editor;
if(!api){reply(false,'editor_not_ready',null);return;}
var B=window.AscBuilder&&AscBuilder.Word&&AscBuilder.Word.Api;
var logic=api.WordControl&&api.WordControl.m_oLogicDocument;
var esc=function(x){return x.replace(/&/g,'&amp;').replace(/</g,'&lt;').replace(/>/g,'&gt;');};
var paras=function(x){return x.replace(/\r\n?/g,'\n').split('\n').filter(function(l){return l.trim()!=='';})
.map(function(l){return '<p>'+esc(l)+'</p>';}).join('');};
var wordDoc=function(){return !!(logic&&logic.GetAllParagraphs&&logic.IsDocumentEditor&&logic.IsDocumentEditor());};
var paraIds=function(){var s={};if(wordDoc())logic.GetAllParagraphs({All:true}).forEach(function(p){s[p.GetId()]=1;});return s;};
var keepMarks=function(before){try{var H=AscCommon.History,
C=AscDFH.changesFactory&&AscDFH.changesFactory[AscDFH.historyitem_TextPr_Value];
if(!C||!wordDoc()||!H.CanAddChanges())return;
var fresh=logic.GetAllParagraphs({All:true}).filter(function(p){
return !before[p.GetId()]&&p.TextPr&&p.TextPr.Value&&!p.TextPr.Value.Is_Empty();});
if(!fresh.length)return;if(H.SavedIndex!==null&&H.SavedIndex>=H.Index)H.Create_NewPoint(0);
fresh.forEach(function(p){var v=p.TextPr.Value;H.Add(new C(p.TextPr,v.Copy(),v));});}catch(e){}};
var pasteHtml=function(h,o,cb){var before=paraIds();
api._pluginMethod_PasteHtml(h,function(){keepMarks(before);if(cb)cb();},o);};
var afterParagraph=function(){var p=null;
if(logic.IsSelectionUse()){var r=B.GetDocument().GetRangeBySelect();var ps=r&&r.GetAllParagraphs();if(ps&&ps.length)p=ps[ps.length-1];}
else{var c=logic.GetCurrentParagraph();if(c)p=B.GetByInternalId(c.GetId());}
if(!p)return false;p.Select();logic.MoveCursorRight(false,false);return true;};
__body__
}catch(e){reply(false,'script_error',String((e&&e.message)||e).slice(0,300));}})();
