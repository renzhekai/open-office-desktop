/* ==========================================================================
   Physics, Bouncy Spring Micro-Interactions & Streaming Blur-Fade Engine
   - Rule 4: Streaming text blur fade-in (90ms/char, 30ms stagger)
   - Rule 9: Exact 2nd-order spring physics:
       Drag (overdamped):         stiffness=1200, damping=80 (zeta ≈ 1.155)
       Like / Check (underdamped): stiffness=380, damping=18 (zeta ≈ 0.462)
       Jelly / Pop / Sliding Pill: tuned underdamped springs for QQ-bouncy feel
   - Rule 10: Copy success checkmark auto-fadeout after 2500ms
   ========================================================================== */

(function (global) {
  'use strict';

  const SPRING_DRAG = Object.freeze({ stiffness: 1200, damping: 80, mass: 1 });
  const SPRING_POP = Object.freeze({ stiffness: 380, damping: 18, mass: 1 });
  const SPRING_BOUNCE = Object.freeze({ stiffness: 580, damping: 23, mass: 1 });
  const SPRING_SLIDE = Object.freeze({ stiffness: 760, damping: 32, mass: 1 });
  const SPRING_JELLY = Object.freeze({ stiffness: 620, damping: 24, mass: 1 });

  function isReducedMotion() {
    if (document.documentElement.dataset.reducedMotion === 'true') return true;
    return window.matchMedia && window.matchMedia('(prefers-reduced-motion: reduce)').matches;
  }

  /**
   * 2D real-time second-order spring animator using sub-stepped semi-implicit Euler
   * so high stiffness (k=1200) remains unconditionally stable at 60–144 Hz.
   */
  class Spring2D {
    constructor(config, initialX, initialY, onUpdate, onRest, precision) {
      this.k = config.stiffness;
      this.c = config.damping;
      this.m = config.mass || 1;
      this.precision = typeof precision === 'number' ? precision : 0.004;
      this.x = initialX;
      this.y = initialY;
      this.vx = 0;
      this.vy = 0;
      this.tx = initialX;
      this.ty = initialY;
      this.onUpdate = onUpdate;
      this.onRest = onRest || null;
      this._raf = 0;
      this._last = 0;
    }

    setConfig(config) {
      this.k = config.stiffness;
      this.c = config.damping;
      this.m = config.mass || 1;
    }

    setImmediate(x, y) {
      this.stop();
      this.x = this.tx = x;
      this.y = this.ty = y;
      this.vx = this.vy = 0;
      this.onUpdate(this.x, this.y, 0, 0);
    }

    to(tx, ty, vx, vy) {
      this.tx = tx;
      this.ty = ty;
      if (typeof vx === 'number') this.vx = vx;
      if (typeof vy === 'number') this.vy = vy;
      if (isReducedMotion()) {
        this.setImmediate(tx, ty);
        if (this.onRest) this.onRest();
        return;
      }
      if (!this._raf) {
        this._last = performance.now();
        this._raf = requestAnimationFrame(this._step.bind(this));
      }
    }

    stop() {
      if (this._raf) {
        cancelAnimationFrame(this._raf);
        this._raf = 0;
      }
    }

    _step(now) {
      const dtTotal = Math.min((now - this._last) / 1000, 0.05);
      this._last = now;

      const subSteps = Math.max(1, Math.ceil(dtTotal / 0.002));
      const dt = dtTotal / subSteps;

      for (let i = 0; i < subSteps; i++) {
        const ax = (-this.k * (this.x - this.tx) - this.c * this.vx) / this.m;
        const ay = (-this.k * (this.y - this.ty) - this.c * this.vy) / this.m;
        this.vx += ax * dt;
        this.vy += ay * dt;
        this.x += this.vx * dt;
        this.y += this.vy * dt;
      }

      const vTol = this.precision * 16;
      const settled =
        Math.abs(this.x - this.tx) < this.precision &&
        Math.abs(this.y - this.ty) < this.precision &&
        Math.abs(this.vx) < vTol &&
        Math.abs(this.vy) < vTol;

      if (settled) {
        this.x = this.tx;
        this.y = this.ty;
        this.vx = this.vy = 0;
        this._raf = 0;
        this.onUpdate(this.x, this.y, 0, 0);
        if (this.onRest) this.onRest();
        return;
      }

      this.onUpdate(this.x, this.y, this.vx, this.vy);
      this._raf = requestAnimationFrame(this._step.bind(this));
    }
  }

  /**
   * Underdamped spring scale pop (380/18) for like, check, and copy icons.
   */
  function animateSpringScale(element, fromScale, toScale, config) {
    if (!element) return;
    if (element._scaleSpring) element._scaleSpring.stop();
    if (isReducedMotion()) {
      element.style.transform = `scale(${toScale})`;
      return;
    }
    const spring = new Spring2D(
      config || SPRING_POP,
      fromScale,
      0,
      (val) => {
        element.style.transform = `scale(${val.toFixed(4)})`;
      },
      () => {
        if (toScale === 1) element.style.transform = '';
      }
    );
    element._scaleSpring = spring;
    spring.to(toScale, 0, 2.4, 0);
  }

  /**
   * QQ-bouncy squash-and-stretch ("果冻 Q 弹") animation on independent X/Y spring axes.
   * Gives tactile jelly elasticity on button releases, card pops, and completion pings.
   */
  function animateJellyPop(element, startSx, startSy, config) {
    if (!element) return;
    if (element._jellySpring) element._jellySpring.stop();
    const sx0 = typeof startSx === 'number' ? startSx : 1.07;
    const sy0 = typeof startSy === 'number' ? startSy : 0.93;
    if (isReducedMotion()) {
      element.style.transform = '';
      return;
    }
    const spring = new Spring2D(
      config || SPRING_JELLY,
      sx0,
      sy0,
      (sx, sy) => {
        element.style.transform = `scale(${sx.toFixed(4)}, ${sy.toFixed(4)})`;
      },
      () => {
        element.style.transform = '';
      }
    );
    element._jellySpring = spring;
    spring.to(1, 1, -0.6, 0.7);
  }

  /**
   * Attaches tactile press-squash + jelly-rebound behavior to interactive cards/buttons.
   */
  function attachJellyPress(element, intensity) {
    if (!element || element._jellyBound) return;
    element._jellyBound = true;
    const strength = intensity || 1;
    const pressSx = 1 + 0.025 * strength;
    const pressSy = 1 - 0.045 * strength;
    const popSx = 1 - 0.03 * strength;
    const popSy = 1 + 0.04 * strength;
    let down = false;

    element.addEventListener('pointerdown', (e) => {
      if (e.button !== 0 || element.disabled) return;
      down = true;
      if (isReducedMotion()) return;
      if (element._jellySpring) element._jellySpring.stop();
      element.style.transition = 'transform 90ms cubic-bezier(0.22, 1, 0.36, 1)';
      element.style.transform = `scale(${pressSx.toFixed(3)}, ${pressSy.toFixed(3)})`;
    });

    const release = (wasClick) => {
      if (!down) return;
      down = false;
      element.style.transition = '';
      if (wasClick) {
        animateJellyPop(element, popSx, popSy, SPRING_BOUNCE);
      } else {
        animateJellyPop(element, pressSx, pressSy, SPRING_JELLY);
      }
    };

    element.addEventListener('pointerup', () => release(true));
    element.addEventListener('pointerleave', () => release(false));
    element.addEventListener('pointercancel', () => release(false));
  }

  /**
   * Sliding Spring Indicator for segmented controls, nav pills, and ribbon tab underlines.
   * Smoothly glides x & width with slight underdamped overshoot.
   */
  function syncSlidingIndicator(container, activeEl, mode, immediate) {
    if (!container) return;
    let indicator = container.querySelector(':scope > .spring-indicator');
    if (!indicator) {
      indicator = document.createElement('span');
      indicator.className = mode === 'underline' ? 'spring-indicator is-underline' : 'spring-indicator';
      indicator.setAttribute('aria-hidden', 'true');
      container.prepend(indicator);
    }

    if (!activeEl || activeEl.hidden || activeEl.offsetWidth === 0) {
      indicator.style.opacity = '0';
      return;
    }

    const cRect = container.getBoundingClientRect();
    const aRect = activeEl.getBoundingClientRect();
    const inset = mode === 'underline' ? 10 : 0;
    const targetX = aRect.left - cRect.left + inset;
    const targetW = Math.max(8, aRect.width - inset * 2);

    indicator.style.opacity = '1';

    if (!indicator._spring) {
      indicator._spring = new Spring2D(
        SPRING_SLIDE,
        targetX,
        targetW,
        (x, w, vx) => {
          const stretch = Math.min(0.07, Math.abs(vx) * 0.00003);
          indicator.style.width = `${Math.max(6, w).toFixed(2)}px`;
          indicator.style.transform = `translate3d(${x.toFixed(2)}px, 0, 0) scaleY(${(1 - stretch).toFixed(4)})`;
        },
        null,
        0.35
      );
      indicator._spring.setImmediate(targetX, targetW);
      return;
    }

    if (immediate || isReducedMotion()) {
      indicator._spring.setImmediate(targetX, targetW);
    } else {
      indicator._spring.to(targetX, targetW);
    }
  }

  /**
   * Smooth animated open/close helper for modals, popovers, drawers, and float cards.
   * Prevents jarring display:none snapping while keeping [hidden] accessibility semantics.
   */
  function setAnimatedVisible(el, visible, closeDelayMs) {
    if (!el) return;
    if (el._animTimer) {
      clearTimeout(el._animTimer);
      el._animTimer = 0;
    }
    if (visible) {
      el.hidden = false;
      if (isReducedMotion()) {
        el.dataset.open = 'true';
        return;
      }
      el.dataset.open = 'false';
      void el.offsetWidth;
      requestAnimationFrame(() => {
        el.dataset.open = 'true';
      });
    } else {
      if (el.hidden) return;
      el.dataset.open = 'false';
      if (isReducedMotion()) {
        el.hidden = true;
        return;
      }
      el._animTimer = window.setTimeout(() => {
        el._animTimer = 0;
        if (el.dataset.open === 'false') el.hidden = true;
      }, closeDelayMs || 195);
    }
  }

  /**
   * Rule 4: Stream text with per-character 90ms blur fade-in, staggered by 30ms.
   */
  function streamBlurText(container, fullText, onTick) {
    if (!container) return { cancel: function () {}, done: Promise.resolve() };
    container.textContent = '';

    if (isReducedMotion()) {
      container.textContent = fullText;
      if (onTick) onTick();
      return { cancel: function () {}, done: Promise.resolve() };
    }

    const chars = Array.from(fullText);
    let idx = 0;
    let cancelled = false;
    let timer = 0;

    let resolveDone;
    const done = new Promise((res) => {
      resolveDone = res;
    });

    function emitNext() {
      if (cancelled) {
        resolveDone();
        return;
      }
      if (idx >= chars.length) {
        timer = window.setTimeout(() => {
          if (!cancelled) container.textContent = fullText;
          resolveDone();
        }, 120);
        return;
      }
      const ch = chars[idx++];
      if (ch === '\n') {
        container.appendChild(document.createElement('br'));
      } else {
        const span = document.createElement('span');
        span.className = 'stream-char';
        span.textContent = ch;
        container.appendChild(span);
      }
      if (onTick) onTick();
      timer = window.setTimeout(emitNext, 30);
    }

    emitNext();

    return {
      cancel: function () {
        cancelled = true;
        if (timer) clearTimeout(timer);
        if (idx > 0 && idx < chars.length) {
          container.textContent = chars.slice(0, idx).join('');
        }
        resolveDone();
      },
      done: done
    };
  }

  /**
   * Rule 10 + Rule 9: Copy to clipboard, spring-pop checkmark (380/18),
   * and fade out automatically after 2500ms.
   */
  function triggerCopyFeedback(button, textToCopy, onResult) {
    const applyFeedback = () => {
      if (button._copyTimer1) clearTimeout(button._copyTimer1);
      if (button._copyTimer2) clearTimeout(button._copyTimer2);

      delete button.dataset.fading;
      button.dataset.copied = 'true';

      const checkIcon = button.querySelector('.copy-icon-check');
      if (checkIcon) animateSpringScale(checkIcon, 0.45, 1.0, SPRING_POP);
      animateJellyPop(button, 1.05, 0.94, SPRING_POP);

      button._copyTimer1 = window.setTimeout(() => {
        button.dataset.fading = 'true';
        button._copyTimer2 = window.setTimeout(() => {
          delete button.dataset.copied;
          delete button.dataset.fading;
        }, 390);
      }, 2500);
    };

    if (navigator.clipboard && navigator.clipboard.writeText) {
      navigator.clipboard.writeText(textToCopy).then(
        () => {
          applyFeedback();
          if (onResult) onResult(true);
        },
        () => {
          fallbackCopy(textToCopy);
          applyFeedback();
          if (onResult) onResult(true);
        }
      );
    } else {
      fallbackCopy(textToCopy);
      applyFeedback();
      if (onResult) onResult(true);
    }
  }

  function fallbackCopy(text) {
    const ta = document.createElement('textarea');
    ta.value = text;
    ta.style.position = 'fixed';
    ta.style.opacity = '0';
    document.body.appendChild(ta);
    ta.select();
    try {
      document.execCommand('copy');
    } catch (_) {}
    document.body.removeChild(ta);
  }

  /**
   * Paints the luminous 3-petal glass assistant orb on a Retina-aware <canvas>
   * Enhanced with liquid thinking pulse, breathing jelly radius, and dual energy arcs!
   */
  function paintGlassOrb(canvas, t, energy, dark, thinking) {
    if (!canvas) return;
    const dpr = Math.min(window.devicePixelRatio || 1, 2);
    const size = 70; // Extra margin around the 50px orb for breathing glow & activity ring
    if (canvas.width !== size * dpr || canvas.height !== size * dpr) {
      canvas.width = size * dpr;
      canvas.height = size * dpr;
    }
    const ctx = canvas.getContext('2d');
    ctx.save();
    ctx.scale(dpr, dpr);
    ctx.clearRect(0, 0, size, size);

    const cx = size / 2;
    const cy = size / 2;
    const R = 25;

    // Breathing glow aura behind the glass orb while AI is thinking/working
    if (energy > 0.02) {
      const pulse = 1 + 0.09 * Math.sin(t * 5.0);
      const auraR = R * 1.36 * pulse;
      const aura = ctx.createRadialGradient(cx, cy, R * 0.55, cx, cy, auraR);
      const baseAlpha = (thinking ? 0.42 : 0.28) * energy;
      aura.addColorStop(0, dark ? `rgba(94, 155, 255, ${baseAlpha})` : `rgba(47, 107, 255, ${baseAlpha})`);
      aura.addColorStop(0.55, dark ? `rgba(116, 108, 255, ${baseAlpha * 0.45})` : `rgba(94, 92, 230, ${baseAlpha * 0.35})`);
      aura.addColorStop(1, 'rgba(47, 107, 255, 0)');
      ctx.fillStyle = aura;
      ctx.beginPath();
      ctx.arc(cx, cy, auraR, 0, Math.PI * 2);
      ctx.fill();
    }

    // Subtle liquid jelly breathing when thinking
    ctx.save();
    if (energy > 0.02 && !isReducedMotion()) {
      const jellyWave = Math.sin(t * 5.2);
      const sx = 1 + 0.032 * energy * jellyWave;
      const sy = 1 - 0.028 * energy * jellyWave;
      ctx.translate(cx, cy);
      ctx.scale(sx, sy);
      ctx.translate(-cx, -cy);
    }

    // Glass body gradient
    const glass = ctx.createRadialGradient(cx - 0.22 * R, cy - 0.3 * R, 1, cx, cy, R * 1.28);
    if (dark) {
      glass.addColorStop(0.0, '#555E70');
      glass.addColorStop(0.55, '#2C313C');
      glass.addColorStop(0.86, '#1C2028');
      glass.addColorStop(1.0, '#101318');
    } else {
      glass.addColorStop(0.0, '#FFFFFF');
      glass.addColorStop(0.5, '#ECF1F9');
      glass.addColorStop(0.82, '#D0DAEA');
      glass.addColorStop(1.0, '#A6B6D0');
    }

    ctx.beginPath();
    ctx.arc(cx, cy, R, 0, Math.PI * 2);
    ctx.fillStyle = glass;
    ctx.fill();

    // Clip interior
    ctx.save();
    ctx.beginPath();
    ctx.arc(cx, cy, R, 0, Math.PI * 2);
    ctx.clip();

    const tones = [
      { deep: '#2F6BFF', light: '#9CC0FF' },
      { deep: '#0FB383', light: '#95E6C8' },
      { deep: '#FF8633', light: '#FFD299' }
    ];
    const spinDeg = t * (10 + (thinking ? 135 : 85) * energy);
    const petalBloom = 1 + 0.09 * energy * Math.sin(t * 4.4);
    ctx.globalCompositeOperation = dark ? 'screen' : 'source-over';

    for (let k = 0; k < 3; k++) {
      ctx.save();
      ctx.translate(cx, cy);
      ctx.rotate(((spinDeg + k * 120) * Math.PI) / 180);
      ctx.scale(petalBloom, petalBloom);

      ctx.beginPath();
      ctx.moveTo(0, 0.05 * R);
      ctx.bezierCurveTo(0.3 * R, -0.02 * R, 0.36 * R, -0.4 * R, 0.18 * R, -0.63 * R);
      ctx.bezierCurveTo(0.0, -0.46 * R, -0.24 * R, -0.12 * R, 0, 0.05 * R);

      const tint = ctx.createLinearGradient(-0.22 * R, -0.22 * R, 0.34 * R, -0.3 * R);
      tint.addColorStop(0, tones[k].deep);
      tint.addColorStop(1, tones[k].light);
      ctx.globalAlpha = dark ? 0.92 : 0.93;
      ctx.fillStyle = tint;
      ctx.fill();
      ctx.restore();
    }

    ctx.globalCompositeOperation = 'source-over';
    ctx.globalAlpha = 1;

    // Luminous breathing core
    const coreR = R * 0.27 * (1 + 0.18 * energy * Math.sin(t * 5.6));
    const core = ctx.createRadialGradient(cx, cy, 0, cx, cy, coreR);
    core.addColorStop(0, 'rgba(255,255,255,1)');
    core.addColorStop(0.4, 'rgba(255,255,255,0.88)');
    core.addColorStop(1, 'rgba(255,255,255,0)');
    ctx.fillStyle = core;
    ctx.beginPath();
    ctx.arc(cx, cy, coreR, 0, Math.PI * 2);
    ctx.fill();

    // Bottom caustic light
    ctx.save();
    ctx.translate(cx, cy + 0.64 * R);
    ctx.scale(1, 0.42);
    const caustic = ctx.createRadialGradient(0, 0, 0, 0, 0, 0.62 * R);
    caustic.addColorStop(0, dark ? 'rgba(255,255,255,0.22)' : 'rgba(255,255,255,0.72)');
    caustic.addColorStop(1, 'rgba(255,255,255,0)');
    ctx.fillStyle = caustic;
    ctx.beginPath();
    ctx.arc(0, 0, 0.62 * R, 0, Math.PI * 2);
    ctx.fill();
    ctx.restore();

    // Upper sheen & specular highlight
    const sheen = ctx.createLinearGradient(cx, cy - R, cx, cy - 0.05 * R);
    sheen.addColorStop(0, dark ? 'rgba(255,255,255,0.26)' : 'rgba(255,255,255,0.72)');
    sheen.addColorStop(1, 'rgba(255,255,255,0)');
    ctx.fillStyle = sheen;
    ctx.beginPath();
    ctx.ellipse(cx, cy - 0.51 * R, 0.7 * R, 0.46 * R, 0, 0, Math.PI * 2);
    ctx.fill();

    ctx.save();
    ctx.translate(cx - 0.35 * R, cy - 0.52 * R);
    ctx.rotate((-32 * Math.PI) / 180);
    ctx.scale(1, 0.5);
    const spec = ctx.createRadialGradient(0, 0, 0, 0, 0, 0.22 * R);
    spec.addColorStop(0, 'rgba(255,255,255,0.96)');
    spec.addColorStop(0.6, 'rgba(255,255,255,0.48)');
    spec.addColorStop(1, 'rgba(255,255,255,0)');
    ctx.fillStyle = spec;
    ctx.beginPath();
    ctx.arc(0, 0, 0.22 * R, 0, Math.PI * 2);
    ctx.fill();
    ctx.restore();

    ctx.restore(); // end clip

    // Outer hairline + lit top inner rim
    ctx.beginPath();
    ctx.arc(cx, cy, R - 0.5, 0, Math.PI * 2);
    ctx.strokeStyle = dark ? 'rgba(255,255,255,0.22)' : 'rgba(30,50,100,0.26)';
    ctx.lineWidth = 0.9;
    ctx.stroke();

    const rim = ctx.createLinearGradient(cx, cy - R, cx, cy + R);
    rim.addColorStop(0, dark ? 'rgba(255,255,255,0.44)' : 'rgba(255,255,255,0.92)');
    rim.addColorStop(0.5, 'rgba(255,255,255,0)');
    rim.addColorStop(1, dark ? 'rgba(255,255,255,0.12)' : 'rgba(255,255,255,0.34)');
    ctx.beginPath();
    ctx.arc(cx, cy, R - 1.6, 0, Math.PI * 2);
    ctx.strokeStyle = rim;
    ctx.lineWidth = 1.1;
    ctx.stroke();

    ctx.restore(); // end jelly scale

    // Dual flowing activity arcs while thinking / streaming
    if (energy > 0.04) {
      const start1 = (t * 4.8) % (Math.PI * 2);
      const sweep1 = Math.PI * (0.65 + 0.25 * Math.sin(t * 3.1));
      ctx.save();
      ctx.globalAlpha = energy;
      ctx.beginPath();
      ctx.arc(cx, cy, R + 3.4, start1, start1 + sweep1);
      ctx.strokeStyle = dark ? '#639DFF' : '#2F6BFF';
      ctx.lineWidth = 2.2;
      ctx.lineCap = 'round';
      ctx.stroke();

      // Secondary emerald/indigo companion comet arc
      const start2 = (-t * 3.2 + 2.1) % (Math.PI * 2);
      ctx.globalAlpha = energy * 0.55;
      ctx.beginPath();
      ctx.arc(cx, cy, R + 6.0, start2, start2 + Math.PI * 0.42);
      ctx.strokeStyle = dark ? '#38D39F' : '#5E5CE6';
      ctx.lineWidth = 1.4;
      ctx.lineCap = 'round';
      ctx.stroke();
      ctx.restore();
    }

    ctx.restore();
  }

  global.OpenOfficePhysics = {
    SPRING_DRAG,
    SPRING_POP,
    SPRING_BOUNCE,
    SPRING_SLIDE,
    SPRING_JELLY,
    Spring2D,
    animateSpringScale,
    animateJellyPop,
    attachJellyPress,
    syncSlidingIndicator,
    setAnimatedVisible,
    streamBlurText,
    triggerCopyFeedback,
    paintGlassOrb,
    isReducedMotion
  };
})(window);
