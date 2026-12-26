var target=args.paragraph?kinds('paragraph')[args.paragraph-1]:null;
if(args.paragraph&&!target){reply(false,'no_paragraph',null);return;}
edit(function(){var d=B.GetDocument();
// 整段选区包含段落标记，折叠后引用会落在下一段。直接定位到正文段末。
if(target){logic.RemoveSelection();target.Paragraph.SetThisElementCurrent();target.Paragraph.MoveCursorToEndPos(false);}
var note=args.endnote?d.AddEndnote():d.AddFootnote();note.GetElement(0).AddText(args.text);return {};},'note_inserted');
