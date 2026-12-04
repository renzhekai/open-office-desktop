/* ==========================================================================
   Open Office · Creation Flow Engine (writing_fx.js)
   High-craft writing & creation ergonomics without polluting document DOM:
   1. Smooth keyframe character emergence (IME-safe: Chinese pinyin + English)
      + whisper fade on Backspace deletion
   2. Smooth keyframe-interpolated drag selection overlay (multi-line liquid
      highlight driven by 1200/76 damped interpolation, zero hard stair-steps)
   3. Microsoft Office-inspired liquid gliding caret with sinusoidal breathing
   4. Mini floating formatting + AI toolbar on text selection (380/18 pop)
   5. Focus paragraph spotlight & optional typewriter vertical centering
   6. Instant Markdown shortcuts (# / ## / - / 1. / > / ---) & auto-pair quotes
   7. Margin '+' quick block inserter handle aligned to active paragraph
   ========================================================================== */

(function (global) {
  'use strict';

  const Physics = global.OpenOfficePhysics;

  const DEFAULT_PREFS = Object.freeze({
    keyframeTyping: true,
    smoothSelection: true,
    smoothCaret: true,
    floatingToolbar: true,
    markdownShortcuts: true,
    focusSpotlight: false,
    typewriterScroll: false
  });

  /**
   * Merges fragmented inline client rects on the same visual line into clean
   * continuous horizontal highlight bars (handles mixed CJK + Latin gracefully).
   */
  function mergeLineRects(rawRects, wrapRect, scrollLeft, scrollTop) {
    const boxes = [];
    for (let i = 0; i < rawRects.length; i++) {
      const r = rawRects[i];
      if (r.width < 0.5 && r.height < 0.5) continue;
      boxes.push({
        left: r.left - wrapRect.left + scrollLeft,
        top: r.top - wrapRect.top + scrollTop,
        right: r.right - wrapRect.left + scrollLeft,
        bottom: r.bottom - wrapRect.top + scrollTop
      });
    }
    if (boxes.length === 0) return [];

    boxes.sort((a, b) => (Math.abs(a.top - b.top) > 4 ? a.top - b.top : a.left - b.left));

    const merged = [];
    for (const b of boxes) {
      const prev = merged[merged.length - 1];
      if (prev && Math.abs(b.top - prev.top) <= 6 && Math.abs(b.bottom - prev.bottom) <= 8) {
        prev.left = Math.min(prev.left, b.left);
        prev.top = Math.min(prev.top, b.top);
        prev.right = Math.max(prev.right, b.right);
        prev.bottom = Math.max(prev.bottom, b.bottom);
      } else {
        merged.push({ ...b });
      }
    }

    return merged.map((m) => ({
      left: m.left - 1,
      top: m.top - 1,
      width: Math.max(4, m.right - m.left + 2),
      height: Math.max(14, m.bottom - m.top + 2)
    }));
  }

  /**
   * Computes reliable caret rect inside an editable element even on empty lines.
   */
  function getCaretRectInWrap(editable, wrap) {
    const sel = window.getSelection();
    if (!sel || sel.rangeCount === 0 || !sel.isCollapsed) return null;
    const range = sel.getRangeAt(0);
    if (!editable.contains(range.startContainer)) return null;

    const wrapRect = wrap.getBoundingClientRect();
    const rects = range.getClientRects();
    if (rects.length > 0) {
      const r = rects[rects.length - 1];
      if (r.height > 2) {
        return {
          x: r.left - wrapRect.left + wrap.scrollLeft,
          y: r.top - wrapRect.top + wrap.scrollTop,
          h: r.height
        };
      }
    }

    // Fallback when caret sits in an empty element or empty <p><br></p>
    let anchor = range.startContainer;
    if (anchor.nodeType === Node.TEXT_NODE) anchor = anchor.parentElement;
    if (!anchor || !editable.contains(anchor)) anchor = editable;

    const aRect = anchor.getBoundingClientRect();
    const cs = window.getComputedStyle(anchor);
    const padLeft = anchor === editable ? parseFloat(cs.paddingLeft) || 0 : 0;
    const padTop = anchor === editable ? parseFloat(cs.paddingTop) || 0 : 0;
    const fontSize = parseFloat(cs.fontSize) || 15;
    const lineH = parseFloat(cs.lineHeight) || fontSize * 1.45;
    const caretH = Math.max(16, Math.min(lineH, fontSize * 1.38));
    const vOffset = Math.max(0, (lineH - caretH) / 2);

    return {
      x: aRect.left - wrapRect.left + wrap.scrollLeft + padLeft,
      y: aRect.top - wrapRect.top + wrap.scrollTop + padTop + vOffset,
      h: caretH
    };
  }

  class WritingFxController {
    constructor(options) {
      this.wrap = options.wrap;
      this.wordPaper = options.wordPaper;
      this.editables = options.editables || [options.wordPaper];
      this.floatingBar = options.floatingBar;
      this.blockHandle = options.blockHandle;
      this.blockMenu = options.blockMenu;
      this.onMetricsChange = options.onMetricsChange || function () {};
      this.onDirty = options.onDirty || function () {};
      this.onAskAiSelection = options.onAskAiSelection || function () {};
      this.prefs = { ...DEFAULT_PREFS, ...(options.prefs || {}) };

      this.isComposing = false;
      this.isPointerSelecting = false;
      this.activeEditable = null;
      this.caretIdleTimer = 0;
      this.activeGlyphCount = 0;
      this.selectionRaf = 0;
      this.selPool = [];
      this.selTargets = [];
      this.pendingDeleteInfo = null;
      this.lastInsertedText = '';

      this._createLayers();
      this._initCaretSpring();
      this._bindEditables();
      this._bindFloatingBar();
      this._bindBlockHandle();
      this.applyPreferences(this.prefs);
    }

    _createLayers() {
      this.fxLayer = document.createElement('div');
      this.fxLayer.className = 'writing-fx-layer';
      this.fxLayer.setAttribute('aria-hidden', 'true');

      this.selLayer = document.createElement('div');
      this.selLayer.className = 'fx-selection-layer';

      this.glyphLayer = document.createElement('div');
      this.glyphLayer.className = 'fx-glyph-layer';

      this.caretEl = document.createElement('div');
      this.caretEl.className = 'fx-caret';
      this.caretEl.dataset.visible = 'false';

      this.fxLayer.appendChild(this.selLayer);
      this.fxLayer.appendChild(this.glyphLayer);
      this.fxLayer.appendChild(this.caretEl);
      this.wrap.appendChild(this.fxLayer);
    }

    _initCaretSpring() {
      this.caretPos = { x: 0, y: 0, h: 20, initialized: false };
      // Snappy critically-damped spring (~55ms settle): feels instantaneous yet silky
      this.caretSpring = new Physics.Spring2D(
        { stiffness: 3200, damping: 108, mass: 1 },
        0,
        0,
        (x, y) => {
          this.caretPos.x = x;
          this.caretPos.y = y;
          this.caretEl.style.transform = `translate3d(${x.toFixed(2)}px, ${y.toFixed(2)}px, 0)`;
        },
        null,
        0.35
      );
    }

    applyPreferences(next) {
      this.prefs = { ...this.prefs, ...next };
      const reduced = Physics.isReducedMotion();

      this.editables.forEach((el) => {
        if (!el) return;
        el.classList.toggle('fx-smooth-selection-on', this.prefs.smoothSelection && !reduced);
        el.classList.toggle('fx-smooth-caret-on', this.prefs.smoothCaret && !reduced);
      });

      if (this.wordPaper) {
        this.wordPaper.classList.toggle('focus-spotlight-active', Boolean(this.prefs.focusSpotlight));
      }

      if (!this.prefs.smoothCaret || reduced) {
        this.caretEl.dataset.visible = 'false';
      } else {
        this.updateCaret(true);
      }

      if (!this.prefs.smoothSelection || reduced) {
        this._clearSelectionBoxes();
      } else {
        this.updateSelectionOverlay(true);
      }

      if (!this.prefs.floatingToolbar) {
        this.hideFloatingBar();
      }
      this.updateFocusSpotlight();
    }

    _bindEditables() {
      this.editables.forEach((editable) => {
        if (!editable) return;

        editable.addEventListener('focus', () => {
          this.activeEditable = editable;
          this.caretPos.initialized = false;
          requestAnimationFrame(() => {
            this.updateCaret(true);
            this.updateFocusSpotlight();
            this.updateBlockHandle();
          });
        });

        editable.addEventListener('blur', () => {
          window.setTimeout(() => {
            const active = document.activeElement;
            if (!this.editables.includes(active)) {
              this.caretEl.dataset.visible = 'false';
              if (this.blockHandle) this.blockHandle.dataset.visible = 'false';
            }
          }, 90);
        });

        // IME composition lifecycle (keeps Chinese pinyin input 100% glitch-free)
        editable.addEventListener('compositionstart', () => {
          this.isComposing = true;
          this.caretEl.dataset.visible = 'false';
        });

        editable.addEventListener('compositionend', (e) => {
          this.isComposing = false;
          const committed = e.data || '';
          if (committed) {
            this._emitKeyframeGlyphs(editable, committed);
            this.updateCaret(false);
            this._maybeTypewriterCenter(editable);
          }
        });

        // Track beforeinput for smooth keyframe insert & whisper delete
        editable.addEventListener('beforeinput', (e) => {
          if (e.inputType === 'insertText' && typeof e.data === 'string') {
            this.lastInsertedText = e.data;
          } else {
            this.lastInsertedText = '';
          }

          if (
            e.inputType === 'deleteContentBackward' &&
            this.prefs.keyframeTyping &&
            !Physics.isReducedMotion() &&
            !this.isComposing
          ) {
            this.pendingDeleteInfo = this._captureCharBeforeCaret(editable);
          } else {
            this.pendingDeleteInfo = null;
          }
        });

        editable.addEventListener('input', (e) => {
          this.hideFloatingBar();
          if (this.pendingDeleteInfo) {
            this._emitDeleteWhisper(this.pendingDeleteInfo);
            this.pendingDeleteInfo = null;
          }

          if (!this.isComposing && e.inputType === 'insertText' && this.lastInsertedText) {
            const inserted = this.lastInsertedText;
            this.lastInsertedText = '';
            // Instant Markdown shortcuts on Space in Word paper
            if (editable === this.wordPaper && inserted === ' ' && this.prefs.markdownShortcuts) {
              if (this._tryMarkdownBlockShortcut(editable)) {
                this.updateCaret(false);
                this.updateFocusSpotlight();
                this.onMetricsChange();
                return;
              }
            }
            this._emitKeyframeGlyphs(editable, inserted);
          }

          // Synchronous same-frame caret update (zero extra rAF frame latency!)
          this.updateCaret(false);
          this.updateSelectionOverlay(false);
          this.updateFocusSpotlight();
          this.updateBlockHandle();
          this._maybeTypewriterCenter(editable);
          this.onMetricsChange();
        });

        // Keydown for --- horizontal rule, auto-pair quotes, arrow caret glide
        editable.addEventListener('keydown', (e) => {
          if (this.isComposing) return;

          if (editable === this.wordPaper && e.key === 'Enter' && this.prefs.markdownShortcuts) {
            if (this._tryMarkdownHrOnEnter(editable)) {
              e.preventDefault();
              this.onDirty();
              requestAnimationFrame(() => {
                this.updateCaret(false);
                this._maybeTypewriterCenter(editable);
              });
              return;
            }
          }

          // Gentle auto-pair quotes/brackets at end of word/line
          const pairs = { '（': '）', '「': '」', '“': '”', '(': ')', '[': ']' };
          if (pairs[e.key] && !e.ctrlKey && !e.metaKey && !e.altKey) {
            if (this._tryAutoPair(editable, e.key, pairs[e.key])) {
              e.preventDefault();
              this.onDirty();
              this._emitKeyframeGlyphs(editable, e.key + pairs[e.key]);
              requestAnimationFrame(() => this.updateCaret(false));
              return;
            }
          }

          if (['ArrowLeft', 'ArrowRight', 'ArrowUp', 'ArrowDown', 'Home', 'End', 'Enter'].includes(e.key)) {
            requestAnimationFrame(() => {
              this.updateCaret(false);
              this.updateSelectionOverlay(false);
              this.updateFocusSpotlight();
              this.updateBlockHandle();
              if (e.key === 'Enter') this._maybeTypewriterCenter(editable);
              this.onMetricsChange();
            });
          }
        });

        editable.addEventListener('keyup', (e) => {
          if (e.shiftKey && ['ArrowLeft', 'ArrowRight', 'ArrowUp', 'ArrowDown'].includes(e.key)) {
            this._maybeShowFloatingBar();
          }
        });

        // Smooth drag selection pointer lifecycle
        editable.addEventListener('pointerdown', (e) => {
          if (e.button !== 0) return;
          this.activeEditable = editable;
          this.isPointerSelecting = true;
          this.hideFloatingBar();
          requestAnimationFrame(() => {
            this.updateCaret(false);
            this.updateFocusSpotlight();
            this.updateBlockHandle();
          });
        });

        editable.addEventListener('pointermove', () => {
          if (this.isPointerSelecting) {
            this.updateSelectionOverlay(false);
            this.onMetricsChange();
          }
        });
      });

      document.addEventListener('pointerup', () => {
        if (!this.isPointerSelecting) return;
        this.isPointerSelecting = false;
        this.updateSelectionOverlay(false);
        this.updateCaret(false);
        this.onMetricsChange();
        window.setTimeout(() => this._maybeShowFloatingBar(), 30);
      });

      document.addEventListener('selectionchange', () => {
        const sel = window.getSelection();
        if (!sel || sel.rangeCount === 0) return;
        const container = sel.getRangeAt(0).startContainer;
        const owner = this.editables.find((el) => el && el.contains(container));
        if (!owner) {
          this._clearSelectionBoxes();
          return;
        }
        this.activeEditable = owner;
        this.updateSelectionOverlay(false);
        this.updateCaret(false);
        this.updateFocusSpotlight();
        this.onMetricsChange();
      });

      this.wrap.addEventListener('scroll', () => {
        if (this.floatingBar && !this.floatingBar.hidden) {
          this._positionFloatingBar();
        }
      });
    }

    /* ----------------------------------------------------------------------
       1. Keyframe Character Emergence + Delete Whisper (Zero DOM pollution)
       ---------------------------------------------------------------------- */
    _emitKeyframeGlyphs(editable, text) {
      if (!this.prefs.keyframeTyping || Physics.isReducedMotion() || !text) return;
      const sel = window.getSelection();
      if (!sel || sel.rangeCount === 0 || !sel.isCollapsed) return;
      const node = sel.focusNode;
      const offset = sel.focusOffset;
      if (!node || node.nodeType !== Node.TEXT_NODE || !editable.contains(node)) return;

      const len = text.length;
      const start = Math.max(0, offset - len);
      if (start >= offset) return;

      const wrapRect = this.wrap.getBoundingClientRect();
      const parentEl = node.parentElement || editable;
      const cs = window.getComputedStyle(parentEl);

      // Emit per-character (up to 8 chars for a single Chinese IME phrase) staggered by 24ms
      const chars = Array.from(node.textContent.slice(start, offset));
      let cursor = start;

      chars.forEach((ch, idx) => {
        const charLen = ch.length;
        const range = document.createRange();
        try {
          range.setStart(node, cursor);
          range.setEnd(node, Math.min(node.textContent.length, cursor + charLen));
        } catch (_) {
          cursor += charLen;
          return;
        }
        cursor += charLen;

        if (!ch.trim() || this.activeGlyphCount > 28) return;
        const rect = range.getBoundingClientRect();
        if (rect.width < 1 || rect.height < 1) return;

        const span = document.createElement('span');
        span.className = 'fx-keyframe-glyph';
        span.textContent = ch;
        span.style.left = (rect.left - wrapRect.left + this.wrap.scrollLeft).toFixed(2) + 'px';
        span.style.top = (rect.top - wrapRect.top + this.wrap.scrollTop).toFixed(2) + 'px';
        span.style.width = Math.ceil(rect.width + 1) + 'px';
        span.style.height = Math.ceil(rect.height + 1) + 'px';
        span.style.fontFamily = cs.fontFamily;
        span.style.fontSize = cs.fontSize;
        span.style.fontWeight = cs.fontWeight;
        span.style.lineHeight = rect.height + 'px';
        span.style.color = cs.color;
        span.style.animationDelay = Math.min(idx * 16, 72) + 'ms';

        this.activeGlyphCount++;
        this.glyphLayer.appendChild(span);

        const cleanup = () => {
          if (span.parentElement) span.remove();
          this.activeGlyphCount = Math.max(0, this.activeGlyphCount - 1);
        };
        span.addEventListener('animationend', cleanup, { once: true });
        window.setTimeout(cleanup, 165 + idx * 18);
      });
    }

    _captureCharBeforeCaret(editable) {
      const sel = window.getSelection();
      if (!sel || sel.rangeCount === 0 || !sel.isCollapsed) return null;
      const node = sel.focusNode;
      const offset = sel.focusOffset;
      if (!node || node.nodeType !== Node.TEXT_NODE || offset <= 0 || !editable.contains(node)) return null;

      const ch = node.textContent.slice(offset - 1, offset);
      if (!ch.trim()) return null;
      const range = document.createRange();
      range.setStart(node, offset - 1);
      range.setEnd(node, offset);
      const rect = range.getBoundingClientRect();
      if (rect.width < 1) return null;

      const wrapRect = this.wrap.getBoundingClientRect();
      const cs = window.getComputedStyle(node.parentElement || editable);
      return {
        ch,
        left: rect.left - wrapRect.left + this.wrap.scrollLeft,
        top: rect.top - wrapRect.top + this.wrap.scrollTop,
        height: rect.height,
        fontFamily: cs.fontFamily,
        fontSize: cs.fontSize,
        fontWeight: cs.fontWeight,
        color: cs.color
      };
    }

    _emitDeleteWhisper(info) {
      if (!info || this.activeGlyphCount > 24) return;
      const span = document.createElement('span');
      span.className = 'fx-delete-glyph';
      span.textContent = info.ch;
      span.style.left = info.left.toFixed(2) + 'px';
      span.style.top = info.top.toFixed(2) + 'px';
      span.style.fontFamily = info.fontFamily;
      span.style.fontSize = info.fontSize;
      span.style.fontWeight = info.fontWeight;
      span.style.lineHeight = info.height + 'px';
      span.style.color = info.color;

      this.activeGlyphCount++;
      this.glyphLayer.appendChild(span);
      const cleanup = () => {
        if (span.parentElement) span.remove();
        this.activeGlyphCount = Math.max(0, this.activeGlyphCount - 1);
      };
      span.addEventListener('animationend', cleanup, { once: true });
      window.setTimeout(cleanup, 200);
    }

    /* ----------------------------------------------------------------------
       2. Smooth Keyframe-Interpolated Multi-Line Drag Selection Overlay
       ---------------------------------------------------------------------- */
    updateSelectionOverlay(immediate) {
      if (!this.prefs.smoothSelection || Physics.isReducedMotion()) {
        this._clearSelectionBoxes();
        return;
      }
      const sel = window.getSelection();
      if (!sel || sel.rangeCount === 0 || sel.isCollapsed) {
        this._clearSelectionBoxes();
        return;
      }
      const range = sel.getRangeAt(0);
      const owner = this.editables.find((el) => el && el.contains(range.commonAncestorContainer));
      if (!owner) {
        this._clearSelectionBoxes();
        return;
      }

      const wrapRect = this.wrap.getBoundingClientRect();
      this.selTargets = mergeLineRects(range.getClientRects(), wrapRect, this.wrap.scrollLeft, this.wrap.scrollTop);

      // Ensure pool matches target line count
      while (this.selPool.length < this.selTargets.length) {
        const t = this.selTargets[this.selPool.length];
        const el = document.createElement('div');
        el.className = 'fx-sel-box';
        this.selLayer.appendChild(el);
        this.selPool.push({
          el,
          left: t.left,
          top: t.top,
          width: immediate ? t.width : Math.min(t.width, 18),
          height: t.height,
          opacity: immediate ? 1 : 0.45
        });
      }

      // Remove excess line boxes gracefully
      while (this.selPool.length > this.selTargets.length) {
        const extra = this.selPool.pop();
        extra.el.style.opacity = '0';
        extra.el.style.transform += ' scaleX(0.94)';
        const doomed = extra.el;
        window.setTimeout(() => doomed.remove(), 95);
      }

      if (immediate) {
        this._paintSelBoxesImmediate();
        return;
      }

      if (!this.selectionRaf) {
        this._lastSelTick = performance.now();
        this.selectionRaf = requestAnimationFrame(this._stepSelection.bind(this));
      }
    }

    _paintSelBoxesImmediate() {
      this.selPool.forEach((box, i) => {
        const t = this.selTargets[i];
        if (!t) return;
        box.left = t.left;
        box.top = t.top;
        box.width = t.width;
        box.height = t.height;
        box.opacity = 1;
        this._applySelBoxStyle(box);
      });
    }

    _applySelBoxStyle(box) {
      box.el.style.transform = `translate3d(${box.left.toFixed(2)}px, ${box.top.toFixed(2)}px, 0)`;
      box.el.style.width = `${Math.max(2, box.width).toFixed(2)}px`;
      box.el.style.height = `${Math.max(12, box.height).toFixed(2)}px`;
      box.el.style.opacity = box.opacity.toFixed(3);
    }

    _stepSelection(now) {
      const dt = Math.min((now - this._lastSelTick) / 1000, 0.05);
      this._lastSelTick = now;
      // High-responsiveness liquid tracking (~55 rad/s -> ~60% catch-up/frame at 60Hz: locked to cursor yet silky)
      const alpha = 1 - Math.exp(-55 * dt);
      let moving = false;

      for (let i = 0; i < this.selPool.length; i++) {
        const box = this.selPool[i];
        const t = this.selTargets[i];
        if (!t) continue;
        box.left += (t.left - box.left) * alpha;
        box.top += (t.top - box.top) * alpha;
        box.width += (t.width - box.width) * alpha;
        box.height += (t.height - box.height) * alpha;
        box.opacity += (1 - box.opacity) * Math.min(1, alpha * 1.5);

        if (
          Math.abs(t.left - box.left) > 0.35 ||
          Math.abs(t.top - box.top) > 0.35 ||
          Math.abs(t.width - box.width) > 0.35 ||
          Math.abs(t.height - box.height) > 0.35 ||
          Math.abs(1 - box.opacity) > 0.02
        ) {
          moving = true;
        } else {
          box.left = t.left;
          box.top = t.top;
          box.width = t.width;
          box.height = t.height;
          box.opacity = 1;
        }
        this._applySelBoxStyle(box);
      }

      if (moving || this.isPointerSelecting) {
        this.selectionRaf = requestAnimationFrame(this._stepSelection.bind(this));
      } else {
        this.selectionRaf = 0;
      }
    }

    _clearSelectionBoxes() {
      if (this.selectionRaf) {
        cancelAnimationFrame(this.selectionRaf);
        this.selectionRaf = 0;
      }
      this.selTargets = [];
      while (this.selPool.length > 0) {
        const b = this.selPool.pop();
        b.el.remove();
      }
    }

    /* ----------------------------------------------------------------------
       3. Microsoft Office-Style Liquid Gliding Caret
       ---------------------------------------------------------------------- */
    updateCaret(immediate) {
      if (!this.prefs.smoothCaret || Physics.isReducedMotion() || this.isComposing) {
        this.caretEl.dataset.visible = 'false';
        return;
      }
      const editable = this.activeEditable;
      if (!editable || document.activeElement !== editable) {
        this.caretEl.dataset.visible = 'false';
        return;
      }
      const rect = getCaretRectInWrap(editable, this.wrap);
      if (!rect) {
        this.caretEl.dataset.visible = 'false';
        return;
      }

      this.caretEl.style.height = Math.round(rect.h) + 'px';
      this.caretEl.dataset.visible = 'true';
      this.caretEl.dataset.typing = 'true';

      if (immediate || !this.caretPos.initialized) {
        this.caretPos.initialized = true;
        this.caretSpring.setImmediate(rect.x, rect.y);
      } else {
        this.caretSpring.to(rect.x, rect.y);
      }

      if (this.caretIdleTimer) clearTimeout(this.caretIdleTimer);
      this.caretIdleTimer = window.setTimeout(() => {
        this.caretEl.dataset.typing = 'false';
      }, 480);
    }

    /* ----------------------------------------------------------------------
       4. Mini Floating Formatting + AI Toolbar on Selection
       ---------------------------------------------------------------------- */
    _bindFloatingBar() {
      if (!this.floatingBar) return;
      this.floatingBar.addEventListener('mousedown', (e) => {
        // Keep selection intact when clicking floating format actions
        e.preventDefault();
      });

      this.floatingBar.querySelectorAll('[data-fmt]').forEach((btn) => {
        btn.addEventListener('click', () => {
          const cmd = btn.dataset.fmt;
          Physics.animateJellyPop(btn, 1.12, 0.88, Physics.SPRING_POP);
          if (cmd === 'bold') document.execCommand('bold');
          else if (cmd === 'italic') document.execCommand('italic');
          else if (cmd === 'underline') document.execCommand('underline');
          else if (cmd === 'h1') document.execCommand('formatBlock', false, 'h1');
          else if (cmd === 'h2') document.execCommand('formatBlock', false, 'h2');
          else if (cmd === 'center') document.execCommand('justifyCenter');
          else if (cmd === 'highlight') {
            document.execCommand('hiliteColor', false, 'rgba(255, 214, 102, 0.45)');
          } else if (cmd === 'ai') {
            const selText = String(window.getSelection() || '').trim();
            this.hideFloatingBar();
            if (selText) this.onAskAiSelection(selText);
            return;
          }
          this.onDirty();
          requestAnimationFrame(() => this.updateSelectionOverlay(false));
        });
      });
    }

    _maybeShowFloatingBar() {
      if (!this.floatingBar || !this.prefs.floatingToolbar) return;
      const sel = window.getSelection();
      if (!sel || sel.rangeCount === 0 || sel.isCollapsed) {
        this.hideFloatingBar();
        return;
      }
      const range = sel.getRangeAt(0);
      if (!this.wordPaper || !this.wordPaper.contains(range.commonAncestorContainer)) {
        this.hideFloatingBar();
        return;
      }
      if (!String(sel).trim()) {
        this.hideFloatingBar();
        return;
      }
      this._positionFloatingBar();
      Physics.setAnimatedVisible(this.floatingBar, true, 160);
    }

    _positionFloatingBar() {
      const sel = window.getSelection();
      if (!sel || sel.rangeCount === 0 || sel.isCollapsed) return;
      const rect = sel.getRangeAt(0).getBoundingClientRect();
      if (rect.width === 0 && rect.height === 0) return;

      const barW = this.floatingBar.offsetWidth || 320;
      const barH = this.floatingBar.offsetHeight || 38;
      let left = rect.left + rect.width / 2 - barW / 2;
      left = Math.max(12, Math.min(left, window.innerWidth - barW - 12));
      let top = rect.top - barH - 10;
      if (top < 54) top = rect.bottom + 10;

      this.floatingBar.style.left = Math.round(left) + 'px';
      this.floatingBar.style.top = Math.round(top) + 'px';
    }

    hideFloatingBar() {
      if (this.floatingBar) Physics.setAnimatedVisible(this.floatingBar, false, 150);
    }

    /* ----------------------------------------------------------------------
       5. Focus Paragraph Spotlight & Typewriter Vertical Centering
       ---------------------------------------------------------------------- */
    _activeBlockInPaper() {
      if (!this.wordPaper) return null;
      const sel = window.getSelection();
      if (!sel || sel.rangeCount === 0) return null;
      let node = sel.focusNode;
      if (!node || !this.wordPaper.contains(node)) return null;
      if (node.nodeType === Node.TEXT_NODE) node = node.parentElement;
      while (node && node.parentElement && node.parentElement !== this.wordPaper) {
        node = node.parentElement;
      }
      return node && node !== this.wordPaper ? node : null;
    }

    updateFocusSpotlight() {
      if (!this.wordPaper) return;
      this.wordPaper.querySelectorAll('[data-focus-block="true"]').forEach((el) => {
        delete el.dataset.focusBlock;
      });
      if (!this.prefs.focusSpotlight) return;
      const block = this._activeBlockInPaper();
      if (block) block.dataset.focusBlock = 'true';
    }

    _maybeTypewriterCenter(editable) {
      if (!this.prefs.typewriterScroll || editable !== this.wordPaper) return;
      const rect = getCaretRectInWrap(editable, this.wrap);
      if (!rect) return;
      const targetScrollTop = Math.max(0, rect.y - this.wrap.clientHeight * 0.42);
      if (Math.abs(this.wrap.scrollTop - targetScrollTop) > 22) {
        this.wrap.scrollTo({
          top: targetScrollTop,
          behavior: Physics.isReducedMotion() ? 'auto' : 'smooth'
        });
      }
    }

    /* ----------------------------------------------------------------------
       6. Instant Markdown Shortcuts & Auto-Pair Quotes
       ---------------------------------------------------------------------- */
    _tryMarkdownBlockShortcut(editable) {
      const sel = window.getSelection();
      if (!sel || sel.rangeCount === 0 || !sel.isCollapsed) return false;
      const node = sel.focusNode;
      if (!node || node.nodeType !== Node.TEXT_NODE || !editable.contains(node)) return false;

      const before = node.textContent.slice(0, sel.focusOffset);
      const patterns = [
        { re: /^#\s$/, cmd: () => document.execCommand('formatBlock', false, 'h1') },
        { re: /^##\s$/, cmd: () => document.execCommand('formatBlock', false, 'h2') },
        { re: /^[-*]\s$/, cmd: () => document.execCommand('insertUnorderedList') },
        { re: /^1\.\s$/, cmd: () => document.execCommand('insertOrderedList') },
        { re: /^>\s$/, cmd: () => document.execCommand('formatBlock', false, 'blockquote') }
      ];

      for (const p of patterns) {
        if (p.re.test(before)) {
          const r = document.createRange();
          r.setStart(node, 0);
          r.setEnd(node, sel.focusOffset);
          sel.removeAllRanges();
          sel.addRange(r);
          document.execCommand('delete');
          p.cmd();
          const block = this._activeBlockInPaper();
          if (block) Physics.animateJellyPop(block, 1.02, 0.96, Physics.SPRING_POP);
          return true;
        }
      }
      return false;
    }

    _tryMarkdownHrOnEnter(editable) {
      const sel = window.getSelection();
      if (!sel || sel.rangeCount === 0 || !sel.isCollapsed) return false;
      const node = sel.focusNode;
      if (!node || node.nodeType !== Node.TEXT_NODE || !editable.contains(node)) return false;
      if (node.textContent.trim() !== '---') return false;
      const r = document.createRange();
      r.selectNodeContents(node);
      sel.removeAllRanges();
      sel.addRange(r);
      document.execCommand('delete');
      document.execCommand('insertHTML', false, '<hr /><p><br></p>');
      return true;
    }

    _tryAutoPair(editable, openCh, closeCh) {
      const sel = window.getSelection();
      if (!sel || sel.rangeCount === 0 || !sel.isCollapsed) return false;
      const node = sel.focusNode;
      if (!editable.contains(node)) return false;
      if (node.nodeType === Node.TEXT_NODE) {
        const nextChar = node.textContent.slice(sel.focusOffset, sel.focusOffset + 1);
        if (nextChar && !/\s/.test(nextChar)) return false;
      }
      document.execCommand('insertText', false, openCh + closeCh);
      const afterSel = window.getSelection();
      if (afterSel && afterSel.rangeCount > 0 && afterSel.focusNode.nodeType === Node.TEXT_NODE) {
        const r = document.createRange();
        const pos = Math.max(0, afterSel.focusOffset - 1);
        r.setStart(afterSel.focusNode, pos);
        r.setEnd(afterSel.focusNode, pos);
        afterSel.removeAllRanges();
        afterSel.addRange(r);
      }
      return true;
    }

    /* ----------------------------------------------------------------------
       7. Margin '+' Quick Block Inserter Handle
       ---------------------------------------------------------------------- */
    _bindBlockHandle() {
      if (!this.blockHandle || !this.blockMenu) return;
      this.blockHandle.addEventListener('mousedown', (e) => e.preventDefault());
      this.blockHandle.addEventListener('click', (e) => {
        e.stopPropagation();
        const opening = this.blockMenu.hidden || this.blockMenu.dataset.open === 'false';
        Physics.animateJellyPop(this.blockHandle, 0.85, 1.15, Physics.SPRING_POP);
        if (opening) {
          const rect = this.blockHandle.getBoundingClientRect();
          this.blockMenu.style.left = Math.round(rect.right + 8) + 'px';
          this.blockMenu.style.top = Math.round(Math.min(rect.top, window.innerHeight - 240)) + 'px';
          this.blockMenu.style.transformOrigin = 'top left';
        }
        Physics.setAnimatedVisible(this.blockMenu, opening, 150);
      });

      this.blockMenu.querySelectorAll('[data-block-insert]').forEach((item) => {
        item.addEventListener('click', () => {
          const kind = item.dataset.blockInsert;
          Physics.setAnimatedVisible(this.blockMenu, false, 140);
          this.wordPaper.focus();
          if (kind === 'h1') document.execCommand('formatBlock', false, 'h1');
          else if (kind === 'h2') document.execCommand('formatBlock', false, 'h2');
          else if (kind === 'quote') document.execCommand('formatBlock', false, 'blockquote');
          else if (kind === 'ul') document.execCommand('insertUnorderedList');
          else if (kind === 'table') {
            document.execCommand(
              'insertHTML',
              false,
              '<table><thead><tr><th></th><th></th><th></th></tr></thead><tbody><tr><td></td><td></td><td></td></tr><tr><td></td><td></td><td></td></tr></tbody></table><p><br></p>'
            );
          } else if (kind === 'hr') {
            document.execCommand('insertHTML', false, '<hr /><p><br></p>');
          }
          this.onDirty();
          requestAnimationFrame(() => this.updateCaret(false));
        });
      });

      document.addEventListener('click', (e) => {
        if (
          !this.blockMenu.hidden &&
          !this.blockMenu.contains(e.target) &&
          !this.blockHandle.contains(e.target)
        ) {
          Physics.setAnimatedVisible(this.blockMenu, false, 140);
        }
      });
    }

    updateBlockHandle() {
      if (!this.blockHandle || !this.wordPaper) return;
      if (this.activeEditable !== this.wordPaper || document.activeElement !== this.wordPaper) {
        this.blockHandle.dataset.visible = 'false';
        return;
      }
      const rect = getCaretRectInWrap(this.wordPaper, this.wrap);
      const paperRect = this.wordPaper.getBoundingClientRect();
      const wrapRect = this.wrap.getBoundingClientRect();
      if (!rect || paperRect.width < 100) {
        this.blockHandle.dataset.visible = 'false';
        return;
      }
      const left = paperRect.left - wrapRect.left + this.wrap.scrollLeft + 26;
      const top = rect.y + (rect.h - 24) / 2;
      this.blockHandle.style.transform = `translate3d(${Math.round(left)}px, ${Math.round(top)}px, 0)`;
      this.blockHandle.dataset.visible = 'true';
    }
  }

  global.OpenOfficeWritingFx = {
    DEFAULT_PREFS,
    WritingFxController
  };
})(window);
