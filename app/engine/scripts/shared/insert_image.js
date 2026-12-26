edit(function(){var A=AscBuilder[args.presentation?'Slide':'Word'].Api;
var img=A.CreateImage(args.dataUrl,args.imageWidth,args.imageHeight);
if(args.presentation){var slide=A.GetPresentation().GetSlideByIndex((args.slide||1)-1);if(!slide)throw new Error('幻灯片不存在');img.SetPosition((args.xCm||0)*360000,(args.yCm||0)*360000);slide.AddObject(img);}
else{var p=A.CreateParagraph();if(args.align)p.SetJc(args.align);p.AddDrawing(img);A.GetDocument().InsertContent([p]);}return {};},'image_inserted');
