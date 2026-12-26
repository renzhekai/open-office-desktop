// Spreadsheets, through the editor's spreadsheet builder API (AscBuilder.Cell.Api) and,
// for reading, its workbook model. Addresses are A1 notation.
var C=window.AscBuilder&&AscBuilder.Cell&&AscBuilder.Cell.Api;
if(!C||!api.wbModel){reply(false,'editor_not_ready',null);return;}
var colOf=function(letters){var n=0;letters=letters.toUpperCase();for(var i=0;i<letters.length;i++)n=n*26+(letters.charCodeAt(i)-64);return n-1;};
var letterOf=function(c){var s='';c++;while(c>0){var m=(c-1)%26;s=String.fromCharCode(65+m)+s;c=Math.floor((c-1)/26);}return s;};
// A worksheet ends at XFD1048576. The editor would take an address beyond it, and lose it on saving.
var inSheet=function(r,c){return r>=0&&r<1048576&&c>=0&&c<16384;};
var cellAt=function(text){var m=/^\$?([A-Za-z]{1,3})\$?([0-9]{1,7})$/.exec(String(text||''));if(!m)return null;
  var at={r:+m[2]-1,c:colOf(m[1])};return inSheet(at.r,at.c)?at:null;};
// What to hand to SetValue so that the cell keeps the text as it is. A cell holds 15 digits of a
// number: an identity card, bank card or order number would get zeros at its end, and 00123 or
// +8613800000000 would lose its first characters. Those stay text, as with a leading ' in Excel.
var keepText=function(v){return /^0[0-9]+$/.test(v)||/^[0-9]{16,}$/.test(v)||/^\+[0-9]{6,}$/.test(v)?"'"+v:v;};
var area=function(text){var parts=String(text||'').split(':'),a=cellAt(parts[0]),b=parts.length>1?cellAt(parts[1]):a;
  if(!a||!b)return null;return {r1:Math.min(a.r,b.r),c1:Math.min(a.c,b.c),r2:Math.max(a.r,b.r),c2:Math.max(a.c,b.c)};};
var name=function(r,c){return letterOf(c)+(r+1);};
var hexOfRgb=function(v){var h=(v&0xFFFFFF).toString(16).toUpperCase();while(h.length<6)h='0'+h;return '#'+h;};
// The sheet a command is for: the one named (made active by the change, so the person sees it), or the active one.
var sheetOf=function(text){if(!has(text))return C.GetActiveSheet();return C.GetSheet(String(text))||null;};
var usedOf=function(ws){return {r1:0,c1:0,r2:Math.max(ws.getRowsCount()-1,0),c2:Math.max(ws.getColsCount()-1,0)};};
var boxName=function(b){return name(b.r1,b.c1)+':'+name(b.r2,b.c2);};
var columnOf=function(text){var m=/^\$?([A-Za-z]{1,3})(\$?[0-9]{1,7})?$/.exec(String(text||'').trim());
  var c=m?colOf(m[1]):-1;return c<16384?c:-1;};
var valueAt=function(ws,r,c){return String(ws.getCell3(r,c).getValue());};
var numeric=function(v){return v!==''&&!isNaN(Number(v));};
// A header row when it is not said: every cell of the first row is a text that is not a number.
var headerOf=function(ws,box,given){if(has(given))return bool(given);
  for(var c=box.c1;c<=box.c2;c++){var v=valueAt(ws,box.r1,c);if(v===''||numeric(v))return false;}return box.r2>box.r1;};
// A column named by its letter (C, C1) or by its header in the first row of the range ("销售额").
var columnIn=function(ws,box,text){var t=String(text||'').trim();if(!t)return -1;
  for(var c=box.c1;c<=box.c2;c++)if(valueAt(ws,box.r1,c).trim()===t)return c;return columnOf(t);};
// The range a sort, filter or clean-up works on: the one given, or what the sheet uses; one row
// is never meant (small models write "A1:Z1"), so that is taken as not given.
var rangeOf=function(ws,text){if(!has(text))return usedOf(ws);var b=area(text);if(b&&b.r1===b.r2)return usedOf(ws);return b;};
var sheetName=function(t){return t.length>0&&t.length<=31&&!/[\[\]:*?\/\\]/.test(t)&&t.charAt(0)!=="'"&&t.charAt(t.length-1)!=="'";};
