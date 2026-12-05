/* Open Office: the writing feel inside the text editor (ONLYOFFICE's word editor).
 *
 * The document is drawn on a canvas, so nothing here touches the document itself:
 * the effects are small layers over the canvas, and every change goes through the
 * editor's own actions (undoable like any edit).
 *   - Typing: a new character floats in (100 ms: from small, low and soft to sharp),
 *     a deleted one fades away (105 ms). The editor draws the character first; a
 *     cover in the paper's colour hides it while a copy of it animates on top.
 *   - Caret: glides to its new place after typing or clicking, and blinks softly.
 *   - Selection toolbar: after selecting text with the mouse, bold / italic /
 *     underline, heading 1 / 2 and "问 AI" (hands the selection to the assistant).
 *   - "# ", "## ", "### " at the start of an empty paragraph make it a heading,
 *     "> " a quote; one undo brings the characters back.
 * The host runs this file when a document is ready and then calls
 * window.__openOfficeFeel.configure({typing, toolbar, markdown, reduced, dark}).
 */
(function () {
  'use strict';
  var W = window;
  if (W.__openOfficeFeel) return;
  var api = W.editor || (W.Asc && W.Asc.editor);
  var common = W.AscCommon;
  if (!api || !common || !api.WordControl) return;
  if (common.c_oEditorId && api.editorId !== common.c_oEditorId.Word) return;
  if (typeof api.isPdfEditor === 'function' && api.isPdfEditor()) return;
  var wc = api.WordControl;
  var dd = wc.m_oDrawingDocument;
  var ld = wc.m_oLogicDocument;
  if (!dd || !ld || typeof dd.CheckTargetDraw !== 'function' || typeof wc.OnPaint !== 'function') return;

  var cfg = { typing: true, toolbar: true, markdown: true, reduced: false, dark: false };
  var stats = { revealed: 0, faded: 0, headings: 0, toolbarShown: 0, glides: 0, errors: 0, lastError: '' };
  var lastUserInput = 0;
  var pendingReveals = [];
  var pendingTyped = null;
  var pendingDelete = null;
  var composeStart = null;
  var glideTimer = 0;
  var bar = null;
  var lastPointer = { x: 0, y: 0 };
  var canRead = true;

  var now = function () { return Date.now(); };
  var effectsOn = function () { return cfg.typing && !cfg.reduced; };
  var fail = function (e) { stats.errors++; stats.lastError = String((e && e.message) || e).slice(0, 200); };
  var mainView = function () { return document.getElementById('id_main_view'); };
  var viewer = function () { return document.getElementById('id_viewer'); };
  var ratio = function () { return (common.AscBrowser && common.AscBrowser.retinaPixelRatio) || W.devicePixelRatio || 1; };

  /* ---------- styles ---------- */
  var style = document.createElement('style');
  style.id = 'oo-feel-style';
  style.textContent = [
    '#id_target_cursor.oo-feel-caret{border-radius:1px;transition:opacity 110ms ease-out,visibility 0s}',
    '#id_target_cursor.oo-feel-caret.oo-glide{transition:left 80ms cubic-bezier(.22,.9,.3,1),top 80ms cubic-bezier(.22,.9,.3,1),height 85ms ease,opacity 110ms ease-out,visibility 0s}',
    '#id_target_cursor.oo-feel-caret[style*="visibility: hidden"]{opacity:0;transition:opacity 180ms ease-in,visibility 0s linear 180ms}',
    '.oo-feel-cover,.oo-feel-glyph,.oo-feel-ghost{position:absolute;pointer-events:none;z-index:3}',
    '@keyframes oo-glyph-in{0%{opacity:.08;transform:translateY(3.5px) scale(.84);filter:blur(2.6px) drop-shadow(0 0 5px rgba(38,99,235,.45))}' +
      '58%{opacity:1;transform:translateY(-.5px) scale(1.045);filter:blur(0) drop-shadow(0 0 3px rgba(38,99,235,.18))}' +
      '100%{opacity:1;transform:none;filter:none}}',
    '.oo-feel-glyph{transform-origin:50% 75%;animation:oo-glyph-in 100ms cubic-bezier(.34,1.3,.64,1) both;will-change:transform,opacity,filter}',
    '@keyframes oo-glyph-out{0%{opacity:.78;transform:none;filter:none}100%{opacity:0;transform:translateY(-4px) scale(.72);filter:blur(2.5px)}}',
    '.oo-feel-ghost{transform-origin:50% 50%;animation:oo-glyph-out 105ms cubic-bezier(.4,0,1,1) both;will-change:transform,opacity,filter}',
    '.oo-feel-bar{position:fixed;z-index:10000;display:flex;align-items:center;gap:2px;padding:4px;border-radius:10px;' +
      'font:13px/1 "Microsoft YaHei UI","Segoe UI",sans-serif;background:#fff;color:#1f2328;user-select:none;' +
      'box-shadow:0 8px 24px rgba(15,23,42,.14),0 1px 3px rgba(15,23,42,.12)}',
    '.oo-feel-bar.oo-pop{animation:oo-bar-in 190ms cubic-bezier(.34,1.56,.64,1) both}',
    '@keyframes oo-bar-in{0%{opacity:0;transform:translateY(4px) scale(.94)}100%{opacity:1;transform:none}}',
    '.oo-feel-bar button{all:unset;box-sizing:border-box;height:28px;min-width:28px;padding:0 7px;border-radius:7px;display:inline-flex;' +
      'align-items:center;justify-content:center;gap:4px;cursor:pointer;color:inherit;font:inherit}',
    '.oo-feel-bar button:hover{background:rgba(15,23,42,.06)}',
    '.oo-feel-bar button:active{transform:scale(.94)}',
    '.oo-feel-bar button[aria-pressed="true"]{background:rgba(38,99,235,.12);color:#2663eb}',
    '.oo-feel-bar button.oo-ai{color:#2663eb;font-weight:600;padding:0 9px}',
    '.oo-feel-bar .oo-sep{width:1px;height:16px;margin:0 3px;background:rgba(15,23,42,.12)}',
    '.oo-feel-bar.oo-dark{background:#2a2d33;color:#e8eaed;box-shadow:0 8px 24px rgba(0,0,0,.45),0 1px 3px rgba(0,0,0,.4)}',
    '.oo-feel-bar.oo-dark button:hover{background:rgba(255,255,255,.08)}',
    '.oo-feel-bar.oo-dark button[aria-pressed="true"]{background:rgba(78,141,251,.2);color:#4e8dfb}',
    '.oo-feel-bar.oo-dark button.oo-ai{color:#4e8dfb}',
    '.oo-feel-bar.oo-dark .oo-sep{background:rgba(255,255,255,.14)}'
  ].join('\n');
  document.head.appendChild(style);

  /* ---------- canvas helpers ---------- */
  // A region of the editor canvas in device pixels, from main-view (CSS) coordinates.
  function region(left, top, width, height) {
    var r = ratio();
    var x = Math.max(0, Math.floor(left * r) - 1), y = Math.max(0, Math.floor(top * r) - 1);
    var w = Math.ceil((left + width) * r) + 1 - x, h = Math.ceil((top + height) * r) + 1 - y;
    return { x: x, y: y, w: Math.max(1, w), h: Math.max(1, h), r: r };
  }

  function read(rg) {
    if (!canRead) return null;
    var v = viewer();
    if (!v) return null;
    try {
      return v.getContext('2d').getImageData(rg.x, rg.y, rg.w, rg.h);
    } catch (e) {
      canRead = false; // a canvas the page may not read: no character effects, the caret still glides
      return null;
    }
  }

  // The paper colour (the most common colour) and the ink as an alpha mask over it, so the
  // copy blends back exactly into what the editor drew and a glow follows the letter shapes.
  function keyOut(image) {
    var d = image.data, counts = {}, best = null, bestCount = 0, i;
    for (i = 0; i < d.length; i += 4) {
      if (d[i + 3] < 250) continue;
      var key = (d[i] << 16) | (d[i + 1] << 8) | d[i + 2];
      var c = (counts[key] || 0) + 1;
      counts[key] = c;
      if (c > bestCount) { bestCount = c; best = key; }
    }
    if (best === null) return null;
    var br = (best >> 16) & 255, bg = (best >> 8) & 255, bb = best & 255;
    var far = 0, ir = 0, ig = 0, ib = 0;
    for (i = 0; i < d.length; i += 4) {
      var dist = Math.abs(d[i] - br) + Math.abs(d[i + 1] - bg) + Math.abs(d[i + 2] - bb);
      if (dist > far) { far = dist; ir = d[i]; ig = d[i + 1]; ib = d[i + 2]; }
    }
    if (far < 60) return null; // nothing drawn here (a space, or the same colour)
    var out = new ImageData(image.width, image.height), o = out.data;
    for (i = 0; i < d.length; i += 4) {
      var a = (Math.abs(d[i] - br) + Math.abs(d[i + 1] - bg) + Math.abs(d[i + 2] - bb)) / far;
      o[i] = ir; o[i + 1] = ig; o[i + 2] = ib; o[i + 3] = Math.min(255, Math.round(a * 255));
    }
    return { paper: 'rgb(' + br + ',' + bg + ',' + bb + ')', ink: out };
  }

  function layer(className, rg, image) {
    var c = document.createElement('canvas');
    c.className = className;
    c.width = rg.w; c.height = rg.h;
    c.style.left = (rg.x / rg.r) + 'px';
    c.style.top = (rg.y / rg.r) + 'px';
    c.style.width = (rg.w / rg.r) + 'px';
    c.style.height = (rg.h / rg.r) + 'px';
    if (image) c.getContext('2d').putImageData(image, 0, 0);
    return c;
  }

  function settle(nodes, el, ms) {
    var done = false;
    var clean = function () {
      if (done) return;
      done = true;
      for (var i = 0; i < nodes.length; i++) if (nodes[i].parentNode) nodes[i].parentNode.removeChild(nodes[i]);
    };
    el.addEventListener('animationend', clean, { once: true });
    setTimeout(clean, ms);
  }

  /* ---------- typing ---------- */
  // Right after the editor drew the new characters (same frame): cover them, animate a copy.
  function reveal(item) {
    var host = mainView();
    if (!host) return;
    var rg = region(item.left, item.top, item.width, item.height);
    var image = read(rg);
    if (!image) return;
    var keyed = keyOut(image);
    if (!keyed) return;
    var cover = document.createElement('div');
    cover.className = 'oo-feel-cover';
    cover.style.left = (rg.x / rg.r) + 'px';
    cover.style.top = (rg.y / rg.r) + 'px';
    cover.style.width = (rg.w / rg.r) + 'px';
    cover.style.height = (rg.h / rg.r) + 'px';
    cover.style.background = keyed.paper;
    var glyph = layer('oo-feel-glyph', rg, keyed.ink);
    host.appendChild(cover);
    host.appendChild(glyph);
    settle([cover, glyph], glyph, 220);
    stats.revealed++;
  }

  // The caret moved after typing: what was typed lies between the old and the new place.
  function noteTyped(typed, l, t, h) {
    var left, width;
    if (Math.abs(t - typed.t) < 1.5 && l > typed.l + 0.5) {
      left = typed.l; width = l - typed.l;
    } else if (t > typed.t + 1.5 && l > 0) {
      width = Math.min(l, h * 1.05 * Math.min(typed.count, 3)); // wrapped onto the next line
      left = l - width;
    } else {
      return;
    }
    if (width < 1 || width > h * 30) return; // pasted text and the like: no animation
    pendingReveals.push({ left: left, top: t, width: width, height: h, time: now() });
  }

  function printable(codes) {
    if (!codes || !codes.length || codes.length > 40) return 0;
    var n = 0;
    for (var i = 0; i < codes.length; i++) {
      var c = codes[i];
      if (c > 32 && c !== 160 && c !== 0x3000) n++;
    }
    return n;
  }

  function markTyping(count) {
    if (!effectsOn() || !count) return;
    if (ld.IsSelectionUse()) return; // typing over a selection: the text moves around
    pendingTyped = { l: dd.TargetHtmlElementLeft, t: dd.TargetHtmlElementTop, count: count, time: now() };
  }

  // Backspace: copy the character before the caret while it is still drawn.
  function markDelete() {
    pendingDelete = null;
    if (!effectsOn() || ld.IsSelectionUse()) return;
    var el = dd.TargetHtmlElement;
    var h = parseFloat(el && el.style.height) || 0;
    if (!h || (el && el.style.transform)) return;
    var l = dd.TargetHtmlElementLeft, t = dd.TargetHtmlElementTop, w = h * 1.4;
    var rg = region(Math.max(0, l - w), t, Math.min(w, l), h);
    var image = read(rg);
    if (!image) return;
    pendingDelete = { l: l, t: t, h: h, rg: rg, image: image, time: now() };
  }

  function fadeDeleted(del, l, t) {
    if (Math.abs(t - del.t) >= 1.5 || l >= del.l - 0.5 || now() - del.time > 500) return;
    var host = mainView();
    if (!host) return;
    var r = del.rg.r;
    var from = Math.max(0, Math.floor(l * r) - del.rg.x);
    var to = Math.min(del.rg.w, Math.ceil(del.l * r) - del.rg.x + 1);
    if (to - from < 2) return;
    var crop = document.createElement('canvas');
    crop.width = del.rg.w; crop.height = del.rg.h;
    var cx = crop.getContext('2d');
    cx.putImageData(del.image, 0, 0);
    var part = cx.getImageData(from, 0, to - from, del.rg.h);
    var keyed = keyOut(part);
    if (!keyed) return;
    var ghost = layer('oo-feel-ghost', { x: del.rg.x + from, y: del.rg.y, w: to - from, h: del.rg.h, r: r }, keyed.ink);
    host.appendChild(ghost);
    settle([ghost], ghost, 200);
    stats.faded++;
  }

  /* ---------- hooks into the editor ---------- */
  var origTarget = dd.CheckTargetDraw;
  dd.CheckTargetDraw = function () {
    var el = this.TargetHtmlElement;
    var oldL = this.TargetHtmlElementLeft, oldT = this.TargetHtmlElementTop;
    var glide = effectsOn() && now() - lastUserInput < 400;
    if (el) {
      el.classList.toggle('oo-feel-caret', effectsOn());
      el.classList.toggle('oo-glide', glide);
    }
    var result = origTarget.apply(this, arguments);
    try {
      var l = this.TargetHtmlElementLeft, t = this.TargetHtmlElementTop;
      var h = parseFloat(el && el.style.height) || 0;
      if (glide && el) {
        if (el.style.transform || Math.abs(l - oldL) > 700 || Math.abs(t - oldT) > 300) {
          el.classList.remove('oo-glide'); // far jumps and turned text: no slide
        } else {
          if (l !== oldL || t !== oldT) stats.glides++;
          clearTimeout(glideTimer);
          glideTimer = setTimeout(function () { el.classList.remove('oo-glide'); }, 140);
        }
      }
      if (pendingTyped) {
        var typed = pendingTyped;
        pendingTyped = null;
        if (now() - typed.time < 500 && h) noteTyped(typed, l, t, h);
      }
      if (pendingDelete) {
        var del = pendingDelete;
        pendingDelete = null;
        fadeDeleted(del, l, t);
      }
    } catch (e) { fail(e); }
    return result;
  };

  var origPaint = wc.OnPaint;
  wc.OnPaint = function () {
    var result = origPaint.apply(this, arguments);
    if (pendingReveals.length) {
      var items = pendingReveals;
      pendingReveals = [];
      for (var i = 0; i < items.length; i++) {
        try { if (now() - items[i].time < 300) reveal(items[i]); } catch (e) { fail(e); }
      }
    }
    return result;
  };

  var origEnter = api.asc_enterText;
  api.asc_enterText = function (codes) {
    try { markTyping(printable(codes)); } catch (e) { fail(e); }
    var heading = null;
    try { heading = markdownBefore(codes); } catch (e) { fail(e); }
    var result = origEnter.apply(this, arguments);
    if (heading) {
      try { markdownAfter(heading); } catch (e) { fail(e); }
    }
    return result;
  };

  if (typeof api.asc_correctEnterText === 'function') {
    var origCorrect = api.asc_correctEnterText;
    api.asc_correctEnterText = function (removed, codes) {
      try { markTyping(printable(codes)); } catch (e) { fail(e); }
      return origCorrect.apply(this, arguments);
    };
  }

  // Chinese and other input methods: what was composed appears when the composition ends.
  if (typeof api.Begin_CompositeInput === 'function' && typeof api.End_CompositeInput === 'function') {
    var origBegin = api.Begin_CompositeInput;
    api.Begin_CompositeInput = function () {
      try {
        composeStart = ld.IsSelectionUse() ? null : { l: dd.TargetHtmlElementLeft, t: dd.TargetHtmlElementTop };
      } catch (e) { composeStart = null; }
      return origBegin.apply(this, arguments);
    };
    var origEnd = api.End_CompositeInput;
    api.End_CompositeInput = function () {
      var start = composeStart;
      composeStart = null;
      var result = origEnd.apply(this, arguments);
      try {
        var el = dd.TargetHtmlElement, h = parseFloat(el && el.style.height) || 0;
        if (start && effectsOn() && h) noteTyped({ l: start.l, t: start.t, count: 3 }, dd.TargetHtmlElementLeft, dd.TargetHtmlElementTop, h);
      } catch (e) { fail(e); }
      return result;
    };
  }

  var origKey = api.onKeyDown;
  api.onKeyDown = function (e) {
    try {
      if (e && e.keyCode === 8 && !e.ctrlKey && !e.altKey && !e.metaKey && !e.shiftKey) markDelete();
    } catch (x) { fail(x); }
    return origKey.apply(this, arguments);
  };

  /* ---------- Markdown headings ---------- */
  var marks = { '#': 'Heading 1', '##': 'Heading 2', '###': 'Heading 3', '>': 'Quote' };

  // Before the space goes in: is the paragraph exactly "#", "##", "###" or ">" with the caret at its end?
  function markdownBefore(codes) {
    if (!cfg.markdown || !codes || codes.length !== 1 || codes[0] !== 32) return null;
    if (ld.IsSelectionUse()) return null;
    var para = ld.GetCurrentParagraph && ld.GetCurrentParagraph();
    if (!para || typeof para.GetText !== 'function') return null;
    if (para.IsCursorAtEnd && !para.IsCursorAtEnd()) return null;
    var text = String(para.GetText() || '').replace(/[\r\n]+$/, '');
    var name = marks[text];
    if (!name || !ld.Styles || !ld.Styles.GetStyleIdByName(name)) return null;
    return { name: name, length: text.length + 1, para: para };
  }

  // After the space: remove the marks and set the style, as one undoable step.
  function markdownAfter(heading) {
    if (ld.GetCurrentParagraph() !== heading.para) return;
    var text = String(heading.para.GetText() || '').replace(/[\r\n]+$/, '');
    if (text.length !== heading.length) return;
    if (ld.Document_Is_SelectionLocked(common.changestype_Remove, null, true)) return;
    pendingReveals = [];
    ld.StartAction(W.AscDFH ? W.AscDFH.historydescription_Document_SetParagraphStyle : 0);
    for (var i = 0; i < heading.length; i++) ld.Remove(-1, true, false, false, false);
    ld.SetParagraphStyle(heading.name, true);
    ld.FinalizeAction();
    stats.headings++;
  }

  /* ---------- selection toolbar ---------- */
  var sparkle = '<svg width="14" height="14" viewBox="0 0 16 16" aria-hidden="true"><path fill="currentColor" ' +
    'd="M8 1.5l1.4 3.6 3.6 1.4-3.6 1.4L8 11.5 6.6 7.9 3 6.5l3.6-1.4zM13 10l.6 1.5 1.4.5-1.4.6-.6 1.4-.5-1.4-1.5-.6 1.5-.5z"/></svg>';

  function buildBar() {
    var b = document.createElement('div');
    b.className = 'oo-feel-bar';
    b.setAttribute('role', 'toolbar');
    b.setAttribute('aria-label', '文字工具');
    b.innerHTML =
      '<button type="button" data-act="bold" title="加粗（Ctrl+B）" aria-pressed="false"><b>B</b></button>' +
      '<button type="button" data-act="italic" title="斜体（Ctrl+I）" aria-pressed="false"><i style="font-family:Georgia,serif">I</i></button>' +
      '<button type="button" data-act="underline" title="下划线（Ctrl+U）" aria-pressed="false"><u>U</u></button>' +
      '<span class="oo-sep"></span>' +
      '<button type="button" data-act="h1" title="标题 1" aria-pressed="false">H1</button>' +
      '<button type="button" data-act="h2" title="标题 2" aria-pressed="false">H2</button>' +
      '<span class="oo-sep"></span>' +
      '<button type="button" data-act="ai" class="oo-ai" title="把选中的文字交给 AI 助手">' + sparkle + '问 AI</button>';
    // Keep the editor's focus and selection: the toolbar never takes the mouse press.
    b.addEventListener('mousedown', function (e) { e.preventDefault(); e.stopPropagation(); }, true);
    b.addEventListener('pointerdown', function (e) { e.stopPropagation(); }, true);
    b.addEventListener('click', function (e) {
      var button = e.target && e.target.closest ? e.target.closest('button') : null;
      if (!button) return;
      e.preventDefault();
      e.stopPropagation();
      try { act(button.getAttribute('data-act')); } catch (x) { fail(x); }
    });
    document.body.appendChild(b);
    return b;
  }

  function headingId(name) { return ld.Styles && ld.Styles.GetStyleIdByName(name); }

  function currentStyle() {
    var p = ld.GetCurrentParagraph && ld.GetCurrentParagraph();
    return p && p.Style_Get ? p.Style_Get() : null;
  }

  function refreshBar() {
    if (!bar) return;
    var pr = ld.GetCalculatedTextPr ? ld.GetCalculatedTextPr() : null;
    var style = currentStyle();
    var set = function (act, on) {
      var b = bar.querySelector('[data-act="' + act + '"]');
      if (b) b.setAttribute('aria-pressed', on ? 'true' : 'false');
    };
    set('bold', pr && pr.Bold);
    set('italic', pr && pr.Italic);
    set('underline', pr && pr.Underline);
    set('h1', style && style === headingId('Heading 1'));
    set('h2', style && style === headingId('Heading 2'));
  }

  function act(name) {
    var pr = ld.GetCalculatedTextPr ? ld.GetCalculatedTextPr() : {};
    if (name === 'bold') api.put_TextPrBold(!pr.Bold);
    else if (name === 'italic') api.put_TextPrItalic(!pr.Italic);
    else if (name === 'underline') api.put_TextPrUnderline(!pr.Underline);
    else if (name === 'h1' || name === 'h2') {
      var target = name === 'h1' ? 'Heading 1' : 'Heading 2';
      if (!headingId(target)) return;
      // The whole paragraph becomes the heading (put_Style would give a partly selected
      // paragraph the heading's character style, as Word does with linked styles).
      if (ld.Document_Is_SelectionLocked(common.changestype_Paragraph_Properties)) return;
      ld.StartAction(W.AscDFH ? W.AscDFH.historydescription_Document_SetParagraphStyle : 0);
      ld.SetParagraphStyle(currentStyle() === headingId(target) ? 'Normal' : target, false);
      ld.FinalizeAction();
    } else if (name === 'ai') {
      hideBar();
      try {
        W.AscDesktopEditor.execCommand('openoffice:feel', JSON.stringify({ action: 'askAi' }));
      } catch (x) { fail(x); }
      return;
    }
    refreshBar();
  }

  function hideBar() {
    if (bar) bar.style.display = 'none';
  }

  function editable() {
    if (api.isViewMode) return false;
    if (typeof api.isRestrictionView === 'function' && api.isRestrictionView()) return false;
    return true;
  }

  function showBar() {
    if (!cfg.toolbar || !editable()) return;
    if (!ld.IsSelectionUse() || (ld.IsSelectionEmpty && ld.IsSelectionEmpty())) return;
    if (ld.IsTextSelectionUse && !ld.IsTextSelectionUse()) return;
    var text = api.asc_GetSelectedText ? String(api.asc_GetSelectedText() || '') : '';
    if (!text.replace(/\s+/g, '')) return;
    var bounds = ld.GetSelectionBounds && ld.GetSelectionBounds();
    if (!bounds || !bounds.Start || !bounds.End) return;
    var host = mainView();
    if (!host) return;
    var box = host.getBoundingClientRect();
    var top = dd.ConvertCoordsToCursor4(bounds.Start.X, bounds.Start.Y, bounds.Start.Page, true);
    var bottom = dd.ConvertCoordsToCursor4(bounds.End.X, bounds.End.Y + bounds.End.H, bounds.End.Page, true);
    if (!top || !bottom || top.Error || bottom.Error) return;
    if (!bar) bar = buildBar();
    bar.classList.toggle('oo-dark', !!cfg.dark);
    bar.style.display = 'flex';
    bar.style.visibility = 'hidden';
    refreshBar();
    var w = bar.offsetWidth, h = bar.offsetHeight;
    var x = Math.min(Math.max(lastPointer.x - w / 2, box.left + 6), box.right - w - 6);
    var y = box.top + top.Y - h - 10;
    if (y < box.top + 4) y = Math.min(box.top + bottom.Y + 10, box.bottom - h - 6);
    bar.style.left = Math.round(x) + 'px';
    bar.style.top = Math.round(y) + 'px';
    bar.style.visibility = 'visible';
    bar.classList.remove('oo-pop');
    if (!cfg.reduced) {
      void bar.offsetWidth; // restart the pop
      bar.classList.add('oo-pop');
    }
    stats.toolbarShown++;
  }

  /* ---------- the person's input ---------- */
  var inBar = function (e) { return bar && e.target && bar.contains(e.target); };
  document.addEventListener('keydown', function (e) {
    lastUserInput = now();
    if (!inBar(e)) hideBar();
  }, true);
  // The editor works with pointer events and cancels them, so no mousedown/mouseup arrive.
  document.addEventListener('pointerdown', function (e) {
    if (inBar(e)) return;
    lastUserInput = now();
    hideBar();
  }, true);
  document.addEventListener('pointerup', function (e) {
    if (inBar(e) || e.button !== 0) return;
    var host = mainView();
    if (!host || !host.contains(e.target)) return;
    lastPointer = { x: e.clientX, y: e.clientY };
    setTimeout(function () { try { showBar(); } catch (x) { fail(x); } }, 30);
  }, true);
  document.addEventListener('wheel', hideBar, { capture: true, passive: true });
  W.addEventListener('blur', hideBar);
  W.addEventListener('resize', hideBar);

  W.__openOfficeFeel = {
    configure: function (options) {
      options = options || {};
      for (var k in cfg) if (Object.prototype.hasOwnProperty.call(options, k)) cfg[k] = !!options[k];
      var el = dd.TargetHtmlElement;
      if (el && !effectsOn()) el.classList.remove('oo-feel-caret', 'oo-glide');
      if (!cfg.toolbar) hideBar();
      if (bar) bar.classList.toggle('oo-dark', !!cfg.dark);
      return JSON.stringify(cfg);
    },
    state: function () {
      return {
        config: cfg, stats: stats, canRead: canRead,
        toolbar: !!(bar && bar.style.display !== 'none'),
        toolbarRect: bar && bar.style.display !== 'none' ? bar.getBoundingClientRect().toJSON() : null
      };
    }
  };
})();
