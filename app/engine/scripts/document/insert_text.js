// Plain text at the cursor uses the editor's text paste. HTML (converted Markdown) and "after"
// use the editor's HTML paste; "after" moves to the end of the current paragraph (or of the
// selection's last paragraph) and starts a new one, unless the cursor already sits in an empty one.
var t=__text__,h=__html__,pos=__position__;
var done=function(){if(!h&&typeof args!=='undefined'&&args.pageBackground)pageColor(args.pageBackground);
reply(true,'inserted',{length:t.length});};
if(pos==='replaceDocument'){if(!logic||!h){reply(false,'editor_not_ready',null);return;}
logic.SelectAll();if(!logic.IsSelectionUse()){reply(false,'selection_changed',null);return;}}
if(pos==='end'){
  if(!logic||!B){reply(false,'editor_not_ready',null);return;}
  logic.RemoveSelection();
  var doc=B.GetDocument(),n=doc.GetElementsCount();
  if(n&&doc.GetElement(n-1).GetClassType()==='table'){
    if(!doc.Push(B.CreateParagraph())){reply(false,'no_position',null);return;}
  }
  doc.MoveCursorToEnd();
  pos='after';
}
if(pos==='after'){if(!logic||!B){reply(false,'editor_not_ready',null);return;}
var empty=false;if(!logic.IsSelectionUse()){var cp=logic.GetCurrentParagraph();var ap=cp&&B.GetByInternalId(cp.GetId());
empty=!!ap&&ap.GetText().replace(/[\r\n]/g,'')==='';}
if(!h)h=paras(t);if(!empty){if(!afterParagraph()){reply(false,'no_position',null);return;}h='<p></p>'+h;}}
if(h){__paste__;return;}
api.asc_PasteData(1,t,undefined,undefined,undefined,done,undefined,
function(){reply(false,'selection_locked',null);});
