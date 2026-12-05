/* Open Office: the writing feel inside ONLYOFFICE's editors.
 *
 * The documents are drawn on canvases, so nothing here touches a document itself:
 * the effects are small layers over the canvas, and every change goes through the
 * editor's own actions (undoable like any edit).
 * Text documents:
 *   - Typing: a new character floats in (100 ms: from small, low and soft to sharp),
 *     a deleted one fades away (105 ms). The editor draws the character first; a
 *     cover in the paper's colour hides it while a copy of it animates on top.
 *   - Caret: glides to its new place after typing or clicking, and blinks softly.
 *   - Selection: the highlight follows the mouse smoothly; a line that joins grows in,
 *     a line that leaves fades out (turned text keeps the editor's own drawing).
 *   - Selection toolbar: after selecting text with the mouse, bold / italic /
 *     underline, heading 1 / 2 and "问 AI" (hands the selection to the assistant).
 *   - "# ", "## ", "### " at the start of an empty paragraph make it a heading,
 *     "> " a quote; one undo brings the characters back.
 *   - Focus (off unless switched on): everything but the current paragraph (or the
 *     selection) is dimmed.
 *   - Typewriter (off unless switched on): while typing, the line stays a little
 *     above the middle of the window.
 * Spreadsheets: the frame of the selected cells springs to its new place.
 * Presentations: going to another slide brings it in with a short fade and slide.
 * The host runs this file when a document is ready and then calls
 * window.__openOfficeFeel.configure({typing, toolbar, markdown, focus, typewriter, motion, reduced, dark}).
 */
(function () {
  'use strict';
  var W = window;
  if (W.__openOfficeFeel) return;
  var api = W.editor || (W.Asc && W.Asc.editor);
  var common = W.AscCommon;
  if (!api || !common) return;
  if (typeof api.isPdfEditor === 'function' && api.isPdfEditor()) return;
  var ids = common.c_oEditorId || { Word: 0, Spreadsheet: 1, Presentation: 2 };
  var kind = api.editorId === ids.Word ? 'word' : api.editorId === ids.Spreadsheet ? 'cell' :
    api.editorId === ids.Presentation ? 'slide' : '';
  if (!kind) return;

  var cfg = { typing: true, toolbar: true, markdown: true, focus: false, typewriter: false, motion: true, reduced: false, dark: false };
  var stats = { errors: 0, lastError: '' };
  var now = function () { return Date.now(); };
  var fail = function (e) { stats.errors++; stats.lastError = String((e && e.message) || e).slice(0, 200); };
  var ratio = function () { return (common.AscBrowser && common.AscBrowser.retinaPixelRatio) || W.devicePixelRatio || 1; };
  var has = function (o, k) { return Object.prototype.hasOwnProperty.call(o, k); };
  var addStyle = function (lines) {
    var s = document.createElement('style');
    s.id = 'oo-feel-style';
    s.textContent = lines.join('\n');
    document.head.appendChild(s);
  };
  var remove = function (el) { if (el && el.parentNode) el.parentNode.removeChild(el); };
  // Insert a layer right after an editor element, at the same stacking level.
  var placeAfter = function (layer, ref, host) {
    if (ref && ref.parentNode === host) {
      var z = W.getComputedStyle(ref).zIndex;
      if (z && z !== 'auto') layer.style.zIndex = z;
      host.insertBefore(layer, ref.nextSibling);
    } else {
      host.appendChild(layer);
    }
  };

  var part = null;
  try {
    part = kind === 'word' ? word() : kind === 'cell' ? cell() : slide();
  } catch (e) {
    part = null;
  }
  if (!part) return;

  W.__openOfficeFeel = {
    kind: kind,
    configure: function (options) {
      options = options || {};
      for (var k in cfg) if (has(cfg, k) && has(options, k)) cfg[k] = !!options[k];
      try { part.configure(); } catch (e) { fail(e); }
      return JSON.stringify(cfg);
    },
    state: function () {
      var s = { kind: kind, config: cfg, stats: stats };
      try { part.state(s); } catch (e) { fail(e); }
      return s;
    }
  };

  /* ================= text documents ================= */
  function word() {
    if (!api.WordControl) return null;
    var wc = api.WordControl;
    var dd = wc.m_oDrawingDocument;
    var ld = wc.m_oLogicDocument;
    if (!dd || !ld || typeof dd.CheckTargetDraw !== 'function' || typeof wc.OnPaint !== 'function') return null;

    stats.revealed = 0; stats.faded = 0; stats.headings = 0; stats.toolbarShown = 0; stats.glides = 0;
    stats.selectionDraws = 0; stats.focusMoves = 0; stats.typewriterScrolls = 0;
    var lastUserInput = 0;
    var pendingReveals = [];
    var pendingTyped = null;
    var pendingDelete = null;
    var composeStart = null;
    var glideTimer = 0;
    var bar = null;
    var lastPointer = { x: 0, y: 0 };
    var canRead = true;

    var effectsOn = function () { return cfg.typing && !cfg.reduced; };
    var mainView = function () { return document.getElementById('id_main_view'); };
    var viewer = function () { return document.getElementById('id_viewer'); };

    /* ---------- styles ---------- */
    addStyle([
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
      '.oo-feel-bar.oo-dark .oo-sep{background:rgba(255,255,255,.14)}',
      '.oo-feel-sel{position:absolute;left:0;top:0;width:0;height:0;pointer-events:none;opacity:.2}',
      '.oo-feel-sel>div{position:absolute;background:rgb(51,102,204);pointer-events:none}',
      '.oo-feel-focus{position:absolute;left:0;top:0;width:0;height:0;pointer-events:none;opacity:0;transition:opacity 280ms ease}',
      '.oo-feel-focus.oo-on{opacity:.64}',
      '.oo-feel-focus>div{position:absolute;pointer-events:none}'
    ]);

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
        typewriter();
        focusUpdate(); // the caret moved without a repaint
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
      try { placeBoxes(); focusUpdate(); } catch (e) { fail(e); }
      return result;
    };

    var origEnter = api.asc_enterText;
    api.asc_enterText = function (codes) {
      lastKeyEdit = now();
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
        lastKeyEdit = now();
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
        if (e && (e.keyCode === 13 || e.keyCode === 8 || e.keyCode === 46) && !e.ctrlKey && !e.altKey && !e.metaKey) lastKeyEdit = now();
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

    /* ---------- smooth selection ---------- */
    // The editor draws a selection as one rectangle per line (millimetres on a page) into
    // its overlay. With the effects on, those rectangles become layers that move to their
    // places; the group has the editor's 20% so overlapping edges stay one colour.
    var selHost = null;
    var boxes = [];
    var collected = null;
    var sawSelection = false;
    var loop = 0;
    var loopLast = 0;
    var matrix = common.global_MatrixTransformer;

    var smoothOn = function () { return effectsOn(); };

    function geometry(p) {
      var page = dd.m_arrPages && dd.m_arrPages[p];
      var d = page && page.drawingPage;
      if (!d || !page.width_mm || !page.height_mm) return null;
      return { d: d, kx: (d.right - d.left) / page.width_mm, ky: (d.bottom - d.top) / page.height_mm };
    }

    function selLayer() {
      if (selHost && selHost.parentNode) return selHost;
      var host = mainView();
      if (!host) return null;
      selHost = document.createElement('div');
      selHost.className = 'oo-feel-sel';
      placeAfter(selHost, document.getElementById('id_viewer_overlay'), host);
      return selHost;
    }

    function drawBox(b) {
      var g = geometry(b.p);
      var s = b.el.style;
      if (!g) { s.display = 'none'; return; }
      var d = g.d, l, t, w, h;
      if (b.rest) {
        // The editor's own rounding, so a settled line covers exactly its pixels.
        var r = ratio();
        var x0 = (d.left + g.kx * b.x) >> 0, y0 = (d.top + g.ky * b.y) >> 0;
        var x1 = (d.left + g.kx * (b.x + b.w)) >> 0, y1 = (d.top + g.ky * (b.y + b.h)) >> 0;
        l = ((r * x0) >> 0) / r; t = ((r * y0) >> 0) / r;
        w = (((x1 - x0 + 1) * r) >> 0) / r; h = (((y1 - y0 + 1) * r) >> 0) / r;
      } else {
        l = d.left + g.kx * b.x; t = d.top + g.ky * b.y; w = g.kx * b.w; h = g.ky * b.h;
      }
      s.display = '';
      s.left = l + 'px';
      s.top = t + 'px';
      s.width = Math.max(0, w) + 'px';
      s.height = Math.max(0, h) + 'px';
      s.opacity = b.op >= 0.999 ? '' : String(b.op);
    }

    function newBox(r) {
      var el = document.createElement('div');
      selLayer().appendChild(el);
      var g = geometry(r.p);
      return { p: r.p, x: r.x, y: r.y, w: g ? Math.min(r.w, 18 / g.kx) : r.w, h: r.h, op: 0.45, rest: false, el: el, dying: 0 };
    }

    // Each new rectangle takes the layer of the same line (same page, overlapping height).
    function setBoxes(rects) {
      var live = [], next = [], i, j;
      for (i = 0; i < boxes.length; i++) if (!boxes[i].dying) live.push(boxes[i]);
      for (i = 0; i < rects.length; i++) {
        var r = rects[i], best = -1, bestDist = Infinity;
        for (j = 0; j < live.length; j++) {
          var c = live[j];
          if (!c || c.p !== r.p) continue;
          var dist = Math.abs(c.ty - r.y);
          if (dist < Math.max(c.th, r.h) * 0.6 && dist < bestDist) { best = j; bestDist = dist; }
        }
        var b = best >= 0 ? live[best] : newBox(r);
        if (best >= 0) live[best] = null;
        if (b.tx !== r.x || b.ty !== r.y || b.tw !== r.w || b.th !== r.h) b.rest = false;
        b.tx = r.x; b.ty = r.y; b.tw = r.w; b.th = r.h;
        next.push(b);
      }
      var t = now();
      for (j = 0; j < live.length; j++) {
        if (live[j]) { live[j].dying = t; live[j].from = live[j].op; next.push(live[j]); }
      }
      for (i = 0; i < boxes.length; i++) if (boxes[i].dying) next.push(boxes[i]);
      boxes = next;
      stats.selectionDraws++;
      kick();
    }

    function clearBoxes(fade) {
      var t = now();
      for (var i = 0; i < boxes.length; i++) {
        if (!fade) remove(boxes[i].el);
        else if (!boxes[i].dying) { boxes[i].dying = t; boxes[i].from = boxes[i].op; }
      }
      if (!fade) boxes = [];
      else kick();
    }

    function stepBoxes(dt) {
      var a = 1 - Math.exp(-55 * dt), t = now(), busy = false, keep = [];
      for (var i = 0; i < boxes.length; i++) {
        var b = boxes[i];
        if (b.dying) {
          b.op = b.from * (1 - (t - b.dying) / 95);
          if (b.op <= 0.01) { remove(b.el); continue; }
          drawBox(b);
          keep.push(b);
          busy = true;
          continue;
        }
        if (!b.rest) {
          b.x += (b.tx - b.x) * a; b.y += (b.ty - b.y) * a;
          b.w += (b.tw - b.w) * a; b.h += (b.th - b.h) * a;
          b.op += (1 - b.op) * a;
          var g = geometry(b.p);
          if (!g || (Math.abs(b.tx - b.x) * g.kx < 0.35 && Math.abs(b.ty - b.y) * g.ky < 0.35 &&
              Math.abs(b.tw - b.w) * g.kx < 0.35 && Math.abs(b.th - b.h) * g.ky < 0.35 && b.op > 0.98)) {
            b.x = b.tx; b.y = b.ty; b.w = b.tw; b.h = b.th; b.op = 1; b.rest = true;
          } else {
            busy = true;
          }
        }
        drawBox(b);
        keep.push(b);
      }
      boxes = keep;
      return busy;
    }

    function placeBoxes() {
      for (var i = 0; i < boxes.length; i++) drawBox(boxes[i]);
    }

    function kick() {
      if (loop) return;
      loopLast = W.performance.now();
      loop = W.requestAnimationFrame(frame);
    }

    function frame(t) {
      loop = 0;
      var dt = Math.min(Math.max((t - loopLast) / 1000, 0), 0.05);
      loopLast = t;
      var busy = false;
      try { busy = stepBoxes(dt); } catch (e) { fail(e); }
      try { busy = stepFocus() || busy; } catch (e) { fail(e); }
      if (busy) loop = W.requestAnimationFrame(frame);
    }

    var origStartSel = dd.private_StartDrawSelection;
    var origAddSel = dd.AddPageSelection;
    var origEndSel = dd.private_EndDrawSelection;
    var origOverlay = wc.OnUpdateOverlay;
    var canSmooth = typeof origStartSel === 'function' && typeof origAddSel === 'function' &&
      typeof origEndSel === 'function' && typeof origOverlay === 'function';
    if (canSmooth) {
      dd.private_StartDrawSelection = function (overlay, isSelect2) {
        if (isSelect2 !== true) {
          sawSelection = true;
          collected = null;
          try { collected = smoothOn() && selLayer() ? [] : null; } catch (e) { fail(e); }
        }
        return origStartSel.apply(this, arguments);
      };
      dd.AddPageSelection = function (pageIndex, x, y, w, h) {
        var turned = this.TextMatrix != null && (!matrix || !matrix.IsIdentity(this.TextMatrix));
        if (collected && this.Overlay && !turned) {
          // What the editor's own call does besides drawing.
          if (null == this.SelectionMatrix) this.SelectionMatrix = this.TextMatrix;
          if (this.AutoShapesTrack) this.AutoShapesTrack.SetCurrentPage(pageIndex);
          collected.push({ p: pageIndex, x: x, y: y, w: w, h: h });
          return;
        }
        return origAddSel.apply(this, arguments);
      };
      dd.private_EndDrawSelection = function () {
        var rects = collected;
        collected = null;
        if (rects) {
          try {
            if (rects.length > 400) { // a huge selection: the editor draws it
              clearBoxes(false);
              for (var i = 0; i < rects.length; i++) origAddSel.call(this, rects[i].p, rects[i].x, rects[i].y, rects[i].w, rects[i].h);
            } else {
              setBoxes(rects);
            }
          } catch (e) { fail(e); }
        }
        return origEndSel.apply(this, arguments);
      };
      wc.OnUpdateOverlay = function () {
        sawSelection = false;
        var result = origOverlay.apply(this, arguments);
        try {
          if (result !== false && !sawSelection && boxes.length) clearBoxes(true);
          placeBoxes();
          focusUpdate();
        } catch (e) { fail(e); }
        return result;
      };
    }

    /* ---------- focus ---------- */
    // Layers in the paper's colour over the visible pages, except the band of the current
    // paragraph (or the selection). The band moves in 280 ms; scrolling moves it at once.
    var focusHost = null;
    var masks = [];
    var bandFrom = null;
    var bandTo = null;
    var bandStart = 0;
    var paper = '#ffffff';

    function focusLayer() {
      if (focusHost && focusHost.parentNode) return focusHost;
      var host = mainView();
      if (!host) return null;
      focusHost = document.createElement('div');
      focusHost.className = 'oo-feel-focus';
      placeAfter(focusHost, viewer(), host);
      return focusHost;
    }

    function pageOf(para, i) {
      if (typeof para.GetAbsolutePage === 'function') return para.GetAbsolutePage(i);
      if (typeof para.Get_AbsolutePage === 'function') return para.Get_AbsolutePage(i);
      return -1;
    }

    // Paragraph bounds (and selection lines) already tile the page, spacing included, so the band
    // needs no margin: a margin would uncover the edge of the neighbouring line when spacing is 0.
    function bandTarget() {
      if (ld.IsSelectionUse() && !(ld.IsSelectionEmpty && ld.IsSelectionEmpty())) {
        var sb = ld.GetSelectionBounds && ld.GetSelectionBounds();
        if (sb && sb.Start && sb.End) {
          var a = sb.Start, b = sb.End;
          if (b.Page < a.Page || (b.Page === a.Page && b.Y < a.Y)) { var c = a; a = b; b = c; }
          return { p1: a.Page, y1: a.Y, p2: b.Page, y2: b.Y + b.H, x1: null, x2: null, gaps: [] };
        }
      }
      var para = ld.GetCurrentParagraph && ld.GetCurrentParagraph();
      if (!para || !para.Pages || !para.Pages.length) return null;
      if (para.Parent && typeof para.Parent.Is_DrawingShape === 'function' && para.Parent.Is_DrawingShape()) return null;
      // A paragraph pushed to the next page keeps an empty first page part: leave it out.
      var s = 0, n = para.Pages.length - 1;
      var empty = function (i) { return typeof para.IsEmptyPage === 'function' && para.IsEmptyPage(i); };
      while (s < n && empty(s)) s++;
      while (n > s && empty(n)) n--;
      var first = para.Pages[s].Bounds, last = para.Pages[n].Bounds;
      if (!first || !last) return null;
      var p1 = pageOf(para, s), p2 = pageOf(para, n);
      if (p1 < 0 || p2 < 0) return null;
      // Turned text (a vertical table cell) keeps its bounds in the cell's own axes: turn the
      // corners onto the page and keep that rectangle bright (no margin: turned paragraphs
      // stand side by side).
      var turn = typeof para.Get_ParentTextTransform === 'function' ? para.Get_ParentTextTransform() : null;
      if (turn && matrix && !matrix.IsIdentity(turn)) {
        if (s !== n) return null;
        var xs = [], ys = [], corners = [[first.Left, first.Top], [first.Right, first.Top], [first.Left, first.Bottom], [first.Right, first.Bottom]];
        for (var q = 0; q < 4; q++) {
          xs.push(turn.TransformPointX(corners[q][0], corners[q][1]));
          ys.push(turn.TransformPointY(corners[q][0], corners[q][1]));
        }
        return { p1: p1, y1: Math.min.apply(null, ys), p2: p1, y2: Math.max.apply(null, ys),
          x1: Math.min.apply(null, xs), x2: Math.max.apply(null, xs), gaps: [] };
      }
      var band = { p1: p1, y1: first.Top, p2: p2, y2: last.Bottom, x1: null, x2: null, gaps: [] };
      // In a table cell only the cell's column stays bright (the cell margin is about 1.9 mm).
      var parent = para.Parent;
      if (parent && typeof parent.IsTableCellContent === 'function' && parent.IsTableCellContent() && first.Right > first.Left) {
        band.x1 = first.Left - 1.5; band.x2 = first.Right + 1.5;
      }
      // Split over pages: dim what lies between the parts (footer, header, page gap).
      for (var i = s; i < n; i++) {
        var pb = para.Pages[i].Bounds, nb = para.Pages[i + 1].Bounds;
        if (pb && nb) band.gaps.push({ p1: pageOf(para, i), y1: pb.Bottom, p2: pageOf(para, i + 1), y2: nb.Top });
      }
      return band;
    }

    function sameBand(a, b) {
      return a && b && a.p1 === b.p1 && a.p2 === b.p2 && Math.abs(a.y1 - b.y1) < 0.3 && Math.abs(a.y2 - b.y2) < 0.3 &&
        a.x1 === b.x1 && a.x2 === b.x2 && a.gaps.length === b.gaps.length;
    }

    function toY(p, y) {
      var g = geometry(p);
      return g ? g.d.top + g.ky * y : null;
    }

    function samplePaper() {
      var v = viewer(), p = dd.m_lDrawingFirst, g = geometry(p);
      if (!v || !g || !canRead) return;
      try {
        var r = ratio();
        var px = v.getContext('2d').getImageData(Math.round((g.d.left + 3) * r), Math.max(0, Math.round((g.d.top + 3) * r)), 1, 1).data;
        if (px[3] > 250) paper = 'rgb(' + px[0] + ',' + px[1] + ',' + px[2] + ')';
      } catch (e) {
        canRead = false;
      }
    }

    function drawFocus(progress) {
      var host = focusLayer();
      if (!host || !bandTo) return;
      var top = toY(bandTo.p1, bandTo.y1), bottom = toY(bandTo.p2, bandTo.y2);
      if (top === null || bottom === null) {
        // The band lies on a page that is not laid out: dim the visible pages entirely.
        top = bottom = -1e6;
      }
      var e = 1, moving = bandFrom && progress < 1;
      if (moving) {
        var ft = toY(bandFrom.p1, bandFrom.y1), fb = toY(bandFrom.p2, bandFrom.y2);
        e = 1 - Math.pow(1 - progress, 3);
        if (ft !== null && fb !== null) { top = ft + (top - ft) * e; bottom = fb + (bottom - fb) * e; }
      }
      var k = 0, first = dd.m_lDrawingFirst, last = dd.m_lDrawingEnd;
      var mask = function (l, t, w, h) {
        if (w <= 0 || h <= 0) return;
        var m = masks[k];
        if (!m) { m = document.createElement('div'); host.appendChild(m); masks.push(m); }
        m.style.display = '';
        m.style.left = l + 'px'; m.style.top = t + 'px'; m.style.width = w + 'px'; m.style.height = h + 'px';
        m.style.background = paper;
        k++;
      };
      // Horizontal limits in page millimetres; a full-width band runs from 0 to the page width.
      var side = function (band, which, widthMm) {
        var v = band && band[which];
        return v === null || v === undefined ? (which === 'x1' ? 0 : widthMm) : v;
      };
      for (var p = Math.max(0, first); p <= last; p++) {
        var g = geometry(p);
        if (!g) continue;
        var d = g.d, w = d.right - d.left, widthMm = w / g.kx;
        if (top > d.top) mask(d.left, d.top, w, Math.min(top, d.bottom) - d.top);
        if (bottom < d.bottom) { var from = Math.max(bottom, d.top); mask(d.left, from, w, d.bottom - from); }
        var rowTop = Math.max(top, d.top), rowBottom = Math.min(bottom, d.bottom);
        if (rowBottom <= rowTop) continue;
        var x1 = side(bandTo, 'x1', widthMm), x2 = side(bandTo, 'x2', widthMm);
        if (moving) {
          x1 = side(bandFrom, 'x1', widthMm) + (x1 - side(bandFrom, 'x1', widthMm)) * e;
          x2 = side(bandFrom, 'x2', widthMm) + (x2 - side(bandFrom, 'x2', widthMm)) * e;
        }
        var left = d.left + g.kx * Math.max(0, x1), right = d.left + g.kx * Math.min(widthMm, x2);
        mask(d.left, rowTop, left - d.left, rowBottom - rowTop);
        mask(right, rowTop, d.right - right, rowBottom - rowTop);
        if (moving) continue;
        for (var j = 0; j < bandTo.gaps.length; j++) {
          var gap = bandTo.gaps[j], gt = toY(gap.p1, gap.y1), gb = toY(gap.p2, gap.y2);
          if (gt === null) gt = -1e6;
          if (gb === null) gb = 1e6;
          var t0 = Math.max(gt, rowTop), t1 = Math.min(gb, rowBottom);
          if (t1 > t0) mask(left, t0, right - left, t1 - t0);
        }
      }
      for (var i = k; i < masks.length; i++) masks[i].style.display = 'none';
    }

    function stepFocus() {
      if (!cfg.focus || !bandTo) return false;
      var progress = cfg.reduced ? 1 : Math.min(1, (now() - bandStart) / 280);
      drawFocus(progress);
      return progress < 1;
    }

    function focusUpdate() {
      if (!cfg.focus) {
        if (focusHost) focusHost.classList.remove('oo-on');
        bandTo = null;
        return;
      }
      var target = bandTarget();
      var host = focusLayer();
      if (!host) return;
      host.style.transition = cfg.reduced ? 'none' : '';
      if (!target) {
        host.classList.remove('oo-on');
        bandTo = null;
        return;
      }
      if (!sameBand(target, bandTo)) {
        bandFrom = bandTo && host.classList.contains('oo-on') ? bandTo : null;
        bandTo = target;
        bandStart = now();
        samplePaper();
        stats.focusMoves++;
        if (bandFrom && !cfg.reduced) kick();
      }
      host.classList.add('oo-on');
      drawFocus(cfg.reduced || !bandFrom ? 1 : Math.min(1, (now() - bandStart) / 280));
    }

    /* ---------- typewriter ---------- */
    var lastKeyEdit = 0;
    var scrolling = false;

    function typewriter() {
      if (!cfg.typewriter || scrolling || now() - lastKeyEdit > 400) return;
      var host = mainView(), el = dd.TargetHtmlElement, sv = wc.m_oScrollVerApi;
      if (!host || !el || !sv || typeof sv.scrollByY !== 'function') return;
      if (el.style.display === 'none') return;
      var h = parseFloat(el.style.height) || 0;
      var delta = dd.TargetHtmlElementTop + h / 2 - host.clientHeight * 0.42;
      if (Math.abs(delta) <= 22) return;
      lastKeyEdit = 0;
      stats.typewriterScrolls++;
      if (cfg.reduced) { sv.scrollByY(delta); return; }
      scrolling = true;
      var start = W.performance.now(), done = 0;
      var step = function (t) {
        var p = Math.min(1, (t - start) / 200), e = 1 - Math.pow(1 - p, 3);
        var want = Math.round(delta * e) - done;
        try {
          if (want) {
            var before = wc.m_dScrollY;
            sv.scrollByY(want);
            done += want;
            if (wc.m_dScrollY === before) p = 1; // at the top or the end
          }
        } catch (x) { fail(x); p = 1; }
        if (p < 1) W.requestAnimationFrame(step);
        else scrolling = false;
      };
      W.requestAnimationFrame(step);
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

    var smoothWas = smoothOn();
    return {
      configure: function () {
        var el = dd.TargetHtmlElement;
        if (el && !effectsOn()) el.classList.remove('oo-feel-caret', 'oo-glide');
        if (!cfg.toolbar) hideBar();
        if (bar) bar.classList.toggle('oo-dark', !!cfg.dark);
        var smooth = smoothOn();
        if (smooth !== smoothWas && canSmooth) {
          smoothWas = smooth;
          if (!smooth) clearBoxes(false);
          wc.OnUpdateOverlay(); // the editor draws the selection again, itself or into the layers
        }
        focusUpdate();
      },
      state: function (s) {
        s.canRead = canRead;
        s.toolbar = !!(bar && bar.style.display !== 'none');
        s.toolbarRect = s.toolbar ? bar.getBoundingClientRect().toJSON() : null;
        s.selection = {
          hooked: canSmooth,
          boxes: boxes.filter(function (b) { return !b.dying; }).length,
          moving: boxes.filter(function (b) { return !b.rest || b.dying; }).length
        };
        s.focus = {
          on: !!(focusHost && focusHost.classList.contains('oo-on')),
          masks: masks.filter(function (m) { return m.style.display !== 'none'; }).length,
          band: bandTo
        };
      }
    };
  }

  /* ================= spreadsheets ================= */
  // The editor draws the selection frame on its overlay canvas. With the motion on, it
  // still draws the light fill and clears the active cell, but the frame itself (border,
  // inner light line, fill handle) is a layer that springs to the new cells.
  function cell() {
    var X = W.AscCommonExcel;
    var proto = X && X.WorksheetView && X.WorksheetView.prototype;
    var LT = X && X.selectionLineType;
    var T = W.Asc && W.Asc.c_oAscSelectionType;
    if (!proto || !LT || !T || !api.wb) return null;
    var needed = ['_drawSelection', '_drawSelectionRange', '_drawElements', '_drawSelectionElement', '_getColLeft',
      '_getRowTop', '_getOffsetX', '_getOffsetY', '_getSelectionForDraw', 'cleanSelection'];
    for (var i = 0; i < needed.length; i++) if (typeof proto[needed[i]] !== 'function') return null;
    stats.cellFrames = 0;
    addStyle([
      '.oo-feel-cellclip{position:absolute;overflow:hidden;pointer-events:none;z-index:1}',
      '.oo-feel-cellframe,.oo-feel-cellhandle{position:absolute;box-sizing:border-box;border-style:solid;pointer-events:none}'
    ]);
    var IDLE = { k: 2600, c: 94 }, DRAG = { k: 3600, c: 116 };
    var clip = null, frame = null, handle = null;
    var sheet = null, shown = false, hiddenAt = 0, key = '';
    var sp = { x: 0, y: 0, w: 0, h: 0, vx: 0, vy: 0, vw: 0, vh: 0, tx: 0, ty: 0, tw: 0, th: 0 };
    var colors = { line: '', light: '' };
    var raf = 0, last = 0, dragging = false, suppress = null, drew = false;
    var motionOn = function () { return cfg.motion && !cfg.reduced; };

    function scaleOf(ws) {
      var c = ws.overlayCtx.canvas, w = c.clientWidth;
      return w ? c.width / w : ratio();
    }

    // The editor's colours, turned for the dark look the way its canvas turns them.
    function colorCss(ws, c, fallback) {
      if (!c || c.r === undefined) return fallback;
      var r = c.r, g = c.g, b = c.b;
      if (ws.overlayCtx && ws.overlayCtx.isDarkMode && typeof common.darkModeCorrectColor2 === 'function') {
        var d = common.darkModeCorrectColor2(r, g, b);
        r = d.R; g = d.G; b = d.B;
      }
      return 'rgba(' + r + ',' + g + ',' + b + ',' + (c.a === undefined ? 1 : c.a) + ')';
    }

    function build(ws) {
      var overlay = ws.overlayCtx && ws.overlayCtx.canvas;
      if (!overlay || !overlay.parentNode) return false;
      if (!clip || clip.parentNode !== overlay.parentNode) {
        remove(clip);
        clip = document.createElement('div');
        clip.className = 'oo-feel-cellclip';
        frame = document.createElement('div');
        frame.className = 'oo-feel-cellframe';
        handle = document.createElement('div');
        handle.className = 'oo-feel-cellhandle';
        clip.appendChild(frame);
        clip.appendChild(handle);
        overlay.parentNode.insertBefore(clip, overlay.nextSibling);
      }
      return true;
    }

    // Where the editor would draw the frame: one range, no frozen panes, nothing being moved.
    function plan(ws) {
      if (ws.topLeftFrozenCell || ws.activeMoveRange) return null;
      if (typeof ws.getRightToLeft === 'function' && ws.getRightToLeft()) return null;
      if (ws.startCellMoveRange && ws.startCellMoveRange.colRowMoveProps) return null;
      var selection = ws._getSelectionForDraw();
      if (!selection || !selection.ranges || selection.ranges.length !== 1) return null;
      if (X.bDrawMultiSelectUnion && selection.isMultiSelect && selection.isMultiSelect()) return null;
      var range = selection.ranges[0].clone();
      var type = range.getType();
      if (T.RangeMax === type) { range.c2 = ws.nColsCount - 1; range.r2 = ws.nRowsCount - 1; }
      else if (T.RangeCol === type) range.r2 = ws.nRowsCount - 1;
      else if (T.RangeRow === type) range.c2 = ws.nColsCount - 1;
      var x1 = ws._getColLeft(range.c1), x2 = ws._getColLeft(range.c2 + 1);
      var y1 = ws._getRowTop(range.r1), y2 = ws._getRowTop(range.r2 + 1);
      if (!(x2 > x1) || !(y2 > y1)) return null;
      return { x: x1, y: y1, w: x2 - x1, h: y2 - y1 };
    }

    function box(el, l, t, w, h, k) {
      el.style.left = (l / k) + 'px';
      el.style.top = (t / k) + 'px';
      el.style.width = Math.max(0, w / k) + 'px';
      el.style.height = Math.max(0, h / k) + 'px';
    }

    // Canvas pixels as the editor draws them: a 2 px line just outside the cells
    // (4 px at 200%), a 1 px light line inside it and the 5 px handle at the corner.
    function render() {
      var ws = sheet;
      if (!ws || !clip || !shown) return;
      var canvas = ws.overlayCtx.canvas, k = scaleOf(ws);
      var cl = ws.cellsLeft, ct = ws.cellsTop;
      clip.style.left = (canvas.offsetLeft + cl / k) + 'px';
      clip.style.top = (canvas.offsetTop + ct / k) + 'px';
      clip.style.width = Math.max(0, (canvas.width - cl) / k) + 'px';
      clip.style.height = Math.max(0, (canvas.height - ct) / k) + 'px';
      var retina = typeof ws.getRetinaPixelRatio === 'function' && ws.getRetinaPixelRatio() >= 2;
      var lw = retina ? 4 : 2, kf = retina ? 2 : 1;
      var x1 = sp.x - ws._getOffsetX() - cl, y1 = sp.y - ws._getOffsetY() - ct;
      var x2 = x1 + sp.w, y2 = y1 + sp.h;
      box(frame, x1 - (lw / 2 + 1), y1 - (lw / 2 + 1), sp.w + lw + 1, sp.h + lw + 1, k);
      frame.style.borderWidth = (lw / k) + 'px';
      frame.style.borderColor = colors.line;
      frame.style.boxShadow = 'inset 0 0 0 ' + (1 / k) + 'px ' + colors.light;
      var size = 5 * kf, outer = size + 2 * kf;
      var off = Math.floor(outer / 2) + kf;
      box(handle, x2 - off, y2 - off, outer, outer, k);
      handle.style.borderWidth = (kf / k) + 'px';
      handle.style.borderColor = colors.light;
      handle.style.background = colors.line;
    }

    function step(t) {
      raf = 0;
      var dt = Math.min(Math.max((t - last) / 1000, 0), 0.05);
      last = t;
      var s = dragging ? DRAG : IDLE;
      var n = Math.max(1, Math.ceil(dt / 0.002)), h = dt / n;
      var axes = [['x', 'vx', 'tx'], ['y', 'vy', 'ty'], ['w', 'vw', 'tw'], ['h', 'vh', 'th']];
      for (var i = 0; i < n; i++) {
        for (var j = 0; j < 4; j++) {
          var a = axes[j];
          var acc = -s.k * (sp[a[0]] - sp[a[2]]) - s.c * sp[a[1]];
          sp[a[1]] += acc * h;
          sp[a[0]] += sp[a[1]] * h;
        }
      }
      var rest = true;
      for (var m = 0; m < 4; m++) {
        var b = axes[m];
        if (Math.abs(sp[b[0]] - sp[b[2]]) > 0.35 || Math.abs(sp[b[1]]) > 0.35 * 16) rest = false;
      }
      if (rest) snap();
      try { render(); } catch (e) { fail(e); }
      if (!rest && shown) raf = W.requestAnimationFrame(step);
    }

    function snap() {
      sp.x = sp.tx; sp.y = sp.ty; sp.w = sp.tw; sp.h = sp.th;
      sp.vx = sp.vy = sp.vw = sp.vh = 0;
    }

    function show(ws, p) {
      if (!build(ws)) return;
      var canvas = ws.overlayCtx.canvas;
      var nextKey = [ws.model && ws.model.getId ? ws.model.getId() : '', typeof ws.getZoom === 'function' ? ws.getZoom() : 1, scaleOf(ws)].join('|');
      var far = Math.abs(p.x - sp.tx) > 2 * canvas.width || Math.abs(p.y - sp.ty) > 2 * canvas.height;
      var jump = (!shown && now() - hiddenAt > 400) || sheet !== ws || nextKey !== key || far || !motionOn();
      sheet = ws;
      key = nextKey;
      sp.tx = p.x; sp.ty = p.y; sp.tw = p.w; sp.th = p.h;
      if (jump) snap();
      colors.line = colorCss(ws, ws.settings && ws.settings.activeCellBorderColor, '#217346');
      colors.light = colorCss(ws, ws.settings && ws.settings.activeCellBorderColor2, '#ffffff');
      shown = true;
      clip.style.display = '';
      render();
      stats.cellFrames++;
      if (!jump && !raf) { last = W.performance.now(); raf = W.requestAnimationFrame(step); }
    }

    function hide() {
      if (shown) { shown = false; hiddenAt = now(); }
      if (clip) clip.style.display = 'none';
      if (raf) { W.cancelAnimationFrame(raf); raf = 0; snap(); }
    }

    var origRange = proto._drawSelectionRange;
    proto._drawSelectionRange = function () {
      var p = null;
      try { p = motionOn() ? plan(this) : null; } catch (e) { fail(e); p = null; }
      if (!p) {
        hide();
        return origRange.apply(this, arguments);
      }
      var result;
      suppress = this;
      try { result = origRange.apply(this, arguments); } finally { suppress = null; }
      try { show(this, p); drew = true; } catch (e) { fail(e); }
      return result;
    };

    var origElements = proto._drawElements;
    proto._drawElements = function (fn) {
      if (suppress === this && fn === this._drawSelectionElement && arguments.length > 2) {
        var args = Array.prototype.slice.call(arguments);
        args[2] = (args[2] | LT.NotStroke) & ~LT.Promote; // the fill and the active cell only
        return origElements.apply(this, args);
      }
      return origElements.apply(this, arguments);
    };

    var origSelection = proto._drawSelection;
    proto._drawSelection = function () {
      drew = false;
      var result = origSelection.apply(this, arguments);
      try { if (!drew) hide(); } catch (e) { fail(e); }
      return result;
    };

    var origClean = proto.cleanSelection;
    proto.cleanSelection = function () {
      try { hide(); } catch (e) { fail(e); }
      return origClean.apply(this, arguments);
    };

    var inSheet = function (e) {
      var c = sheet && sheet.overlayCtx && sheet.overlayCtx.canvas;
      return !!(c && c.parentNode && e.target && c.parentNode.contains(e.target));
    };
    document.addEventListener('pointerdown', function (e) { if (e.button === 0 && inSheet(e)) dragging = true; }, true);
    document.addEventListener('pointerup', function () { dragging = false; }, true);
    document.addEventListener('pointercancel', function () { dragging = false; }, true);

    // The editor's frame again (or the layer again) right away when the switch changes.
    function redraw() {
      var ws = api.wb && api.wb.getWorksheet && api.wb.getWorksheet();
      if (!ws) return;
      ws.cleanSelection();
      ws._drawSelection();
    }

    var motionWas = motionOn();
    return {
      configure: function () {
        var on = motionOn();
        if (on === motionWas) return;
        motionWas = on;
        if (!on) hide();
        redraw();
      },
      state: function (s) {
        s.cell = {
          shown: shown,
          moving: !!raf,
          frame: shown && frame ? frame.getBoundingClientRect().toJSON() : null,
          handle: shown && handle ? handle.getBoundingClientRect().toJSON() : null,
          target: { x: sp.tx, y: sp.ty, w: sp.tw, h: sp.th }
        };
      }
    };
  }

  /* ================= presentations ================= */
  // Going to another slide (thumbnails, Page Up / Page Down, a new slide) brings it in
  // with a short fade and slide from the side it comes from; scrolling and zooming do not.
  function slide() {
    var wc = api.WordControl;
    var dd = wc && wc.m_oDrawingDocument;
    if (!wc || !dd || typeof wc.GoToPage !== 'function' || typeof wc.OnPaint !== 'function') return null;
    stats.slideTransitions = 0;
    var parts = '#id_main_view.{c}>#id_viewer,#id_main_view.{c}>#id_viewer_overlay';
    var sel = function (c) { return parts.replace(/\{c\}/g, c); };
    addStyle([
      '@keyframes oo-slide-next{from{opacity:0;transform:translateX(22px) scale(.975);filter:blur(2px)}to{opacity:1;transform:none;filter:none}}',
      '@keyframes oo-slide-prev{from{opacity:0;transform:translateX(-22px) scale(.975);filter:blur(2px)}to{opacity:1;transform:none;filter:none}}',
      sel('oo-slide-hold') + '{opacity:0}',
      sel('oo-slide-next') + '{animation:oo-slide-next 190ms cubic-bezier(.34,1.42,.64,1) both}',
      sel('oo-slide-prev') + '{animation:oo-slide-prev 190ms cubic-bezier(.34,1.42,.64,1) both}',
      '#id_main_view.oo-slide-hold,#id_main_view.oo-slide-next,#id_main_view.oo-slide-prev{overflow:hidden}'
    ]);
    var opened = now(), depth = 0, pending = 0, painted = false, endTimer = 0, holdTimer = 0;
    var view = function () { return document.getElementById('id_main_view'); };
    var motionOn = function () { return cfg.motion && !cfg.reduced; };

    function clear() {
      var el = view();
      if (!el) return;
      el.classList.remove('oo-slide-hold', 'oo-slide-next', 'oo-slide-prev');
      el.style.backgroundColor = '';
    }

    // The canvas paints the grey around the slide; the same colour shows while it moves.
    function backdrop() {
      var skin = common.GlobalSkin;
      return (skin && skin.BackgroundColor) || '';
    }

    function play(dir) {
      var el = view();
      if (!el) return;
      pending = 0;
      clearTimeout(holdTimer);
      clearTimeout(endTimer);
      el.classList.remove('oo-slide-hold', 'oo-slide-next', 'oo-slide-prev');
      el.style.backgroundColor = backdrop();
      void el.offsetWidth; // restart the animation
      el.classList.add(dir > 0 ? 'oo-slide-next' : 'oo-slide-prev');
      stats.slideTransitions++;
      endTimer = setTimeout(clear, 260);
    }

    // The new slide is painted on the editor's next frame: hide the old one until then.
    function hold(dir) {
      var el = view();
      if (!el) return;
      clearTimeout(endTimer);
      clearTimeout(holdTimer);
      el.classList.remove('oo-slide-next', 'oo-slide-prev');
      el.style.backgroundColor = backdrop();
      el.classList.add('oo-slide-hold');
      pending = dir;
      holdTimer = setTimeout(function () { if (pending) play(pending); }, 90);
    }

    // Leaving the slideshow puts the editor back on the slide the show ended on: that is not
    // a page turn of the person's, so no transition for a moment after it ends.
    var demoEnded = 0, demo0 = wc.DemonstrationManager;
    if (demo0 && typeof demo0.End === 'function') {
      var origEnd = demo0.End;
      demo0.End = function () {
        demoEnded = now();
        try { return origEnd.apply(this, arguments); } finally { demoEnded = now(); }
      };
    }
    var origGo = wc.GoToPage;
    wc.GoToPage = function (page, isFromZoom, isScroll) {
      var before = dd.SlideCurrent;
      if (!depth) painted = false;
      depth++;
      var result;
      try { result = origGo.apply(this, arguments); } finally { depth--; }
      try {
        var after = dd.SlideCurrent;
        var demo = wc.DemonstrationManager && wc.DemonstrationManager.Mode;
        if (!depth && motionOn() && now() - opened > 800 && now() - demoEnded > 1000 && !isFromZoom && !isScroll && !demo &&
            after !== before && before >= 0 && after >= 0) {
          var dir = after > before ? 1 : -1;
          if (painted) play(dir);
          else hold(dir);
        }
      } catch (e) { fail(e); }
      return result;
    };

    var origPaint = wc.OnPaint;
    wc.OnPaint = function () {
      var result = origPaint.apply(this, arguments);
      if (depth) painted = true;
      if (pending) { try { play(pending); } catch (e) { fail(e); } }
      return result;
    };

    return {
      configure: function () {
        if (!motionOn()) { pending = 0; clearTimeout(holdTimer); clear(); }
      },
      state: function (s) {
        var el = view();
        s.slide = {
          current: dd.SlideCurrent,
          count: typeof dd.GetSlidesCount === 'function' ? dd.GetSlidesCount() : -1,
          playing: !!(el && (el.classList.contains('oo-slide-next') || el.classList.contains('oo-slide-prev'))),
          holding: !!(el && el.classList.contains('oo-slide-hold'))
        };
      }
    };
  }
})();
