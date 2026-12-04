/* ==========================================================================
   Open Office · Frontend v2 Visual Prototype Application Logic
   - Strictly ZERO fake data: recent files, chat history, cloud providers,
     and style learning counts all start empty and reflect real user actions.
   - Expressive QQ-bouncy spring physics, silky view/loading transitions,
     and dedicated AI Thinking animations (with real elapsed timer & cancel).
   - Zero mutations to legacy codebase.
   ========================================================================== */

(function () {
  'use strict';

  const Physics = window.OpenOfficePhysics;
  const Catalog = window.OpenOfficeCatalog;
  const WritingFx = window.OpenOfficeWritingFx;

  const STORAGE_KEY = 'open_office_v2_prototype_state_v1';

  /* ------------------------------------------------------------------------
     State (Persisted preferences + Real runtime data only)
     ------------------------------------------------------------------------ */
  function loadPersisted() {
    try {
      const raw = localStorage.getItem(STORAGE_KEY);
      if (!raw) return {};
      const parsed = JSON.parse(raw);
      return parsed && typeof parsed === 'object' ? parsed : {};
    } catch (_) {
      return {};
    }
  }

  const saved = loadPersisted();

  const state = {
    theme: saved.theme === 'dark' ? 'dark' : 'light',
    reducedMotion: Boolean(saved.reducedMotion),
    aiMode: saved.aiMode === 'docked' ? 'docked' : 'floating', // 'floating' | 'docked'
    aiVisible: false,
    aiFloatExpanded: false,
    aiHistoryView: false,
    railCollapsed: false,
    railManual: false,
    view: 'home', // 'home' | 'editor'
    ribbonTab: 'home',
    settingsTab: 'general',
    activeModelKey: saved.activeModelKey || 'builtin:qwen3-4b',
    useOllama: Boolean(saved.useOllama),
    cloudProviders: Array.isArray(saved.cloudProviders) ? saved.cloudProviders : [],
    styleManual: saved.styleManual && typeof saved.styleManual === 'object' ? saved.styleManual : {},
    stylePaused: Boolean(saved.stylePaused),
    recentFiles: Array.isArray(saved.recentFiles) ? saved.recentFiles : [],
    conversations: Array.isArray(saved.conversations) ? saved.conversations : [],
    currentConvId: null,

    // Live AI thinking & streaming state
    activeStream: null,
    activeThinkTimer: 0,
    activeThinkInterval: 0,
    activeThinkRow: null,
    aiThinking: false,
    aiWorking: false,
    specThinkingDemo: false,

    // Active document (null until user creates or opens a real file)
    doc: null,
    untitledCounters: { text: 0, spreadsheet: 0, presentation: 0 },
    zoom: 100,

    // Spreadsheet runtime state (supports smooth spring cursor & drag multi-cell range)
    sheet: {
      rows: 20,
      cols: 10,
      selectedRow: 0,
      selectedCol: 0,
      anchorRow: 0,
      anchorCol: 0,
      focusRow: 0,
      focusCol: 0,
      dragging: false,
      cells: {}
    },

    // Creation Flow preferences (persisted)
    writingPrefs: {
      ...WritingFx.DEFAULT_PREFS,
      ...(saved.writingPrefs && typeof saved.writingPrefs === 'object' ? saved.writingPrefs : {})
    },

    // Presentation runtime state
    slides: [],
    activeSlideIndex: 0
  };

  let writingFx = null;

  function persist() {
    try {
      localStorage.setItem(
        STORAGE_KEY,
        JSON.stringify({
          theme: state.theme,
          reducedMotion: state.reducedMotion,
          aiMode: state.aiMode,
          activeModelKey: state.activeModelKey,
          useOllama: state.useOllama,
          cloudProviders: state.cloudProviders,
          styleManual: state.styleManual,
          stylePaused: state.stylePaused,
          writingPrefs: state.writingPrefs,
          recentFiles: state.recentFiles.slice(0, 20),
          conversations: state.conversations.slice(0, 30)
        })
      );
    } catch (_) {
      // Storage unavailable
    }
  }

  /* ------------------------------------------------------------------------
     DOM Helpers & References
     ------------------------------------------------------------------------ */
  const $ = (id) => document.getElementById(id);

  const els = {
    appMenuBtn: $('appMenuBtn'),
    appMenu: $('appMenu'),
    menuSave: $('menuSave'),
    menuSaveAs: $('menuSaveAs'),
    titlebarNav: document.querySelector('.titlebar-nav'),
    pillHome: $('pillHome'),
    pillDoc: $('pillDoc'),
    pillDocDot: $('pillDocDot'),
    pillDocName: $('pillDocName'),
    pillDirtyDot: $('pillDirtyDot'),
    titlebarDocActions: $('titlebarDocActions'),
    tbUndoBtn: $('tbUndoBtn'),
    tbRedoBtn: $('tbRedoBtn'),
    tbSaveBtn: $('tbSaveBtn'),
    tbSaveAsBtn: $('tbSaveAsBtn'),
    specToggleBtn: $('specToggleBtn'),
    themeToggleBtn: $('themeToggleBtn'),
    themeIconSun: $('themeIconSun'),
    themeIconMoon: $('themeIconMoon'),
    aiToggleBtn: $('aiToggleBtn'),
    settingsBtn: $('settingsBtn'),

    leftRail: $('leftRail'),
    railHome: $('railHome'),
    railOpen: $('railOpen'),
    railEditor: $('railEditor'),
    railStyleProfile: $('railStyleProfile'),
    railSettings: $('railSettings'),
    railCollapseBtn: $('railCollapseBtn'),

    workspaceStage: $('workspaceStage'),
    homeView: $('homeView'),
    homeOpenBtn: $('homeOpenBtn'),
    homeDropzone: $('homeDropzone'),
    recentEmptyState: $('recentEmptyState'),
    recentList: $('recentList'),
    clearRecentBtn: $('clearRecentBtn'),
    homeAiCapsule: $('homeAiCapsule'),

    editorView: $('editorView'),
    ribbonTabs: $('ribbonTabs'),
    ribbonBar: $('ribbonBar'),
    editorStyleSelect: $('editorStyleSelect'),
    editorCanvasWrap: $('editorCanvasWrap'),
    canvasShimmerVeil: $('canvasShimmerVeil'),
    blockPlusHandle: $('blockPlusHandle'),
    blockInsertMenu: $('blockInsertMenu'),
    floatingFormatBar: $('floatingFormatBar'),
    wordStage: $('wordStage'),
    wordPaper: $('wordPaper'),
    sheetStage: $('sheetStage'),
    sheetScroll: $('sheetScroll'),
    sheetSelFrame: $('sheetSelFrame'),
    cellRefBox: $('cellRefBox'),
    formulaInput: $('formulaInput'),
    sheetTable: $('sheetTable'),
    slideStage: $('slideStage'),
    slideThumbs: $('slideThumbs'),
    slideBoard: $('slideBoard'),
    slideTitleEdit: $('slideTitleEdit'),
    slideBodyEdit: $('slideBodyEdit'),
    editorKindBadge: $('editorKindBadge'),
    editorLiveMetrics: $('editorLiveMetrics'),
    editorSaveState: $('editorSaveState'),
    focusModeQuickBtn: $('focusModeQuickBtn'),
    creationPrefsBtn: $('creationPrefsBtn'),
    creationPrefsPopover: $('creationPrefsPopover'),
    zoomHudPill: $('zoomHudPill'),
    zoomSlider: $('zoomSlider'),
    zoomValue: $('zoomValue'),

    assistantFloatLayer: $('assistantFloatLayer'),
    assistantFloatCard: $('assistantFloatCard'),
    assistantOrbAnchor: $('assistantOrbAnchor'),
    glassOrbBtn: $('glassOrbBtn'),
    orbCanvas: $('orbCanvas'),
    copilotDock: $('copilotDock'),
    assistantPanelMount: $('assistantPanelMount'),
    assistantPanel: $('assistantPanel'),
    aiNewChatBtn: $('aiNewChatBtn'),
    aiHistoryBtn: $('aiHistoryBtn'),
    aiDockSwitchBtn: $('aiDockSwitchBtn'),
    aiCloseBtn: $('aiCloseBtn'),
    assistantStream: $('assistantStream'),
    quickbarContext: $('quickbarContext'),
    quickChipRow: $('quickChipRow'),
    modelSwitchBtn: $('modelSwitchBtn'),
    modelSwitchLabel: $('modelSwitchLabel'),
    modelMenu: $('modelMenu'),
    slashPopup: $('slashPopup'),
    composerInput: $('composerInput'),
    sendBtn: $('sendBtn'),

    settingsBackdrop: $('settingsBackdrop'),
    settingsHeading: $('settingsHeading'),
    settingsBody: $('settingsBody'),
    settingsCloseBtn: $('settingsCloseBtn'),

    cloudBackdrop: $('cloudBackdrop'),
    cloudModalTitle: $('cloudModalTitle'),
    cloudCloseBtn: $('cloudCloseBtn'),
    cloudCancelBtn: $('cloudCancelBtn'),
    cloudSaveBtn: $('cloudSaveBtn'),
    cloudNameInput: $('cloudNameInput'),
    cloudUrlInput: $('cloudUrlInput'),
    cloudKeyInput: $('cloudKeyInput'),
    cloudModelsInput: $('cloudModelsInput'),
    cloudFormError: $('cloudFormError'),

    aboutBackdrop: $('aboutBackdrop'),
    aboutCloseBtn: $('aboutCloseBtn'),
    aboutOkBtn: $('aboutOkBtn'),

    specDrawer: $('specDrawer'),
    specCloseBtn: $('specCloseBtn'),
    specThinkingBtn: $('specThinkingBtn'),
    specThinkingPreview: $('specThinkingPreview'),
    specThinkSec: $('specThinkSec'),
    specSlidingSeg: $('specSlidingSeg'),
    specLiquidSwitch: $('specLiquidSwitch'),
    specSwitchTheme: $('specSwitchTheme'),
    specL0: $('specL0'),
    specL1: $('specL1'),
    specL2: $('specL2'),
    specL3: $('specL3'),
    specWeightReadout: $('specWeightReadout'),
    specStreamBtn: $('specStreamBtn'),
    specStreamTarget: $('specStreamTarget'),
    specClock: $('specClock'),
    specCollapseBtn: $('specCollapseBtn'),
    specCollapseGrid: $('specCollapseGrid'),
    specWrapSlider: $('specWrapSlider'),
    specWrapDemo: $('specWrapDemo'),
    specSpringPad: $('specSpringPad'),
    specSpringPuck: $('specSpringPuck'),
    specLikeBtn: $('specLikeBtn'),
    specCheckBtn: $('specCheckBtn'),
    specCopyBtn: $('specCopyBtn'),

    hiddenFileInput: $('hiddenFileInput'),
    toastRack: $('toastRack')
  };

  function toast(message) {
    const item = document.createElement('div');
    item.className = 'toast';
    item.textContent = message;
    els.toastRack.appendChild(item);
    window.setTimeout(() => {
      item.style.transition = 'opacity 220ms ease, transform 240ms cubic-bezier(0.4, 0, 0.2, 1)';
      item.style.opacity = '0';
      item.style.transform = 'translateY(8px) scale(0.92)';
      window.setTimeout(() => item.remove(), 250);
    }, 2400);
  }

  function formatBytes(bytes) {
    if (typeof bytes !== 'number' || Number.isNaN(bytes)) return '—';
    if (bytes < 1024) return bytes + ' B';
    if (bytes < 1024 * 1024) return (bytes / 1024).toFixed(1) + ' KB';
    return (bytes / (1024 * 1024)).toFixed(1) + ' MB';
  }

  function formatTimestamp(ms) {
    if (!ms) return '—';
    const d = new Date(ms);
    const pad = (n) => String(n).padStart(2, '0');
    return `${d.getFullYear()}-${pad(d.getMonth() + 1)}-${pad(d.getDate())} ${pad(d.getHours())}:${pad(d.getMinutes())}`;
  }

  function kindLabel(kind) {
    if (kind === 'spreadsheet') return 'XLSX 表格';
    if (kind === 'presentation') return 'PPTX 演示';
    if (kind === 'pdf') return 'PDF 文档';
    return 'DOCX 文档';
  }

  function classifyExtension(filename) {
    const ext = (filename.split('.').pop() || '').toLowerCase();
    if (ext === 'xlsx' || ext === 'xls' || ext === 'csv') return 'spreadsheet';
    if (ext === 'pptx' || ext === 'ppt') return 'presentation';
    if (ext === 'pdf') return 'pdf';
    return 'text';
  }

  /* ------------------------------------------------------------------------
     Silky View Entrance & Loading Shimmer Triggers
     ------------------------------------------------------------------------ */
  function triggerHomeStagger() {
    if (Physics.isReducedMotion()) return;
    els.homeView.dataset.animate = 'false';
    void els.homeView.offsetWidth;
    els.homeView.dataset.animate = 'true';
  }

  function triggerCanvasReveal() {
    if (Physics.isReducedMotion()) return;
    els.editorCanvasWrap.dataset.entering = 'false';
    els.canvasShimmerVeil.dataset.active = 'false';
    void els.editorCanvasWrap.offsetWidth;
    els.editorCanvasWrap.dataset.entering = 'true';
    els.canvasShimmerVeil.dataset.active = 'true';
    window.setTimeout(() => {
      els.canvasShimmerVeil.dataset.active = 'false';
    }, 660);
  }

  function syncTitlebarNavPill(immediate) {
    const active = state.view === 'editor' && !els.pillDoc.hidden ? els.pillDoc : els.pillHome;
    Physics.syncSlidingIndicator(els.titlebarNav, active, 'pill', immediate);
  }

  function syncRibbonUnderline(immediate) {
    const active = els.ribbonTabs.querySelector('.ribbon-tab[data-active="true"]');
    Physics.syncSlidingIndicator(els.ribbonTabs, active, 'underline', immediate);
  }

  /* ------------------------------------------------------------------------
     Theme & Reduced Motion
     ------------------------------------------------------------------------ */
  function applyTheme() {
    document.documentElement.dataset.theme = state.theme;
    document.documentElement.dataset.reducedMotion = state.reducedMotion ? 'true' : 'false';
    const isDark = state.theme === 'dark';
    if (isDark) {
      els.themeIconSun.setAttribute('hidden', '');
      els.themeIconMoon.removeAttribute('hidden');
    } else {
      els.themeIconSun.removeAttribute('hidden');
      els.themeIconMoon.setAttribute('hidden', '');
    }
    els.themeToggleBtn.title = isDark ? '切换为浅色外观' : '切换为深色外观';

    if (isDark) {
      els.specL0.textContent = '10.0%';
      els.specL1.textContent = '12.2%';
      els.specL2.textContent = '14.8%';
      els.specL3.textContent = '17.6%';
      els.specWeightReadout.textContent = '360 / 460 / 560（−40）';
    } else {
      els.specL0.textContent = '95.5%';
      els.specL1.textContent = '93.5%';
      els.specL2.textContent = '98.5%';
      els.specL3.textContent = '90.8%';
      els.specWeightReadout.textContent = '400 / 500 / 600';
    }
    if (writingFx) writingFx.applyPreferences(state.writingPrefs);
    persist();
  }

  /* ------------------------------------------------------------------------
     View Switching & Collapsible Left Rail
     ------------------------------------------------------------------------ */
  function setView(view, skipAnim) {
    if (view === 'editor' && !state.doc) return;
    const changed = state.view !== view;
    state.view = view;
    const isHome = view === 'home';

    els.homeView.hidden = !isHome;
    els.editorView.hidden = isHome;
    els.titlebarDocActions.hidden = isHome || !state.doc;

    els.pillHome.dataset.active = isHome ? 'true' : 'false';
    els.pillDoc.dataset.active = !isHome ? 'true' : 'false';
    els.railHome.dataset.active = isHome ? 'true' : 'false';
    els.railEditor.dataset.active = !isHome ? 'true' : 'false';

    if (!state.railManual) {
      state.railCollapsed = !isHome;
    }
    els.leftRail.dataset.collapsed = state.railCollapsed ? 'true' : 'false';

    requestAnimationFrame(() => {
      syncTitlebarNavPill(!changed);
      if (!isHome) syncRibbonUnderline(true);
    });

    if (isHome && !skipAnim) {
      triggerHomeStagger();
    } else if (!isHome && !skipAnim) {
      triggerCanvasReveal();
    }

    syncAssistantMount();
    if (!isHome) {
      window.setTimeout(() => updateOrbBounds(false), 60);
    }
  }

  function updateDocumentChrome() {
    const hasDoc = Boolean(state.doc);
    els.pillDoc.hidden = !hasDoc;
    els.railEditor.disabled = !hasDoc;
    els.menuSave.disabled = !hasDoc;
    els.menuSaveAs.disabled = !hasDoc;

    if (!hasDoc) {
      requestAnimationFrame(() => syncTitlebarNavPill(true));
      return;
    }
    els.pillDocDot.dataset.kind = state.doc.kind === 'pdf' ? 'text' : state.doc.kind;
    els.pillDocName.textContent = state.doc.name;
    els.pillDirtyDot.dataset.dirty = state.doc.dirty ? 'true' : 'false';
    els.editorKindBadge.textContent = kindLabel(state.doc.kind);
    els.editorSaveState.textContent = state.doc.dirty
      ? '有未保存修改'
      : state.doc.lastSavedAt
        ? '已保存 · ' + formatTimestamp(state.doc.lastSavedAt)
        : '尚未保存';
    updateQuickBarForDoc();
    requestAnimationFrame(() => syncTitlebarNavPill(false));
  }

  function markDirty() {
    if (!state.doc) return;
    state.doc.dirty = true;
    updateDocumentChrome();
    updateLiveMetrics();
  }

  /* ------------------------------------------------------------------------
     Document Creation, Real File Open & Recent Files (ZERO FAKE DATA)
     ------------------------------------------------------------------------ */
  function createBlankDocument(kind) {
    state.untitledCounters[kind] = (state.untitledCounters[kind] || 0) + 1;
    const n = state.untitledCounters[kind];
    const stems = { text: '文档', spreadsheet: '工作簿', presentation: '演示文稿' };
    const exts = { text: 'docx', spreadsheet: 'xlsx', presentation: 'pptx' };
    const name = `${stems[kind]}${n}.${exts[kind]}`;

    state.doc = {
      id: 'doc_' + Date.now(),
      name,
      kind,
      dirty: false,
      stylePackId: '',
      sourceType: 'created',
      lastSavedAt: 0
    };

    els.editorStyleSelect.value = '';
    applyEditorStylePack('');

    if (kind === 'text') {
      els.wordPaper.innerHTML = '';
    } else if (kind === 'spreadsheet') {
      state.sheet.cells = {};
      state.sheet.selectedRow = 0;
      state.sheet.selectedCol = 0;
      renderSheetGrid();
    } else if (kind === 'presentation') {
      state.slides = [{ title: '', body: '' }];
      state.activeSlideIndex = 0;
      renderSlides();
    }

    switchEditorStage(kind);
    state.ribbonTab = 'home';
    renderRibbon(false);
    updateDocumentChrome();
    updateLiveMetrics();

    if (!state.aiVisible) state.aiVisible = true;
    state.railManual = false;
    setView('editor');
    startNewConversation();
    toast(`已新建空白${kindLabel(kind)}：${name}`);
  }

  function handleRealFile(file) {
    if (!file) return;
    const kind = classifyExtension(file.name);
    const ext = (file.name.split('.').pop() || '').toLowerCase();

    const entry = {
      name: file.name,
      kind,
      size: file.size,
      modifiedAt: file.lastModified || Date.now()
    };
    state.recentFiles = [entry, ...state.recentFiles.filter((r) => r.name !== file.name)].slice(0, 20);
    persist();
    renderRecentFiles();

    state.doc = {
      id: 'file_' + Date.now(),
      name: file.name,
      kind: kind === 'pdf' ? 'text' : kind,
      dirty: false,
      stylePackId: '',
      sourceType: 'opened',
      lastSavedAt: file.lastModified || Date.now()
    };

    els.editorStyleSelect.value = '';
    applyEditorStylePack('');

    if (ext === 'txt' || ext === 'md') {
      const reader = new FileReader();
      reader.onload = () => {
        const text = String(reader.result || '');
        els.wordPaper.textContent = text;
        switchEditorStage('text');
        renderRibbon(false);
        updateDocumentChrome();
        updateLiveMetrics();
        if (!state.aiVisible) state.aiVisible = true;
        state.railManual = false;
        setView('editor');
        startNewConversation();
        toast(`已读取本地文件：${file.name}`);
      };
      reader.readAsText(file);
      return;
    }

    if (ext === 'csv') {
      const reader = new FileReader();
      reader.onload = () => {
        const text = String(reader.result || '');
        state.sheet.cells = {};
        const lines = text.split(/\r?\n/).slice(0, state.sheet.rows);
        lines.forEach((line, r) => {
          line.split(',').slice(0, state.sheet.cols).forEach((val, c) => {
            const trimmed = val.trim();
            if (trimmed) state.sheet.cells[colLetter(c) + (r + 1)] = trimmed;
          });
        });
        state.sheet.selectedRow = 0;
        state.sheet.selectedCol = 0;
        renderSheetGrid();
        switchEditorStage('spreadsheet');
        renderRibbon(false);
        updateDocumentChrome();
        updateLiveMetrics();
        if (!state.aiVisible) state.aiVisible = true;
        state.railManual = false;
        setView('editor');
        startNewConversation();
        toast(`已导入本地表格：${file.name}`);
      };
      reader.readAsText(file);
      return;
    }

    if (state.doc.kind === 'spreadsheet') {
      state.sheet.cells = {};
      renderSheetGrid();
    } else if (state.doc.kind === 'presentation') {
      state.slides = [{ title: '', body: '' }];
      state.activeSlideIndex = 0;
      renderSlides();
    } else {
      els.wordPaper.innerHTML = '';
    }
    switchEditorStage(state.doc.kind);
    renderRibbon(false);
    updateDocumentChrome();
    updateLiveMetrics();
    if (!state.aiVisible) state.aiVisible = true;
    state.railManual = false;
    setView('editor');
    startNewConversation();
    toast(`已记录 ${file.name}（${formatBytes(file.size)}）；二进制文档解析由桌面端 ONLYOFFICE 引擎完成`);
  }

  function renderRecentFiles() {
    const empty = state.recentFiles.length === 0;
    els.recentEmptyState.hidden = !empty;
    els.recentList.hidden = empty;
    els.clearRecentBtn.hidden = empty;
    if (empty) {
      els.recentList.innerHTML = '';
      return;
    }

    els.recentList.innerHTML = '';
    state.recentFiles.forEach((item) => {
      const btn = document.createElement('button');
      btn.type = 'button';
      btn.className = 'recent-row';
      btn.innerHTML = `
        <span class="recent-main">
          <span class="doc-kind-dot" data-kind="${item.kind === 'pdf' ? 'text' : item.kind}"></span>
          <span class="recent-name"></span>
        </span>
        <span class="recent-sub">${kindLabel(item.kind)}</span>
        <span class="recent-sub tabular">${formatBytes(item.size)}</span>
        <span class="recent-sub tabular">${formatTimestamp(item.modifiedAt)}</span>
        <span class="recent-sub">打开</span>
      `;
      btn.querySelector('.recent-name').textContent = item.name;
      btn.addEventListener('click', () => {
        if (state.doc && state.doc.name === item.name) {
          setView('editor');
          return;
        }
        toast('浏览器出于安全限制无法静默重读本地磁盘文件，请重新选择该文件');
        els.hiddenFileInput.click();
      });
      els.recentList.appendChild(btn);
    });
  }

  function saveCurrentDocument(downloadCopy) {
    if (!state.doc) return;
    state.doc.dirty = false;
    state.doc.lastSavedAt = Date.now();
    updateDocumentChrome();

    let exportText = '';
    if (state.doc.kind === 'text') {
      exportText = els.wordPaper.innerText || '';
    } else if (state.doc.kind === 'spreadsheet') {
      const lines = [];
      for (let r = 0; r < state.sheet.rows; r++) {
        const vals = [];
        let any = false;
        for (let c = 0; c < state.sheet.cols; c++) {
          const v = state.sheet.cells[colLetter(c) + (r + 1)] || '';
          if (v) any = true;
          vals.push(v);
        }
        if (any) lines.push(vals.join(','));
      }
      exportText = lines.join('\n');
    } else if (state.doc.kind === 'presentation') {
      exportText = state.slides.map((s, i) => `# 第 ${i + 1} 页 ${s.title}\n${s.body}`).join('\n\n');
    }

    const byteSize = new Blob([exportText]).size;
    const entry = {
      name: state.doc.name,
      kind: state.doc.kind,
      size: byteSize,
      modifiedAt: state.doc.lastSavedAt
    };
    state.recentFiles = [entry, ...state.recentFiles.filter((r) => r.name !== state.doc.name)].slice(0, 20);
    persist();
    renderRecentFiles();

    if (downloadCopy) {
      const ext = state.doc.kind === 'spreadsheet' ? '.csv' : '.txt';
      const blob = new Blob([exportText], { type: 'text/plain;charset=utf-8' });
      const url = URL.createObjectURL(blob);
      const a = document.createElement('a');
      a.href = url;
      a.download = state.doc.name.replace(/\.[^.]+$/, '') + ext;
      a.click();
      URL.revokeObjectURL(url);
      toast(`已导出文本副本：${a.download}`);
    } else {
      Physics.animateJellyPop(els.tbSaveBtn, 1.07, 0.92, Physics.SPRING_POP);
      toast(`已保存状态：${state.doc.name}`);
    }
  }

  /* ------------------------------------------------------------------------
     Editor Stages: Word / Spreadsheet / Presentation + Classic-Office Ribbon
     ------------------------------------------------------------------------ */
  function switchEditorStage(kind) {
    els.wordStage.hidden = kind !== 'text';
    els.sheetStage.hidden = kind !== 'spreadsheet';
    els.slideStage.hidden = kind !== 'presentation';
    if (writingFx) {
      writingFx.hideFloatingBar();
      writingFx.caretEl.dataset.visible = 'false';
      if (els.blockPlusHandle) els.blockPlusHandle.dataset.visible = 'false';
    }
    if (kind === 'spreadsheet') {
      requestAnimationFrame(() => syncSheetSelectionFrame(true));
    }
  }

  function colLetter(index) {
    return String.fromCharCode(65 + index);
  }

  function evaluateCell(raw) {
    if (!raw || !raw.startsWith('=')) return raw || '';
    const expr = raw.slice(1).trim().toUpperCase();
    const sumMatch = expr.match(/^SUM\(([A-J])(\d+):([A-J])(\d+)\)$/);
    if (sumMatch) {
      const c1 = sumMatch[1].charCodeAt(0) - 65;
      const r1 = parseInt(sumMatch[2], 10);
      const c2 = sumMatch[3].charCodeAt(0) - 65;
      const r2 = parseInt(sumMatch[4], 10);
      let total = 0;
      for (let r = Math.min(r1, r2); r <= Math.max(r1, r2); r++) {
        for (let c = Math.min(c1, c2); c <= Math.max(c1, c2); c++) {
          const val = parseFloat(evaluateCell(state.sheet.cells[colLetter(c) + r] || ''));
          if (!Number.isNaN(val)) total += val;
        }
      }
      return String(Math.round(total * 10000) / 10000);
    }
    return raw;
  }

  // Smooth gliding selection box springs for Spreadsheet (position + size)
  const sheetFrameState = {
    x: 0,
    y: 0,
    w: 108,
    h: 28,
    initialized: false,
    posSpring: null,
    sizeSpring: null
  };

  const SHEET_SPRING_IDLE = Object.freeze({ stiffness: 2600, damping: 94, mass: 1 });
  const SHEET_SPRING_DRAG = Object.freeze({ stiffness: 3600, damping: 116, mass: 1 });

  function ensureSheetSprings() {
    if (sheetFrameState.posSpring) return;
    const apply = () => {
      els.sheetSelFrame.style.transform = `translate3d(${sheetFrameState.x.toFixed(2)}px, ${sheetFrameState.y.toFixed(2)}px, 0)`;
      els.sheetSelFrame.style.width = `${Math.max(10, sheetFrameState.w).toFixed(2)}px`;
      els.sheetSelFrame.style.height = `${Math.max(10, sheetFrameState.h).toFixed(2)}px`;
    };
    sheetFrameState.posSpring = new Physics.Spring2D(
      SHEET_SPRING_IDLE,
      0,
      0,
      (x, y) => {
        sheetFrameState.x = x;
        sheetFrameState.y = y;
        apply();
      },
      null,
      0.35
    );
    sheetFrameState.sizeSpring = new Physics.Spring2D(
      SHEET_SPRING_IDLE,
      108,
      28,
      (w, h) => {
        sheetFrameState.w = w;
        sheetFrameState.h = h;
        apply();
      },
      null,
      0.35
    );
  }

  function sheetSelectionBounds() {
    const r1 = Math.min(state.sheet.anchorRow, state.sheet.focusRow);
    const r2 = Math.max(state.sheet.anchorRow, state.sheet.focusRow);
    const c1 = Math.min(state.sheet.anchorCol, state.sheet.focusCol);
    const c2 = Math.max(state.sheet.anchorCol, state.sheet.focusCol);
    return { r1, r2, c1, c2 };
  }

  function syncSheetSelectionFrame(immediate) {
    if (!els.sheetSelFrame || els.sheetStage.hidden) return;
    ensureSheetSprings();
    const { r1, r2, c1, c2 } = sheetSelectionBounds();
    const tl = els.sheetTable.querySelector(`td[data-row="${r1}"][data-col="${c1}"]`);
    const br = els.sheetTable.querySelector(`td[data-row="${r2}"][data-col="${c2}"]`);
    if (!tl || !br) {
      els.sheetSelFrame.dataset.visible = 'false';
      return;
    }

    const scrollRect = els.sheetScroll.getBoundingClientRect();
    const tlRect = tl.getBoundingClientRect();
    const brRect = br.getBoundingClientRect();
    const tx = tlRect.left - scrollRect.left + els.sheetScroll.scrollLeft;
    const ty = tlRect.top - scrollRect.top + els.sheetScroll.scrollTop;
    const tw = brRect.right - tlRect.left;
    const th = brRect.bottom - tlRect.top;

    els.sheetSelFrame.dataset.visible = 'true';
    const activeCfg = state.sheet.dragging ? SHEET_SPRING_DRAG : SHEET_SPRING_IDLE;
    sheetFrameState.posSpring.setConfig(activeCfg);
    sheetFrameState.sizeSpring.setConfig(activeCfg);
    if (immediate || !sheetFrameState.initialized) {
      sheetFrameState.initialized = true;
      sheetFrameState.posSpring.setImmediate(tx, ty);
      sheetFrameState.sizeSpring.setImmediate(tw, th);
    } else {
      sheetFrameState.posSpring.to(tx, ty);
      sheetFrameState.sizeSpring.to(tw, th);
    }
  }

  function paintSheetRangeClasses() {
    const { r1, r2, c1, c2 } = sheetSelectionBounds();
    const multi = r1 !== r2 || c1 !== c2;
    els.sheetTable.querySelectorAll('td.sheet-cell').forEach((td) => {
      const r = parseInt(td.dataset.row, 10);
      const c = parseInt(td.dataset.col, 10);
      const isSelected = r === state.sheet.selectedRow && c === state.sheet.selectedCol;
      const inRange = multi && r >= r1 && r <= r2 && c >= c1 && c <= c2;
      if (isSelected) td.dataset.selected = 'true';
      else delete td.dataset.selected;
      if (inRange) td.dataset.inRange = 'true';
      else delete td.dataset.inRange;
    });
  }

  function selectSheetRange(anchorR, anchorC, focusR, focusC, immediate) {
    state.sheet.anchorRow = Math.max(0, Math.min(state.sheet.rows - 1, anchorR));
    state.sheet.anchorCol = Math.max(0, Math.min(state.sheet.cols - 1, anchorC));
    state.sheet.focusRow = Math.max(0, Math.min(state.sheet.rows - 1, focusR));
    state.sheet.focusCol = Math.max(0, Math.min(state.sheet.cols - 1, focusC));
    state.sheet.selectedRow = state.sheet.anchorRow;
    state.sheet.selectedCol = state.sheet.anchorCol;
    paintSheetRangeClasses();
    syncSheetSelectionFrame(immediate);
    syncFormulaBar();
    updateLiveMetrics();
  }

  function renderSheetGrid() {
    const tbl = els.sheetTable;
    tbl.innerHTML = '';

    const thead = document.createElement('thead');
    const headRow = document.createElement('tr');
    const corner = document.createElement('th');
    corner.className = 'row-head';
    headRow.appendChild(corner);
    for (let c = 0; c < state.sheet.cols; c++) {
      const th = document.createElement('th');
      th.textContent = colLetter(c);
      headRow.appendChild(th);
    }
    thead.appendChild(headRow);
    tbl.appendChild(thead);

    const tbody = document.createElement('tbody');
    for (let r = 0; r < state.sheet.rows; r++) {
      const tr = document.createElement('tr');
      const rHead = document.createElement('th');
      rHead.className = 'row-head tabular';
      rHead.textContent = String(r + 1);
      tr.appendChild(rHead);

      for (let c = 0; c < state.sheet.cols; c++) {
        const ref = colLetter(c) + (r + 1);
        const td = document.createElement('td');
        td.className = 'sheet-cell tabular';
        td.contentEditable = 'true';
        td.dataset.ref = ref;
        td.dataset.row = String(r);
        td.dataset.col = String(c);
        td.textContent = evaluateCell(state.sheet.cells[ref] || '');

        td.addEventListener('mousedown', (e) => {
          if (e.button !== 0) return;
          state.sheet.dragging = true;
          if (e.shiftKey) {
            selectSheetRange(state.sheet.anchorRow, state.sheet.anchorCol, r, c, false);
          } else {
            selectSheetRange(r, c, r, c, false);
          }
        });
        td.addEventListener('mouseenter', () => {
          if (!state.sheet.dragging) return;
          selectSheetRange(state.sheet.anchorRow, state.sheet.anchorCol, r, c, false);
        });
        td.addEventListener('focus', () => {
          if (!state.sheet.dragging) {
            selectSheetRange(r, c, r, c, false);
          }
        });
        td.addEventListener('keydown', (e) => {
          let nr = r;
          let nc = c;
          if (e.key === 'Enter') {
            e.preventDefault();
            nr = Math.min(state.sheet.rows - 1, r + 1);
          } else if (e.key === 'Tab') {
            e.preventDefault();
            nc = e.shiftKey ? Math.max(0, c - 1) : Math.min(state.sheet.cols - 1, c + 1);
          } else if (e.key === 'ArrowDown') {
            e.preventDefault();
            nr = Math.min(state.sheet.rows - 1, r + 1);
          } else if (e.key === 'ArrowUp') {
            e.preventDefault();
            nr = Math.max(0, r - 1);
          } else if (e.key === 'ArrowRight' && td.textContent.length === 0) {
            e.preventDefault();
            nc = Math.min(state.sheet.cols - 1, c + 1);
          } else if (e.key === 'ArrowLeft' && td.textContent.length === 0) {
            e.preventDefault();
            nc = Math.max(0, c - 1);
          } else {
            return;
          }
          const nextCell = els.sheetTable.querySelector(`td[data-row="${nr}"][data-col="${nc}"]`);
          if (nextCell) {
            nextCell.focus();
            selectSheetRange(nr, nc, nr, nc, false);
          }
        });
        td.addEventListener('input', () => {
          state.sheet.cells[ref] = td.textContent;
          els.formulaInput.value = td.textContent;
          markDirty();
        });
        td.addEventListener('blur', () => {
          const raw = state.sheet.cells[ref] || '';
          if (raw.startsWith('=')) td.textContent = evaluateCell(raw);
        });
        tr.appendChild(td);
      }
      tbody.appendChild(tr);
    }
    tbl.appendChild(tbody);
    sheetFrameState.initialized = false;
    paintSheetRangeClasses();
    syncFormulaBar();
    requestAnimationFrame(() => syncSheetSelectionFrame(true));
  }

  function syncFormulaBar() {
    const { r1, r2, c1, c2 } = sheetSelectionBounds();
    const startRef = colLetter(c1) + (r1 + 1);
    const endRef = colLetter(c2) + (r2 + 1);
    els.cellRefBox.textContent = startRef === endRef ? startRef : `${startRef}:${endRef}`;
    const activeRef = colLetter(state.sheet.selectedCol) + (state.sheet.selectedRow + 1);
    els.formulaInput.value = state.sheet.cells[activeRef] || '';
  }

  function renderSlides(direction) {
    if (state.slides.length === 0) state.slides = [{ title: '', body: '' }];
    state.activeSlideIndex = Math.min(state.activeSlideIndex, state.slides.length - 1);

    els.slideThumbs.innerHTML = '';
    state.slides.forEach((slide, idx) => {
      const btn = document.createElement('button');
      btn.type = 'button';
      btn.className = 'slide-thumb';
      btn.dataset.active = idx === state.activeSlideIndex ? 'true' : 'false';
      btn.innerHTML = `
        <span class="tabular" style="font-size:11px;min-width:14px;">${idx + 1}</span>
        <span class="slide-thumb-card">
          <div style="font-weight:600;margin-bottom:3px;"></div>
          <div style="opacity:0.75;"></div>
        </span>
      `;
      const divs = btn.querySelectorAll('.slide-thumb-card div');
      divs[0].textContent = slide.title || '空白页';
      divs[1].textContent = (slide.body || '').slice(0, 36);
      btn.addEventListener('click', () => {
        if (idx === state.activeSlideIndex) return;
        const dir = idx > state.activeSlideIndex ? 'next' : 'prev';
        state.activeSlideIndex = idx;
        renderSlides(dir);
      });
      els.slideThumbs.appendChild(btn);
    });

    const addBtn = document.createElement('button');
    addBtn.type = 'button';
    addBtn.className = 'btn btn-secondary btn-sm';
    addBtn.style.width = '100%';
    addBtn.textContent = '+ 新建幻灯片';
    Physics.attachJellyPress(addBtn, 0.8);
    addBtn.addEventListener('click', () => {
      state.slides.push({ title: '', body: '' });
      state.activeSlideIndex = state.slides.length - 1;
      markDirty();
      renderSlides('next');
    });
    els.slideThumbs.appendChild(addBtn);

    const active = state.slides[state.activeSlideIndex];
    els.slideTitleEdit.textContent = active.title;
    els.slideBodyEdit.textContent = active.body;

    if (direction && !Physics.isReducedMotion()) {
      delete els.slideBoard.dataset.slideDir;
      void els.slideBoard.offsetWidth;
      els.slideBoard.dataset.slideDir = direction;
    }
    updateLiveMetrics();
  }

  function updateLiveMetrics() {
    if (!state.doc) return;
    if (state.doc.kind === 'text') {
      const rawText = els.wordPaper.innerText || '';
      const chars = rawText.replace(/\s+/g, '').length;
      const paragraphs = rawText
        .split(/\r?\n/)
        .map((s) => s.trim())
        .filter(Boolean).length;
      const sel = window.getSelection();
      let selChars = 0;
      if (sel && sel.rangeCount > 0 && !sel.isCollapsed && els.wordPaper.contains(sel.getRangeAt(0).commonAncestorContainer)) {
        selChars = String(sel).replace(/\s+/g, '').length;
      }
      if (selChars > 0) {
        els.editorLiveMetrics.textContent = `已选 ${selChars} / 总计 ${chars} 字 · ${paragraphs} 段`;
      } else if (chars > 0) {
        const mins = Math.max(1, Math.ceil(chars / 350));
        els.editorLiveMetrics.textContent = `${chars} 字 · ${paragraphs} 段 · 约 ${mins} 分钟阅读`;
      } else {
        els.editorLiveMetrics.textContent = '0 字 · 0 段';
      }
    } else if (state.doc.kind === 'spreadsheet') {
      const { r1, r2, c1, c2 } = sheetSelectionBounds();
      const countCells = (r2 - r1 + 1) * (c2 - c1 + 1);
      if (countCells > 1) {
        const nums = [];
        for (let r = r1; r <= r2; r++) {
          for (let c = c1; c <= c2; c++) {
            const raw = evaluateCell(state.sheet.cells[colLetter(c) + (r + 1)] || '').trim();
            if (raw !== '' && !Number.isNaN(Number(raw))) nums.push(Number(raw));
          }
        }
        if (nums.length > 0) {
          const sum = Math.round(nums.reduce((a, b) => a + b, 0) * 10000) / 10000;
          const avg = Math.round((sum / nums.length) * 100) / 100;
          els.editorLiveMetrics.textContent = `已选 ${countCells} 格 · 数值 ${nums.length} · 求和 ${sum} · 均值 ${avg}`;
        } else {
          els.editorLiveMetrics.textContent = `已选 ${countCells} 格（${els.cellRefBox.textContent}）`;
        }
      } else {
        const ref = colLetter(state.sheet.selectedCol) + (state.sheet.selectedRow + 1);
        const nonEmpty = Object.values(state.sheet.cells).filter((v) => String(v).trim() !== '').length;
        els.editorLiveMetrics.textContent = `当前 ${ref} · 已填 ${nonEmpty} 格`;
      }
    } else if (state.doc.kind === 'presentation') {
      els.editorLiveMetrics.textContent = `第 ${state.activeSlideIndex + 1} / ${state.slides.length} 页`;
    }
  }

  function applyEditorStylePack(packId) {
    if (state.doc) state.doc.stylePackId = packId;
    const pack = Catalog.STYLE_PACKS.find((p) => p.id === packId);
    const root = els.editorView;
    if (!pack) {
      root.style.removeProperty('--doc-style-primary');
      root.style.removeProperty('--doc-style-accent');
      root.style.removeProperty('--doc-style-border');
      root.style.removeProperty('--doc-style-header-bg');
      root.style.removeProperty('--doc-style-header-fg');
      els.wordPaper.style.fontFamily = '';
      return;
    }
    const pal = Catalog.paletteFor(pack.palette.hue, pack.palette.chroma);
    root.style.setProperty('--doc-style-primary', pal.primary);
    root.style.setProperty('--doc-style-accent', pal.accent);
    root.style.setProperty('--doc-style-border', pal.border);
    if (pack.table.header === 'solid') {
      root.style.setProperty('--doc-style-header-bg', pal.primary);
      root.style.setProperty('--doc-style-header-fg', '#FFFFFF');
    } else if (pack.table.header === 'tint') {
      root.style.setProperty('--doc-style-header-bg', pal.tintStrong);
      root.style.setProperty('--doc-style-header-fg', pal.primary);
    } else {
      root.style.setProperty('--doc-style-header-bg', 'transparent');
      root.style.setProperty('--doc-style-header-fg', pal.primary);
    }
    els.wordPaper.style.fontFamily = `"${pack.fonts.body}", var(--font-sans)`;
    toast(`已套用「${pack.name}」排版风格（主色 ${pal.primary}）`);
  }

  function renderRibbon(animateTools) {
    const tab = state.ribbonTab;
    const kind = state.doc ? state.doc.kind : 'text';
    els.ribbonTabs.querySelectorAll('.ribbon-tab').forEach((btn) => {
      btn.dataset.active = btn.dataset.tab === tab ? 'true' : 'false';
    });
    requestAnimationFrame(() => syncRibbonUnderline(!animateTools));

    const groups = [];
    if (tab === 'home') {
      if (kind === 'text') {
        groups.push([
          { label: 'B', title: '加粗（Ctrl+B）', bold: true, run: () => document.execCommand('bold') },
          { label: 'I', title: '斜体（Ctrl+I）', italic: true, run: () => document.execCommand('italic') },
          { label: 'U', title: '下划线（Ctrl+U）', underline: true, run: () => document.execCommand('underline') }
        ]);
        groups.push([
          { label: '标题 1', title: '一级标题', run: () => document.execCommand('formatBlock', false, 'h1') },
          { label: '标题 2', title: '二级标题', run: () => document.execCommand('formatBlock', false, 'h2') },
          { label: '正文', title: '恢复正文段落', run: () => document.execCommand('formatBlock', false, 'p') }
        ]);
        groups.push([
          { label: '左对齐', run: () => document.execCommand('justifyLeft') },
          { label: '居中', run: () => document.execCommand('justifyCenter') },
          { label: '右对齐', run: () => document.execCommand('justifyRight') }
        ]);
        groups.push([
          { label: '项目列表', run: () => document.execCommand('insertUnorderedList') },
          { label: '编号列表', run: () => document.execCommand('insertOrderedList') },
          { label: '清除格式', run: () => document.execCommand('removeFormat') }
        ]);
      } else if (kind === 'spreadsheet') {
        groups.push([
          {
            label: '清空当前格',
            run: () => {
              const ref = colLetter(state.sheet.selectedCol) + (state.sheet.selectedRow + 1);
              delete state.sheet.cells[ref];
              renderSheetGrid();
              markDirty();
            }
          },
          {
            label: '插入 SUM 模板',
            run: () => {
              const ref = colLetter(state.sheet.selectedCol) + (state.sheet.selectedRow + 1);
              els.formulaInput.value = '=SUM(A1:A5)';
              els.formulaInput.focus();
              toast(`已在 ${ref} 公式栏预填求和公式，按 Enter 确认`);
            }
          }
        ]);
        groups.push([
          {
            label: '增加 5 行',
            run: () => {
              state.sheet.rows += 5;
              renderSheetGrid();
              toast(`工作表已扩展至 ${state.sheet.rows} 行`);
            }
          }
        ]);
      } else {
        groups.push([
          {
            label: '+ 新建空白页',
            run: () => {
              state.slides.push({ title: '', body: '' });
              state.activeSlideIndex = state.slides.length - 1;
              markDirty();
              renderSlides();
            }
          },
          {
            label: '删除当前页',
            run: () => {
              if (state.slides.length <= 1) {
                state.slides[0] = { title: '', body: '' };
              } else {
                state.slides.splice(state.activeSlideIndex, 1);
                state.activeSlideIndex = Math.max(0, state.activeSlideIndex - 1);
              }
              markDirty();
              renderSlides();
            }
          }
        ]);
      }
    } else if (tab === 'insert') {
      groups.push([
        {
          label: '插入空白 3×3 表格',
          run: () => {
            if (kind !== 'text') {
              toast('此操作适用于文字文档');
              return;
            }
            els.wordPaper.focus();
            document.execCommand(
              'insertHTML',
              false,
              '<table><thead><tr><th></th><th></th><th></th></tr></thead><tbody><tr><td></td><td></td><td></td></tr><tr><td></td><td></td><td></td></tr></tbody></table><p><br></p>'
            );
            markDirty();
            toast('已插入空白 3×3 表格');
          }
        },
        {
          label: '插入分隔线',
          run: () => {
            if (kind !== 'text') return;
            els.wordPaper.focus();
            document.execCommand('insertHorizontalRule');
            markDirty();
          }
        }
      ]);
    } else if (tab === 'layout') {
      groups.push([
        { label: '打开排版风格档案', run: () => openSettings('styles') },
        {
          label: '恢复默认排版',
          run: () => {
            els.editorStyleSelect.value = '';
            applyEditorStylePack('');
          }
        }
      ]);
    } else if (tab === 'review') {
      groups.push([
        { label: '打开 AI 助手审阅', run: () => openAssistantPanel() },
        {
          label: '统计当前文档',
          run: () => {
            openAssistantPanel();
            submitAssistantInput('/状态');
          }
        }
      ]);
    } else if (tab === 'view') {
      groups.push([
        { label: state.railCollapsed ? '展开左侧轨' : '收起左侧轨', run: () => toggleLeftRail() },
        { label: state.aiMode === 'docked' ? 'AI 切为悬浮球' : 'AI 停靠右侧栏', run: () => toggleAiDockMode() },
        {
          label: state.theme === 'dark' ? '切回浅色外观' : '切换深色外观',
          run: () => {
            state.theme = state.theme === 'dark' ? 'light' : 'dark';
            applyTheme();
          }
        }
      ]);
    }

    els.ribbonBar.dataset.anim = 'false';
    els.ribbonBar.innerHTML = '';
    groups.forEach((group) => {
      const wrap = document.createElement('div');
      wrap.className = 'ribbon-group';
      group.forEach((item) => {
        const b = document.createElement('button');
        b.type = 'button';
        b.className = 'rb-btn';
        b.textContent = item.label;
        if (item.title) b.title = item.title;
        if (item.bold) b.style.fontWeight = '700';
        if (item.italic) b.style.fontStyle = 'italic';
        if (item.underline) b.style.textDecoration = 'underline';
        b.addEventListener('mousedown', (e) => {
          if (kind === 'text') e.preventDefault();
        });
        b.addEventListener('click', () => {
          Physics.animateJellyPop(b, 1.08, 0.9, Physics.SPRING_POP);
          item.run();
          if (kind === 'text') markDirty();
        });
        wrap.appendChild(b);
      });
      els.ribbonBar.appendChild(wrap);
    });
    if (animateTools && !Physics.isReducedMotion()) {
      void els.ribbonBar.offsetWidth;
      els.ribbonBar.dataset.anim = 'true';
    }
  }

  /* ------------------------------------------------------------------------
     Dual-Mode AI Assistant: Floating Glass Orb (1200/80 Drag + Jelly Stretch)
     <-> Docked Right Copilot Sidebar
     ------------------------------------------------------------------------ */
  const ORB_SIZE = 70;
  const orbState = {
    x: 0,
    y: 0,
    initialized: false,
    dragging: false,
    moved: false,
    startPx: 0,
    startPy: 0,
    startX: 0,
    startY: 0,
    spring: null,
    t: 2.0,
    energy: 0
  };

  function getOrbBounds() {
    const rect = els.workspaceStage.getBoundingClientRect();
    const pad = 10;
    return {
      minX: pad,
      minY: pad,
      maxX: Math.max(pad, rect.width - ORB_SIZE - pad),
      maxY: Math.max(pad, rect.height - ORB_SIZE - pad - 30),
      width: rect.width,
      height: rect.height
    };
  }

  function placeFloatCardAroundOrb() {
    const bounds = getOrbBounds();
    const cardW = Math.min(400, bounds.width - 28);
    const cardH = Math.min(560, bounds.height - 36);
    const orbCenterX = orbState.x + ORB_SIZE / 2;
    const orbCenterY = orbState.y + ORB_SIZE / 2;
    const dockRight = orbCenterX > bounds.width * 0.45;
    const openUp = orbCenterY > bounds.height * 0.45;

    let left = dockRight ? orbState.x - cardW - 8 : orbState.x + ORB_SIZE + 8;
    left = Math.max(14, Math.min(left, bounds.width - cardW - 14));

    let top = openUp ? orbState.y + ORB_SIZE - cardH : orbState.y;
    top = Math.max(14, Math.min(top, bounds.height - cardH - 14));

    els.assistantFloatCard.style.width = cardW + 'px';
    els.assistantFloatCard.style.height = cardH + 'px';
    els.assistantFloatCard.style.left = Math.round(left) + 'px';
    els.assistantFloatCard.style.top = Math.round(top) + 'px';
    els.assistantFloatCard.style.transformOrigin = `${dockRight ? 'right' : 'left'} ${openUp ? 'bottom' : 'top'}`;
  }

  function updateOrbBounds(immediate) {
    const bounds = getOrbBounds();
    if (!orbState.initialized) {
      orbState.x = bounds.maxX - 6;
      orbState.y = bounds.maxY - 6;
      orbState.initialized = true;
    }
    const cx = Math.max(bounds.minX, Math.min(orbState.x, bounds.maxX));
    const cy = Math.max(bounds.minY, Math.min(orbState.y, bounds.maxY));
    if (immediate) {
      orbState.spring.setImmediate(cx, cy);
    } else {
      orbState.spring.to(cx, cy);
    }
    if (state.aiFloatExpanded) placeFloatCardAroundOrb();
  }

  function initOrbPhysics() {
    orbState.spring = new Physics.Spring2D(
      Physics.SPRING_DRAG,
      0,
      0,
      (x, y) => {
        orbState.x = x;
        orbState.y = y;
        els.assistantOrbAnchor.style.transform = `translate3d(${x.toFixed(2)}px, ${y.toFixed(2)}px, 0)`;
        if (state.aiFloatExpanded) placeFloatCardAroundOrb();
      },
      () => {
        if (!orbState.dragging) {
          els.glassOrbBtn.style.transform = '';
        }
      },
      0.35
    );

    const btn = els.glassOrbBtn;
    let lastMoveX = 0;
    let lastMoveY = 0;
    let lastMoveT = 0;

    btn.addEventListener('pointerdown', (e) => {
      if (e.button !== 0) return;
      btn.setPointerCapture(e.pointerId);
      orbState.dragging = true;
      orbState.moved = false;
      orbState.startPx = e.clientX;
      orbState.startPy = e.clientY;
      lastMoveX = e.clientX;
      lastMoveY = e.clientY;
      lastMoveT = performance.now();
      orbState.startX = orbState.x;
      orbState.startY = orbState.y;
      orbState.spring.stop();
      if (!Physics.isReducedMotion()) {
        btn.style.transition = 'transform 70ms ease';
        btn.style.transform = 'scale(1.05, 0.94)';
      }
    });

    btn.addEventListener('pointermove', (e) => {
      if (!orbState.dragging) return;
      const dx = e.clientX - orbState.startPx;
      const dy = e.clientY - orbState.startPy;
      if (Math.hypot(dx, dy) > 4) {
        orbState.moved = true;
        btn.style.transition = '';
      }
      if (!orbState.moved) return;

      // 1:1 zero-lag tracking locked directly to pointer while dragging
      orbState.spring.setImmediate(orbState.startX + dx, orbState.startY + dy);

      if (!Physics.isReducedMotion()) {
        const now = performance.now();
        const dt = Math.max(0.004, (now - lastMoveT) / 1000);
        const vx = (e.clientX - lastMoveX) / dt;
        const vy = (e.clientY - lastMoveY) / dt;
        lastMoveX = e.clientX;
        lastMoveY = e.clientY;
        lastMoveT = now;
        const speedBias = Math.max(-0.07, Math.min(0.07, (Math.abs(vx) - Math.abs(vy)) * 0.000045));
        btn.style.transform = `scale(${(1 + speedBias).toFixed(4)}, ${(1 - speedBias).toFixed(4)})`;
      }
    });

    const finishDrag = (e) => {
      if (!orbState.dragging) return;
      orbState.dragging = false;
      btn.style.transition = '';
      try {
        btn.releasePointerCapture(e.pointerId);
      } catch (_) {}

      if (!orbState.moved) {
        Physics.animateJellyPop(btn, 0.87, 1.13, Physics.SPRING_BOUNCE);
        state.aiFloatExpanded = !state.aiFloatExpanded;
        syncAssistantMount();
        if (state.aiFloatExpanded) {
          placeFloatCardAroundOrb();
          window.setTimeout(() => els.composerInput.focus(), 55);
        }
      } else {
        // Release: clamp back inside workspace with exact 1200/80 overdamped spring
        const bounds = getOrbBounds();
        const tx = Math.max(bounds.minX, Math.min(orbState.x, bounds.maxX));
        const ty = Math.max(bounds.minY, Math.min(orbState.y, bounds.maxY));
        orbState.spring.to(tx, ty);
        Physics.animateJellyPop(btn, 1.04, 0.96, Physics.SPRING_JELLY);
      }
    };

    btn.addEventListener('pointerup', finishDrag);
    btn.addEventListener('pointercancel', finishDrag);

    // 60fps canvas animation loop for glass orb petals, breathing glow & dual energy arcs
    let lastTick = performance.now();
    function renderOrbLoop(now) {
      const dt = Math.min((now - lastTick) / 1000, 0.05);
      lastTick = now;
      if (!els.assistantFloatLayer.hidden) {
        const isActive = state.aiWorking || state.aiThinking || state.specThinkingDemo;
        const isThinking = state.aiThinking || state.specThinkingDemo;
        const targetEnergy = isActive ? 1.0 : 0.0;
        orbState.energy += (targetEnergy - orbState.energy) * Math.min(1, dt * 6.5);
        if (!Physics.isReducedMotion()) orbState.t += dt;
        Physics.paintGlassOrb(els.orbCanvas, orbState.t, orbState.energy, state.theme === 'dark', isThinking);
      }
      requestAnimationFrame(renderOrbLoop);
    }
    requestAnimationFrame(renderOrbLoop);
  }

  function syncAssistantMount() {
    const showDocked = state.aiVisible && state.aiMode === 'docked';
    const showFloatLayer = state.aiVisible && state.aiMode === 'floating';
    const showFloatCard = showFloatLayer && state.aiFloatExpanded;

    // Move live assistant panel BEFORE animating container open so panel content is ready
    if (showDocked && els.assistantPanel.parentElement !== els.copilotDock) {
      els.copilotDock.appendChild(els.assistantPanel);
    } else if (showFloatCard && els.assistantPanel.parentElement !== els.assistantFloatCard) {
      els.assistantFloatCard.appendChild(els.assistantPanel);
    }

    els.assistantFloatLayer.hidden = !showFloatLayer;
    Physics.setAnimatedVisible(els.copilotDock, showDocked, 220);
    Physics.setAnimatedVisible(els.assistantFloatCard, showFloatCard, 190);

    if (!showDocked && !showFloatCard) {
      window.setTimeout(() => {
        if (els.copilotDock.hidden && els.assistantFloatCard.hidden && els.assistantPanel.parentElement !== els.assistantPanelMount) {
          els.assistantPanelMount.appendChild(els.assistantPanel);
        }
      }, 230);
    }

    els.aiToggleBtn.dataset.active = state.aiVisible ? 'true' : 'false';
    els.aiDockSwitchBtn.title =
      state.aiMode === 'docked' ? '浮出为可拖拽悬浮球' : '停靠到右侧栏（不遮挡文档）';

    if (showFloatLayer) updateOrbBounds(!orbState.initialized);
    if (showFloatCard) placeFloatCardAroundOrb();
  }

  function openAssistantPanel() {
    state.aiVisible = true;
    if (state.aiMode === 'floating') state.aiFloatExpanded = true;
    syncAssistantMount();
    window.setTimeout(() => els.composerInput.focus(), 90);
  }

  function toggleAiDockMode() {
    state.aiVisible = true;
    state.aiMode = state.aiMode === 'docked' ? 'floating' : 'docked';
    state.aiFloatExpanded = true;
    persist();
    syncAssistantMount();
    if (state.aiMode === 'floating') {
      Physics.animateJellyPop(els.glassOrbBtn, 0.85, 1.15, Physics.SPRING_BOUNCE);
    }
    toast(state.aiMode === 'docked' ? 'AI 助手已停靠至右侧栏' : 'AI 助手已切换为悬浮玻璃球');
  }

  /* ------------------------------------------------------------------------
     AI Assistant Conversations, Thinking State, Stop Morph & Honest Replies
     ------------------------------------------------------------------------ */
  function syncSendButton(animateMorph) {
    const busy = state.aiWorking || state.aiThinking;
    const prevMode = els.sendBtn.dataset.mode || 'send';
    const nextMode = busy ? 'stop' : 'send';
    els.sendBtn.dataset.mode = nextMode;
    els.sendBtn.disabled = !busy && els.composerInput.value.trim().length === 0;
    els.sendBtn.title = busy ? '停止思考 / 生成' : '发送（Enter）';
    if (animateMorph && prevMode !== nextMode) {
      Physics.animateJellyPop(els.sendBtn, 0.84, 1.16, Physics.SPRING_POP);
    }
  }

  function cancelAiActivity(showNotice) {
    const wasBusy = state.aiWorking || state.aiThinking;
    if (state.activeThinkTimer) {
      clearTimeout(state.activeThinkTimer);
      state.activeThinkTimer = 0;
    }
    if (state.activeThinkInterval) {
      clearInterval(state.activeThinkInterval);
      state.activeThinkInterval = 0;
    }
    if (state.activeStream) {
      state.activeStream.cancel();
      state.activeStream = null;
    }
    if (state.activeThinkRow && state.aiThinking) {
      const box = state.activeThinkRow.querySelector('.thinking-box');
      if (box) {
        box.innerHTML = '<span class="setting-desc">已中止本次回复。</span>';
      }
      state.activeThinkRow = null;
    }
    state.aiThinking = false;
    state.aiWorking = false;
    syncSendButton(wasBusy);
    if (showNotice && wasBusy) toast('已停止当前回复');
  }

  function currentConversation() {
    return state.conversations.find((c) => c.id === state.currentConvId) || null;
  }

  function startNewConversation() {
    cancelAiActivity(false);
    state.currentConvId = 'conv_' + Date.now();
    state.aiHistoryView = false;
    renderAssistantStream();
  }

  function ensureConversationRecord(firstTitle) {
    let conv = currentConversation();
    if (!conv) {
      conv = {
        id: state.currentConvId || 'conv_' + Date.now(),
        title: (firstTitle || '新对话').slice(0, 28),
        document: state.doc ? state.doc.name : '首页工作台',
        updatedAt: Date.now(),
        messages: []
      };
      state.currentConvId = conv.id;
      state.conversations.unshift(conv);
    }
    conv.updatedAt = Date.now();
    return conv;
  }

  function updateQuickBarForDoc() {
    const kind = state.doc ? state.doc.kind : 'none';
    let context = '键入 / 查看命令，或直接输入需求';
    let chips = [
      { label: '查看命令', cmd: '/命令' },
      { label: '文档状态', cmd: '/状态' }
    ];

    if (kind === 'text') {
      context = '文档助手 · 改写、校对、起草与排版风格';
      chips = [
        { label: '查看状态', cmd: '/状态' },
        { label: '读取全文', cmd: '/全文' },
        { label: '读取选区', cmd: '/选中' },
        { label: '体验思考与流式', cmd: '__demo_stream__' }
      ];
    } else if (kind === 'spreadsheet') {
      context = '表格助手 · 公式、排序筛选、图表、美化';
      chips = [
        { label: '表格统计', cmd: '/状态' },
        { label: '命令列表', cmd: '/命令' },
        { label: '体验思考与流式', cmd: '__demo_stream__' }
      ];
    } else if (kind === 'presentation') {
      context = '演示助手 · 加一页、改标题与正文';
      chips = [
        { label: '幻灯片统计', cmd: '/状态' },
        { label: '命令列表', cmd: '/命令' },
        { label: '体验思考与流式', cmd: '__demo_stream__' }
      ];
    }

    els.quickbarContext.textContent = context;
    els.quickChipRow.innerHTML = '';
    chips.forEach((chip) => {
      const btn = document.createElement('button');
      btn.type = 'button';
      btn.className = 'quick-chip';
      btn.textContent = chip.label;
      Physics.attachJellyPress(btn, 0.9);
      btn.addEventListener('click', () => {
        if (chip.cmd === '__demo_stream__') {
          submitAssistantInput('请展示 AI 思考果冻跃动、流式模糊渐入、折叠面板与复制勾选效果');
        } else {
          submitAssistantInput(chip.cmd);
        }
      });
      els.quickChipRow.appendChild(btn);
    });
  }

  function appendMessageExtras(bubble, msg) {
    if (msg.details) {
      const trigger = document.createElement('button');
      trigger.type = 'button';
      trigger.className = 'msg-collapse-trigger';
      trigger.setAttribute('aria-expanded', 'false');
      trigger.innerHTML = `
        <svg class="icon icon-sm msg-collapse-chevron" viewBox="0 0 24 24"><path d="m9 18 6-6-6-6" /></svg>
        <span>查看交互说明</span>
      `;
      const grid = document.createElement('div');
      grid.className = 'collapse-grid';
      grid.dataset.open = 'false';
      const inner = document.createElement('div');
      inner.className = 'collapse-inner';
      const box = document.createElement('div');
      box.className = 'msg-collapse-box pretty-text';
      box.textContent = msg.details;
      inner.appendChild(box);
      grid.appendChild(inner);

      trigger.addEventListener('click', () => {
        const next = grid.dataset.open !== 'true';
        grid.dataset.open = next ? 'true' : 'false';
        trigger.setAttribute('aria-expanded', next ? 'true' : 'false');
      });
      bubble.appendChild(trigger);
      bubble.appendChild(grid);
    }

    const actions = document.createElement('div');
    actions.className = 'msg-actions';

    const copyBtn = document.createElement('button');
    copyBtn.type = 'button';
    copyBtn.className = 'msg-action-btn copy-btn';
    copyBtn.innerHTML = `
      <span class="copy-icon-wrap">
        <span class="copy-icon-default"><svg class="icon icon-sm" viewBox="0 0 24 24"><rect x="9" y="9" width="13" height="13" rx="2" /><path d="M5 15H4a2 2 0 0 1-2-2V4a2 2 0 0 1 2-2h9a2 2 0 0 1 2 2v1" /></svg></span>
        <span class="copy-icon-check"><svg class="icon icon-sm" viewBox="0 0 24 24"><path d="M20 6 9 17l-5-5" /></svg></span>
      </span>
      <span>复制</span>
    `;
    copyBtn.addEventListener('click', () => {
      Physics.triggerCopyFeedback(copyBtn, msg.text);
    });

    const likeBtn = document.createElement('button');
    likeBtn.type = 'button';
    likeBtn.className = 'msg-action-btn';
    likeBtn.dataset.liked = msg.liked ? 'true' : 'false';
    likeBtn.innerHTML = `
      <svg class="icon icon-sm" viewBox="0 0 24 24"><path d="M14 9V5a3 3 0 0 0-3-3l-4 9v11h11.28a2 2 0 0 0 2-1.7l1.38-9a2 2 0 0 0-2-2.3zM7 22H4a2 2 0 0 1-2-2v-7a2 2 0 0 1 2-2h3" /></svg>
      <span>${msg.liked ? '已赞' : '有用'}</span>
    `;
    likeBtn.addEventListener('click', () => {
      msg.liked = !msg.liked;
      likeBtn.dataset.liked = msg.liked ? 'true' : 'false';
      likeBtn.querySelector('span').textContent = msg.liked ? '已赞' : '有用';
      Physics.animateSpringScale(likeBtn.querySelector('svg'), 0.55, 1.0, Physics.SPRING_POP);
      Physics.animateJellyPop(likeBtn, 1.07, 0.92, Physics.SPRING_POP);
      persist();
    });

    actions.appendChild(copyBtn);
    actions.appendChild(likeBtn);
    bubble.appendChild(actions);
  }

  function buildAssistantBubbleNode(msg, animateMode) {
    const row = document.createElement('div');
    row.className = 'msg-row ' + (msg.role === 'user' ? 'user' : 'assistant');
    if (animateMode) row.classList.add('is-new');

    const bubble = document.createElement('div');
    bubble.className = 'msg-bubble';

    if (msg.role === 'user') {
      bubble.textContent = msg.text;
      row.appendChild(bubble);
      return row;
    }

    const head = document.createElement('div');
    head.className = 'msg-head';
    const titleSpan = document.createElement('span');
    titleSpan.className = 'msg-title';
    titleSpan.textContent = msg.title || 'AI 办公助手';
    head.appendChild(titleSpan);
    bubble.appendChild(head);

    if (animateMode === 'think-and-stream') {
      // Phase 1: QQ-bouncy jelly thinking bubble with real elapsed tabular timer (ZERO fake reasoning text)
      const thinkBox = document.createElement('div');
      thinkBox.className = 'thinking-box';
      thinkBox.innerHTML = `
        <div class="thinking-row">
          <div class="jelly-dots" aria-hidden="true">
            <span class="jelly-dot"></span><span class="jelly-dot"></span><span class="jelly-dot"></span>
          </div>
          <span class="thinking-shimmer-text">正在思考 · <span class="tabular">0.0s</span></span>
        </div>
        <div class="thinking-breath-bars" aria-hidden="true">
          <div class="thinking-bar"></div>
          <div class="thinking-bar short"></div>
        </div>
      `;
      bubble.appendChild(thinkBox);
      row.appendChild(bubble);

      const timerLabel = thinkBox.querySelector('.tabular');
      const startedAt = performance.now();
      state.aiThinking = true;
      state.aiWorking = true;
      state.activeThinkRow = row;
      syncSendButton(true);

      const thinkMs = Physics.isReducedMotion() ? 0 : 760;
      if (thinkMs > 0) {
        state.activeThinkInterval = window.setInterval(() => {
          const sec = ((performance.now() - startedAt) / 1000).toFixed(1);
          timerLabel.textContent = sec + 's';
        }, 60);
      }

      state.activeThinkTimer = window.setTimeout(() => {
        if (state.activeThinkInterval) {
          clearInterval(state.activeThinkInterval);
          state.activeThinkInterval = 0;
        }
        state.activeThinkTimer = 0;
        state.activeThinkRow = null;
        state.aiThinking = false;

        // Seamless handoff from Thinking -> 90ms blur-fade / 30ms stagger streaming
        thinkBox.remove();
        const body = document.createElement('div');
        body.className = 'msg-body pretty-text';
        bubble.appendChild(body);
        appendMessageExtras(bubble, msg);

        state.activeStream = Physics.streamBlurText(body, msg.text, () => {
          els.assistantStream.scrollTop = els.assistantStream.scrollHeight;
        });
        state.activeStream.done.then(() => {
          state.aiWorking = false;
          state.activeStream = null;
          syncSendButton(true);
          if (state.aiVisible && state.aiMode === 'floating') {
            Physics.animateJellyPop(els.glassOrbBtn, 1.09, 0.91, Physics.SPRING_POP);
          }
        });
      }, thinkMs);

      return row;
    }

    const body = document.createElement('div');
    body.className = 'msg-body pretty-text';
    body.textContent = msg.text;
    bubble.appendChild(body);
    appendMessageExtras(bubble, msg);

    row.appendChild(bubble);
    return row;
  }

  function renderAssistantStream() {
    els.assistantStream.innerHTML = '';

    if (state.aiHistoryView) {
      renderConversationHistory();
      return;
    }

    const conv = currentConversation();
    if (!conv || conv.messages.length === 0) {
      const welcome = document.createElement('div');
      welcome.className = 'assistant-welcome';
      welcome.innerHTML = `
        <div class="assistant-welcome-title">本地优先 AI 办公助手</div>
        <div class="assistant-welcome-desc pretty-text">
          当前为前端视觉原型：可真实体验 AI 思考态果冻跃动、<code>/状态</code>、<code>/插入</code>、<code>/全文</code>、多行输入、模型列表、历史对话以及 90ms 模糊渐入流式动效。右上角按钮可在「悬浮球」与「右侧停靠栏」间无缝切换。
        </div>
      `;
      els.assistantStream.appendChild(welcome);
      return;
    }

    conv.messages.forEach((m) => {
      els.assistantStream.appendChild(buildAssistantBubbleNode(m, false));
    });
    els.assistantStream.scrollTop = els.assistantStream.scrollHeight;
  }

  function renderConversationHistory() {
    const wrap = document.createElement('div');
    wrap.className = 'assistant-history-list';

    const top = document.createElement('div');
    top.className = 'setting-row';
    top.innerHTML = `<span class="setting-title">历史对话</span>`;
    const back = document.createElement('button');
    back.type = 'button';
    back.className = 'btn btn-ghost btn-sm';
    back.textContent = '返回对话';
    back.addEventListener('click', () => {
      state.aiHistoryView = false;
      renderAssistantStream();
    });
    top.appendChild(back);
    wrap.appendChild(top);

    if (state.conversations.length === 0) {
      const empty = document.createElement('p');
      empty.className = 'setting-desc pretty-text';
      empty.textContent = '还没有保存的历史对话。发送一条消息后会自动记录在这里（仅保存在本机浏览器）。';
      wrap.appendChild(empty);
      els.assistantStream.appendChild(wrap);
      return;
    }

    state.conversations.forEach((conv) => {
      const card = document.createElement('div');
      card.className = 'history-card';
      const titleEl = document.createElement('div');
      titleEl.className = 'history-card-title';
      titleEl.textContent = conv.title || '未命名对话';

      const meta = document.createElement('div');
      meta.className = 'history-card-meta tabular';
      meta.textContent = `${conv.id === state.currentConvId ? '当前 · ' : ''}${conv.document} · ${formatTimestamp(conv.updatedAt)} · ${conv.messages.length} 条`;

      const row = document.createElement('div');
      row.className = 'history-card-actions';

      if (conv.id !== state.currentConvId) {
        const openBtn = document.createElement('button');
        openBtn.type = 'button';
        openBtn.className = 'btn btn-primary btn-sm';
        openBtn.textContent = '打开';
        openBtn.addEventListener('click', () => {
          state.currentConvId = conv.id;
          state.aiHistoryView = false;
          renderAssistantStream();
        });
        row.appendChild(openBtn);
      }

      const renameBtn = document.createElement('button');
      renameBtn.type = 'button';
      renameBtn.className = 'btn btn-secondary btn-sm';
      renameBtn.textContent = '重命名';
      renameBtn.addEventListener('click', () => {
        const inp = document.createElement('input');
        inp.type = 'text';
        inp.className = 'text-field';
        inp.style.height = '28px';
        inp.value = conv.title;
        titleEl.replaceWith(inp);
        inp.focus();
        inp.select();
        const commit = () => {
          const val = inp.value.trim();
          if (val) conv.title = val;
          persist();
          renderAssistantStream();
        };
        inp.addEventListener('keydown', (e) => {
          if (e.key === 'Enter') commit();
          if (e.key === 'Escape') renderAssistantStream();
        });
        inp.addEventListener('blur', commit);
      });
      row.appendChild(renameBtn);

      const delBtn = document.createElement('button');
      delBtn.type = 'button';
      delBtn.className = 'btn btn-danger-ghost btn-sm';
      delBtn.textContent = '删除';
      delBtn.addEventListener('click', () => {
        if (delBtn.dataset.armed === 'true') {
          state.conversations = state.conversations.filter((c) => c.id !== conv.id);
          if (state.currentConvId === conv.id) state.currentConvId = null;
          persist();
          renderAssistantStream();
          return;
        }
        delBtn.dataset.armed = 'true';
        delBtn.textContent = '确认删除';
        Physics.animateJellyPop(delBtn, 1.07, 0.92, Physics.SPRING_POP);
        window.setTimeout(() => {
          delBtn.dataset.armed = 'false';
          delBtn.textContent = '删除';
        }, 3000);
      });
      row.appendChild(delBtn);

      card.appendChild(titleEl);
      card.appendChild(meta);
      card.appendChild(row);
      wrap.appendChild(card);
    });

    els.assistantStream.appendChild(wrap);
  }

  function submitAssistantInput(rawText) {
    const text = (rawText !== undefined ? rawText : els.composerInput.value).trim();
    if (!text) return;

    cancelAiActivity(false);

    if (rawText === undefined) {
      els.composerInput.value = '';
      resizeComposer();
      hideSlashPopup();
    }

    if (text === '/新对话') {
      startNewConversation();
      toast('已开启新对话');
      return;
    }
    if (text === '/历史') {
      state.aiHistoryView = true;
      renderAssistantStream();
      return;
    }

    if (state.aiHistoryView) {
      state.aiHistoryView = false;
      renderAssistantStream();
    }

    const conv = ensureConversationRecord(text);
    const userMsg = { role: 'user', text };
    conv.messages.push(userMsg);

    const welcome = els.assistantStream.querySelector('.assistant-welcome');
    if (welcome) welcome.remove();
    els.assistantStream.appendChild(buildAssistantBubbleNode(userMsg, 'pop'));

    const reply = buildRealPrototypeReply(text);
    conv.messages.push(reply);
    persist();

    const node = buildAssistantBubbleNode(reply, 'think-and-stream');
    els.assistantStream.appendChild(node);
    els.assistantStream.scrollTop = els.assistantStream.scrollHeight;
  }

  function buildRealPrototypeReply(input) {
    if (input === '/命令') {
      return {
        role: 'assistant',
        title: '可用指令清单',
        text: Catalog.SLASH_COMMANDS.map((c) => `${c.usage} — ${c.description}`).join('\n'),
        details: '清单同步自 app/assistant/assistant_commands.cpp 的真实命令定义。'
      };
    }
    if (input === '/状态') {
      if (!state.doc) {
        return {
          role: 'assistant',
          title: '工作区状态',
          text: '当前停留在「开始工作台」，尚未打开文档。点击首页新建卡片或拖入本地文件后即可进入沉浸编辑区。'
        };
      }
      const styleName = state.doc.stylePackId
        ? (Catalog.STYLE_PACKS.find((p) => p.id === state.doc.stylePackId) || {}).name || '默认'
        : '默认';
      return {
        role: 'assistant',
        title: '文档状态',
        text: `文件名：${state.doc.name}\n类型：${kindLabel(state.doc.kind)}\n实时统计：${els.editorLiveMetrics.textContent}\n排版风格：${styleName}\n保存状态：${state.doc.dirty ? '有未保存修改' : '当前无未保存修改'}`,
        details: '以上全部读取自当前会话的真实 DOM 与文档状态，未写入任何假数据。'
      };
    }
    if (input === '/全文') {
      if (!state.doc) {
        return { role: 'assistant', title: '读取全文', text: '当前没有打开的文档。' };
      }
      let content = '';
      if (state.doc.kind === 'text') content = (els.wordPaper.innerText || '').trim();
      else if (state.doc.kind === 'spreadsheet') {
        const entries = Object.entries(state.sheet.cells).filter(([, v]) => String(v).trim() !== '');
        content = entries.map(([k, v]) => `${k}: ${v}`).join('\n');
      } else {
        content = state.slides
          .map((s, i) => `第 ${i + 1} 页：${s.title || '（无标题）'} / ${s.body || '（无正文）'}`)
          .join('\n');
      }
      return {
        role: 'assistant',
        title: '当前文档内容',
        text: content || '当前文档内容为空。'
      };
    }
    if (input === '/选中') {
      const sel = window.getSelection ? String(window.getSelection()).trim() : '';
      return {
        role: 'assistant',
        title: '当前选中文字',
        text: sel ? `已读取选中内容（${sel.length} 字）：\n${sel}` : '当前没有选中任何文字。'
      };
    }
    if (input.startsWith('/插入 ')) {
      const payload = input.slice(4);
      if (!state.doc) {
        return { role: 'assistant', title: '插入文字', text: '请先新建或打开一份文档后再执行插入。' };
      }
      if (state.doc.kind === 'text') {
        els.wordPaper.focus();
        const p = document.createElement('p');
        p.textContent = payload;
        els.wordPaper.appendChild(p);
        markDirty();
      } else if (state.doc.kind === 'spreadsheet') {
        const ref = colLetter(state.sheet.selectedCol) + (state.sheet.selectedRow + 1);
        state.sheet.cells[ref] = payload;
        renderSheetGrid();
        markDirty();
      } else {
        const slide = state.slides[state.activeSlideIndex];
        slide.body = slide.body ? slide.body + '\n' + payload : payload;
        renderSlides();
        markDirty();
      }
      return {
        role: 'assistant',
        title: '已插入文字',
        text: `已将你输入的 ${payload.length} 个字符真实写入当前文档。`
      };
    }
    if (input === '/保存') {
      if (!state.doc) return { role: 'assistant', title: '保存', text: '当前没有打开的文档。' };
      saveCurrentDocument(false);
      return { role: 'assistant', title: '已保存', text: `已保存当前会话状态：${state.doc.name}` };
    }
    if (input === '/撤销') {
      document.execCommand('undo');
      return { role: 'assistant', title: '撤销', text: '已执行撤销操作。' };
    }
    if (input === '/重做') {
      document.execCommand('redo');
      return { role: 'assistant', title: '重做', text: '已执行重做操作。' };
    }
    if (input.startsWith('/新建')) {
      createBlankDocument('text');
      return { role: 'assistant', title: '新建文档', text: `已新建空白文档：${state.doc.name}` };
    }

    return {
      role: 'assistant',
      title: '前端视觉原型提示',
      text: `已收到你的输入（共 ${input.length} 字）。当前为独立 HTML 前端视觉原型，未连接本机 llama.cpp 或云端推理接口，因此不会虚构模型生成内容；刚才展示的是 AI 思考果冻跃动与流光呼吸态，随后无缝衔接每字 90ms 模糊渐入与 30ms 错开的流式呈现。`,
      details:
        '接入桌面端 Qt 6 宿主后，此处会直接连通现有 app/assistant/local_assistant 管线，支持本机 Qwen3、云端 OpenAI 兼容 API、表格美化与排版风格包。'
    };
  }

  /* ------------------------------------------------------------------------
     Slash Command Autocomplete & Model Switcher
     ------------------------------------------------------------------------ */
  let slashMatches = [];
  let slashIndex = 0;

  function updateSlashPopup() {
    const val = els.composerInput.value;
    if (!val.startsWith('/') || val.includes(' ') || val.includes('\n')) {
      hideSlashPopup();
      return;
    }
    const q = val.slice(1).toLowerCase();
    slashMatches = Catalog.SLASH_COMMANDS.filter((c) => !q || c.word.toLowerCase().startsWith(q));
    if (slashMatches.length === 0) {
      hideSlashPopup();
      return;
    }
    slashIndex = Math.min(slashIndex, slashMatches.length - 1);
    els.slashPopup.innerHTML = '';
    slashMatches.forEach((cmd, i) => {
      const btn = document.createElement('button');
      btn.type = 'button';
      btn.className = 'slash-item';
      btn.dataset.selected = i === slashIndex ? 'true' : 'false';
      btn.innerHTML = `<span class="slash-cmd">${cmd.usage}</span><span class="slash-desc">${cmd.description}</span>`;
      btn.addEventListener('mousedown', (e) => {
        e.preventDefault();
        acceptSlashCommand(cmd, true);
      });
      els.slashPopup.appendChild(btn);
    });
    Physics.setAnimatedVisible(els.slashPopup, true, 160);
  }

  function hideSlashPopup() {
    Physics.setAnimatedVisible(els.slashPopup, false, 150);
    slashMatches = [];
    slashIndex = 0;
  }

  function acceptSlashCommand(cmd, runImmediately) {
    hideSlashPopup();
    if (cmd.takesText) {
      els.composerInput.value = '/' + cmd.word + ' ';
      els.composerInput.focus();
      resizeComposer();
      return;
    }
    if (runImmediately) {
      els.composerInput.value = '';
      resizeComposer();
      submitAssistantInput('/' + cmd.word);
    } else {
      els.composerInput.value = '/' + cmd.word;
      els.composerInput.focus();
      resizeComposer();
    }
  }

  function resizeComposer() {
    const el = els.composerInput;
    el.style.height = 'auto';
    el.style.height = Math.min(el.scrollHeight, 120) + 'px';
    syncSendButton(false);
  }

  function activeModelDisplayName() {
    if (state.activeModelKey.startsWith('builtin:')) {
      const id = state.activeModelKey.slice(8);
      const found = Catalog.LOCAL_MODELS.find((m) => m.id === id);
      return found ? found.title : 'Qwen3 4B';
    }
    if (state.activeModelKey.startsWith('cloud:')) {
      const rest = state.activeModelKey.slice(6);
      const [pid, model] = rest.split('/');
      const p = state.cloudProviders.find((x) => x.id === pid);
      if (p && model) return `${model} · ${p.name}`;
    }
    return 'Qwen3 4B';
  }

  function syncModelSwitchLabel() {
    els.modelSwitchLabel.textContent = activeModelDisplayName();
  }

  function openModelMenu() {
    const menu = els.modelMenu;
    menu.innerHTML = '';

    const addGroup = (title) => {
      const lbl = document.createElement('div');
      lbl.className = 'menu-group-label';
      lbl.textContent = title;
      menu.appendChild(lbl);
    };

    addGroup('本机模型（官方目录 · 桌面端下载运行）');
    Catalog.LOCAL_MODELS.forEach((m) => {
      const key = 'builtin:' + m.id;
      const btn = document.createElement('button');
      btn.type = 'button';
      btn.className = 'menu-item';
      const active = state.activeModelKey === key;
      btn.innerHTML = `
        <span class="menu-item-left">
          <span>${m.title}${m.recommended ? '（推荐）' : ''}</span>
        </span>
        <span class="menu-kbd tabular">${active ? '✓' : m.gigabytes.toFixed(1) + ' GB'}</span>
      `;
      btn.addEventListener('click', () => {
        state.activeModelKey = key;
        persist();
        syncModelSwitchLabel();
        Physics.setAnimatedVisible(menu, false, 150);
        toast(`已选中模型配置：${m.title}`);
      });
      menu.appendChild(btn);
    });

    if (state.cloudProviders.length > 0) {
      const sep = document.createElement('div');
      sep.className = 'menu-sep';
      menu.appendChild(sep);
      addGroup('云端模型');
      state.cloudProviders.forEach((p) => {
        p.models.forEach((modelName) => {
          const key = `cloud:${p.id}/${modelName}`;
          const btn = document.createElement('button');
          btn.type = 'button';
          btn.className = 'menu-item';
          const active = state.activeModelKey === key;
          btn.innerHTML = `<span class="menu-item-left">${modelName} · ${p.name}</span><span class="menu-kbd">${active ? '✓' : '云端'}</span>`;
          btn.addEventListener('click', () => {
            state.activeModelKey = key;
            persist();
            syncModelSwitchLabel();
            Physics.setAnimatedVisible(menu, false, 150);
            toast(`已选中云端配置：${modelName}（${p.name}）`);
          });
          menu.appendChild(btn);
        });
      });
    }

    if (state.useOllama) {
      const sep = document.createElement('div');
      sep.className = 'menu-sep';
      menu.appendChild(sep);
      addGroup('Ollama（需在桌面端探测本机服务）');
    }

    const sep2 = document.createElement('div');
    sep2.className = 'menu-sep';
    menu.appendChild(sep2);

    const manage = document.createElement('button');
    manage.type = 'button';
    manage.className = 'menu-item';
    manage.innerHTML = `<span class="menu-item-left">管理模型与云端服务…</span>`;
    manage.addEventListener('click', () => {
      Physics.setAnimatedVisible(menu, false, 150);
      openSettings('local');
    });
    menu.appendChild(manage);

    const rect = els.modelSwitchBtn.getBoundingClientRect();
    menu.hidden = false;
    const mw = 256;
    const mh = menu.offsetHeight || 220;
    const left = Math.max(12, Math.min(rect.right - mw, window.innerWidth - mw - 12));
    const top = Math.max(12, rect.top - mh - 8);
    menu.style.width = mw + 'px';
    menu.style.left = left + 'px';
    menu.style.top = top + 'px';
    menu.style.transformOrigin = 'bottom right';
    Physics.setAnimatedVisible(menu, true, 160);
  }

  /* ------------------------------------------------------------------------
     Settings Center & Style Profile Modal (In-Place Sliding Spring Pills!)
     ------------------------------------------------------------------------ */
  function syncAllSegmentedIn(root, immediate) {
    root.querySelectorAll('.segmented').forEach((seg) => {
      const active = seg.querySelector('.seg-opt[data-active="true"]');
      Physics.syncSlidingIndicator(seg, active, 'pill', immediate);
    });
  }

  function openSettings(tab) {
    state.settingsTab = tab || state.settingsTab || 'general';
    Physics.setAnimatedVisible(els.settingsBackdrop, true, 190);
    renderSettingsModal(true);
  }

  function renderSettingsModal(animateTab) {
    const titles = {
      general: '常规与外观',
      local: '本机模型（内置 llama.cpp 目录）',
      cloud: '云端模型（OpenAI 兼容接口）',
      ollama: 'Ollama（可选本机服务）',
      styles: '排版风格档案'
    };
    els.settingsHeading.textContent = titles[state.settingsTab] || '设置';
    document.querySelectorAll('[data-settings-tab]').forEach((btn) => {
      btn.dataset.active = btn.dataset.settingsTab === state.settingsTab ? 'true' : 'false';
    });

    const body = els.settingsBody;
    body.dataset.anim = 'false';
    body.innerHTML = '';

    if (state.settingsTab === 'general') {
      const card1 = document.createElement('div');
      card1.className = 'setting-card';
      card1.innerHTML = `
        <div class="setting-row">
          <div>
            <div class="setting-title">界面外观</div>
            <div class="setting-desc">深色模式采用无纯黑阶梯色板，并自动将字重降低 40</div>
          </div>
          <div class="segmented">
            <button class="seg-opt" type="button" data-set-theme="light" data-active="${state.theme === 'light'}">浅色</button>
            <button class="seg-opt" type="button" data-set-theme="dark" data-active="${state.theme === 'dark'}">深色</button>
          </div>
        </div>
      `;
      const themeSeg = card1.querySelector('.segmented');
      themeSeg.querySelectorAll('[data-set-theme]').forEach((b) => {
        b.addEventListener('click', () => {
          state.theme = b.dataset.setTheme;
          themeSeg.querySelectorAll('.seg-opt').forEach((o) => {
            o.dataset.active = o === b ? 'true' : 'false';
          });
          Physics.syncSlidingIndicator(themeSeg, b, 'pill', false);
          applyTheme();
        });
      });
      body.appendChild(card1);

      const card2 = document.createElement('div');
      card2.className = 'setting-card';
      card2.innerHTML = `
        <div class="setting-row">
          <div>
            <div class="setting-title">AI 助手显示形态</div>
            <div class="setting-desc">随时可在悬浮玻璃球与右侧停靠栏之间一键切换</div>
          </div>
          <div class="segmented">
            <button class="seg-opt" type="button" data-set-aimode="floating" data-active="${state.aiMode === 'floating'}">悬浮球</button>
            <button class="seg-opt" type="button" data-set-aimode="docked" data-active="${state.aiMode === 'docked'}">右侧停靠栏</button>
          </div>
        </div>
      `;
      const modeSeg = card2.querySelector('.segmented');
      modeSeg.querySelectorAll('[data-set-aimode]').forEach((b) => {
        b.addEventListener('click', () => {
          state.aiMode = b.dataset.setAimode;
          modeSeg.querySelectorAll('.seg-opt').forEach((o) => {
            o.dataset.active = o === b ? 'true' : 'false';
          });
          Physics.syncSlidingIndicator(modeSeg, b, 'pill', false);
          persist();
          syncAssistantMount();
        });
      });
      body.appendChild(card2);

      const card3 = document.createElement('div');
      card3.className = 'setting-card';
      card3.innerHTML = `
        <div class="setting-row">
          <div>
            <div class="setting-title">减弱动态效果</div>
            <div class="setting-desc">关闭弹簧回弹、流式模糊渐入与旋转过渡</div>
          </div>
          <button class="switch-btn" type="button" role="switch" aria-checked="${state.reducedMotion}">
            <span class="switch-knob"></span>
          </button>
        </div>
      `;
      const rmSwitch = card3.querySelector('.switch-btn');
      rmSwitch.addEventListener('click', () => {
        state.reducedMotion = !state.reducedMotion;
        rmSwitch.setAttribute('aria-checked', String(state.reducedMotion));
        applyTheme();
      });
      body.appendChild(card3);

      const card4 = document.createElement('div');
      card4.className = 'setting-card';
      card4.innerHTML = `
        <div class="setting-row">
          <div>
            <div class="setting-title">软件位置与迁移</div>
            <div class="setting-desc">本机模型固定存放于程序目录 models 中；桌面端支持将整个程序与模型一键迁移至其他磁盘。</div>
          </div>
          <button class="btn btn-secondary btn-sm" type="button" disabled>仅桌面端可用</button>
        </div>
        <div class="setting-desc" style="padding: 8px 10px; border-radius: 8px; background: var(--surface-0);">
          当前路径：（未连接 Windows 桌面端，留空）
        </div>
      `;
      body.appendChild(card4);
    } else if (state.settingsTab === 'local') {
      const intro = document.createElement('p');
      intro.className = 'setting-desc pretty-text';
      intro.style.margin = '0';
      intro.textContent =
        '本机模型完全在这台电脑上运行，对话和文档内容不上传网络。以下为项目内置支持的官方目录（来自 model_catalog.cpp）；模型下载与显存检测在 Windows 桌面端运行。';
      body.appendChild(intro);

      Catalog.LOCAL_MODELS.forEach((m) => {
        const card = document.createElement('div');
        card.className = 'setting-card';
        const isCurrent = state.activeModelKey === 'builtin:' + m.id;
        card.innerHTML = `
          <div class="setting-row">
            <div>
              <div class="setting-title tabular">${m.title} · ${m.gigabytes.toFixed(1)} GB${m.recommended ? '<span class="badge-rec">推荐</span>' : ''}</div>
              <div class="setting-desc">${m.note}</div>
              <div class="setting-desc" style="margin-top:4px;font-family:var(--font-mono);font-size:11px;">${m.file} · 桌面端检测安装状态</div>
            </div>
            <button class="btn ${isCurrent ? 'btn-secondary' : 'btn-primary'} btn-sm" type="button">${isCurrent ? '当前配置' : '设为默认'}</button>
          </div>
        `;
        const btn = card.querySelector('button');
        Physics.attachJellyPress(btn, 0.85);
        btn.addEventListener('click', () => {
          state.activeModelKey = 'builtin:' + m.id;
          persist();
          syncModelSwitchLabel();
          renderSettingsModal(false);
          toast(`默认模型已设为 ${m.title}`);
        });
        body.appendChild(card);
      });
    } else if (state.settingsTab === 'cloud') {
      const top = document.createElement('div');
      top.className = 'setting-row';
      top.innerHTML = `
        <p class="setting-desc pretty-text" style="margin:0;flex:1;">
          支持任意兼容 OpenAI <code>/chat/completions</code> 接口的服务（如 DeepSeek、通义千问、Kimi、OpenAI）。桌面端使用 Windows DPAPI 加密保存 API Key。
        </p>
        <button class="btn btn-primary btn-sm" type="button" id="addCloudBtn">添加云端模型…</button>
      `;
      const addCloudBtn = top.querySelector('#addCloudBtn');
      Physics.attachJellyPress(addCloudBtn, 0.9);
      addCloudBtn.addEventListener('click', () => openCloudModal());
      body.appendChild(top);

      if (state.cloudProviders.length === 0) {
        const emptyCard = document.createElement('div');
        emptyCard.className = 'setting-card';
        emptyCard.innerHTML = `<div class="setting-desc">尚未添加云端模型。</div>`;
        body.appendChild(emptyCard);
      } else {
        state.cloudProviders.forEach((p) => {
          const card = document.createElement('div');
          card.className = 'setting-card';
          card.innerHTML = `
            <div class="setting-row">
              <div>
                <div class="setting-title"></div>
                <div class="setting-desc"></div>
              </div>
              <button class="btn btn-danger-ghost btn-sm" type="button">删除</button>
            </div>
          `;
          card.querySelector('.setting-title').textContent = `${p.name} · ${p.models.join('、')}`;
          card.querySelector('.setting-desc').textContent = `${p.baseUrl} · 原型配置（未存储明文 Key）`;
          card.querySelector('button').addEventListener('click', () => {
            state.cloudProviders = state.cloudProviders.filter((x) => x.id !== p.id);
            persist();
            syncModelSwitchLabel();
            renderSettingsModal(false);
            toast(`已移除云端配置：${p.name}`);
          });
          body.appendChild(card);
        });
      }
    } else if (state.settingsTab === 'ollama') {
      const card = document.createElement('div');
      card.className = 'setting-card';
      card.innerHTML = `
        <div class="setting-row">
          <div>
            <div class="setting-title">在模型列表里显示本机 Ollama 模型</div>
            <div class="setting-desc">需本机另行安装并运行 Ollama，且只连接 127.0.0.1 本机回环地址。</div>
          </div>
          <button class="switch-btn" type="button" role="switch" aria-checked="${state.useOllama}">
            <span class="switch-knob"></span>
          </button>
        </div>
      `;
      const sw = card.querySelector('.switch-btn');
      sw.addEventListener('click', () => {
        state.useOllama = !state.useOllama;
        sw.setAttribute('aria-checked', String(state.useOllama));
        persist();
      });
      body.appendChild(card);
    } else if (state.settingsTab === 'styles') {
      const summary = document.createElement('div');
      summary.className = 'setting-card';
      summary.innerHTML = `
        <div class="setting-row">
          <div>
            <div class="setting-title tabular" id="styleSummaryCount"></div>
            <div class="setting-desc">数据最小化：只记录风格与场景，不记录文档正文。以下 9 套配色均由项目 WCAG 对比度算法实时计算（点击色块可复制色号并体验 2.5 秒勾选淡出）。</div>
          </div>
          <button class="switch-btn" type="button" role="switch" aria-checked="${!state.stylePaused}" title="开启或暂停自动学习">
            <span class="switch-knob"></span>
          </button>
        </div>
        <div class="setting-desc" id="styleLearnNote"></div>
      `;
      const updateSummaryText = () => {
        const manualCount = Object.keys(state.styleManual).length;
        summary.querySelector('#styleSummaryCount').textContent =
          `已记录 0 次自动学习选择 · ${manualCount} 个风格设了常用或不用`;
        summary.querySelector('#styleLearnNote').textContent = state.stylePaused
          ? '自动学习已暂停（手动设定的常用/不用仍生效）'
          : '自动学习开启中（至少 3 次、跨 2 份文档才升级为长期偏好）';
      };
      updateSummaryText();
      const sw = summary.querySelector('.switch-btn');
      sw.addEventListener('click', () => {
        state.stylePaused = !state.stylePaused;
        sw.setAttribute('aria-checked', String(!state.stylePaused));
        updateSummaryText();
        persist();
      });
      body.appendChild(summary);

      const standingOf = (val) =>
        val > 0
          ? '你设为常用：起草时总会作为候选，并优先考虑。'
          : val < 0
            ? '你设为不用：起草时不会再推荐。'
            : '还没有自动学习记录。';

      Catalog.STYLE_PACKS.forEach((pack) => {
        const pal = Catalog.paletteFor(pack.palette.hue, pack.palette.chroma);
        const manualVal = state.styleManual[pack.id] || 0;

        const card = document.createElement('div');
        card.className = 'style-pack-card';
        card.innerHTML = `
          <div class="setting-row">
            <div>
              <div class="setting-title">${pack.name} <span class="setting-desc tabular" style="margin-left:6px;">主色对比度 ${pal.primaryContrast.toFixed(1)}:1</span></div>
              <div class="setting-desc">${pack.description}</div>
            </div>
            <div class="segmented">
              <button class="seg-opt" type="button" data-val="0" data-active="${manualVal === 0}">自动</button>
              <button class="seg-opt" type="button" data-val="1" data-active="${manualVal === 1}">常用</button>
              <button class="seg-opt" type="button" data-val="-1" data-active="${manualVal === -1}">不用</button>
            </div>
          </div>
          <div class="swatch-strip"></div>
          <div class="setting-desc style-standing-line">${standingOf(manualVal)}</div>
        `;

        const swatches = [
          { label: '主色', hex: pal.primary },
          { label: '强调', hex: pal.accent },
          { label: '浅表头', hex: pal.tintStrong },
          { label: '隔行底', hex: pal.tint },
          { label: '边框', hex: pal.border }
        ];
        const strip = card.querySelector('.swatch-strip');
        swatches.forEach((swItem) => {
          const chip = document.createElement('button');
          chip.type = 'button';
          chip.className = 'swatch-chip copy-btn tabular';
          chip.title = `点击复制 ${swItem.label} ${swItem.hex}`;
          chip.innerHTML = `
            <span class="swatch-dot" style="background:${swItem.hex};"></span>
            <span>${swItem.label} ${swItem.hex}</span>
            <span class="copy-icon-wrap" style="width:12px;height:12px;">
              <span class="copy-icon-default"><svg class="icon" style="font-size:11px;" viewBox="0 0 24 24"><rect x="9" y="9" width="13" height="13" rx="2" /><path d="M5 15H4a2 2 0 0 1-2-2V4a2 2 0 0 1 2-2h9a2 2 0 0 1 2 2v1" /></svg></span>
              <span class="copy-icon-check"><svg class="icon" style="font-size:11px;" viewBox="0 0 24 24"><path d="M20 6 9 17l-5-5" /></svg></span>
            </span>
          `;
          chip.addEventListener('click', () => Physics.triggerCopyFeedback(chip, swItem.hex));
          strip.appendChild(chip);
        });

        const seg = card.querySelector('.segmented');
        const standingEl = card.querySelector('.style-standing-line');
        seg.querySelectorAll('.seg-opt').forEach((opt) => {
          opt.addEventListener('click', () => {
            const v = parseInt(opt.dataset.val, 10);
            if (v === 0) delete state.styleManual[pack.id];
            else state.styleManual[pack.id] = v;
            seg.querySelectorAll('.seg-opt').forEach((o) => {
              o.dataset.active = o === opt ? 'true' : 'false';
            });
            Physics.syncSlidingIndicator(seg, opt, 'pill', false);
            standingEl.textContent = standingOf(v);
            updateSummaryText();
            persist();
          });
        });

        body.appendChild(card);
      });
    }

    if (animateTab && !Physics.isReducedMotion()) {
      void body.offsetWidth;
      body.dataset.anim = 'true';
    }
    requestAnimationFrame(() => syncAllSegmentedIn(body, true));
  }

  function openCloudModal() {
    els.cloudNameInput.value = '';
    els.cloudUrlInput.value = '';
    els.cloudKeyInput.value = '';
    els.cloudModelsInput.value = '';
    els.cloudFormError.hidden = true;
    Physics.setAnimatedVisible(els.cloudBackdrop, true, 180);
    window.setTimeout(() => els.cloudNameInput.focus(), 80);
  }

  function saveCloudModal() {
    const name = els.cloudNameInput.value.trim();
    const baseUrl = els.cloudUrlInput.value.trim();
    const models = els.cloudModelsInput.value
      .split(/[,，\n]/)
      .map((s) => s.trim())
      .filter(Boolean);

    if (!name || !baseUrl || models.length === 0) {
      els.cloudFormError.textContent = '请填写服务名称、接口地址以及至少一个模型名称。';
      els.cloudFormError.hidden = false;
      return;
    }
    if (!/^https?:\/\//i.test(baseUrl)) {
      els.cloudFormError.textContent = '接口地址需以 https:// 或 http://127.0.0.1 开头。';
      els.cloudFormError.hidden = false;
      return;
    }

    state.cloudProviders.push({
      id: 'cloud_' + Date.now(),
      name,
      baseUrl,
      models
    });
    persist();
    Physics.setAnimatedVisible(els.cloudBackdrop, false, 180);
    renderSettingsModal(false);
    toast(`已添加云端服务配置：${name}`);
  }

  /* ------------------------------------------------------------------------
     10-Rule Visual Spec Inspector + Live AI Thinking & QQ-Bouncy Playground
     ------------------------------------------------------------------------ */
  function initSpecInspector() {
    // Live AI Thinking Demo toggle (drives BOTH drawer preview AND floating glass orb)
    let specThinkInterval = 0;
    let specThinkStart = 0;
    Physics.attachJellyPress(els.specThinkingBtn, 0.9);
    els.specThinkingBtn.addEventListener('click', () => {
      state.specThinkingDemo = !state.specThinkingDemo;
      els.specThinkingPreview.hidden = !state.specThinkingDemo;
      els.specThinkingBtn.textContent = state.specThinkingDemo ? '停止思考态' : '开启思考态';
      if (state.specThinkingDemo) {
        specThinkStart = performance.now();
        els.specThinkSec.textContent = '0.0s';
        specThinkInterval = window.setInterval(() => {
          els.specThinkSec.textContent = ((performance.now() - specThinkStart) / 1000).toFixed(1) + 's';
        }, 60);
      } else if (specThinkInterval) {
        clearInterval(specThinkInterval);
        specThinkInterval = 0;
      }
    });

    // Sliding spring pill playground
    els.specSlidingSeg.querySelectorAll('.seg-opt').forEach((opt) => {
      opt.addEventListener('click', () => {
        els.specSlidingSeg.querySelectorAll('.seg-opt').forEach((o) => {
          o.dataset.active = o === opt ? 'true' : 'false';
        });
        Physics.syncSlidingIndicator(els.specSlidingSeg, opt, 'pill', false);
      });
    });

    // Liquid mercury switch playground
    els.specLiquidSwitch.addEventListener('click', () => {
      const checked = els.specLiquidSwitch.getAttribute('aria-checked') !== 'true';
      els.specLiquidSwitch.setAttribute('aria-checked', String(checked));
    });

    // Rule 1 & 3 theme flip
    Physics.attachJellyPress(els.specSwitchTheme, 0.85);
    els.specSwitchTheme.addEventListener('click', () => {
      state.theme = state.theme === 'dark' ? 'light' : 'dark';
      applyTheme();
    });

    // Rule 4 streaming demo
    let specStreamHandle = null;
    Physics.attachJellyPress(els.specStreamBtn, 0.85);
    els.specStreamBtn.addEventListener('click', () => {
      if (specStreamHandle) specStreamHandle.cancel();
      specStreamHandle = Physics.streamBlurText(
        els.specStreamTarget,
        '每一枚字符以 90ms 柔焦模糊渐入，字与字之间精确错开 30ms，兼顾阅读节奏与柔和观感。'
      );
    });

    // Rule 6 tabular-nums live timer
    const startClock = performance.now();
    function tickClock() {
      if (!els.specDrawer.hidden) {
        const elapsed = (performance.now() - startClock) / 1000;
        const mins = String(Math.floor(elapsed / 60)).padStart(2, '0');
        const secs = String(Math.floor(elapsed % 60)).padStart(2, '0');
        const cs = String(Math.floor((elapsed % 1) * 100)).padStart(2, '0');
        els.specClock.textContent = `${mins}:${secs}.${cs}`;
      }
      requestAnimationFrame(tickClock);
    }
    requestAnimationFrame(tickClock);

    // Rule 7 grid 0fr -> 1fr accordion
    Physics.attachJellyPress(els.specCollapseBtn, 0.85);
    els.specCollapseBtn.addEventListener('click', () => {
      const open = els.specCollapseGrid.dataset.open !== 'true';
      els.specCollapseGrid.dataset.open = open ? 'true' : 'false';
      els.specCollapseBtn.setAttribute('aria-expanded', open ? 'true' : 'false');
      els.specCollapseBtn.textContent = open ? '收起' : '展开';
    });

    // Rule 8 text-wrap: pretty width slider
    els.specWrapSlider.addEventListener('input', () => {
      els.specWrapDemo.style.width = els.specWrapSlider.value + 'px';
    });

    // Rule 9 overdamped 1200/80 drag spring puck (1:1 pointer lock while dragging, 1200/80 return on release!)
    let puckDragging = false;
    let pStartX = 0;
    let pStartY = 0;
    const puckSpring = new Physics.Spring2D(
      Physics.SPRING_DRAG,
      0,
      0,
      (x, y) => {
        els.specSpringPuck.style.transform = `translate3d(${x.toFixed(2)}px, ${y.toFixed(2)}px, 0)`;
      },
      null,
      0.35
    );

    els.specSpringPuck.addEventListener('pointerdown', (e) => {
      els.specSpringPuck.setPointerCapture(e.pointerId);
      puckDragging = true;
      pStartX = e.clientX;
      pStartY = e.clientY;
      puckSpring.stop();
    });
    els.specSpringPuck.addEventListener('pointermove', (e) => {
      if (!puckDragging) return;
      const dx = Math.max(-130, Math.min(130, e.clientX - pStartX));
      const dy = Math.max(-18, Math.min(18, e.clientY - pStartY));
      puckSpring.setImmediate(dx, dy);
    });
    const endPuck = (e) => {
      if (!puckDragging) return;
      puckDragging = false;
      try {
        els.specSpringPuck.releasePointerCapture(e.pointerId);
      } catch (_) {}
      puckSpring.to(0, 0);
    };
    els.specSpringPuck.addEventListener('pointerup', endPuck);
    els.specSpringPuck.addEventListener('pointercancel', endPuck);

    // Rule 9 underdamped 380/18 like & check buttons
    [els.specLikeBtn, els.specCheckBtn].forEach((btn) => {
      btn.addEventListener('click', () => {
        const active = btn.dataset.liked !== 'true';
        btn.dataset.liked = active ? 'true' : 'false';
        Physics.animateSpringScale(btn.querySelector('svg'), 0.48, 1.0, Physics.SPRING_POP);
        Physics.animateJellyPop(btn, 1.08, 0.91, Physics.SPRING_POP);
      });
    });

    // Rule 10 copy success checkmark 2.5s auto-fadeout
    els.specCopyBtn.addEventListener('click', () => {
      Physics.triggerCopyFeedback(
        els.specCopyBtn,
        'Open Office Frontend v2 · 2.5 秒自动淡出勾选验证'
      );
    });
  }

  /* ------------------------------------------------------------------------
     Global Event Wiring
     ------------------------------------------------------------------------ */
  function toggleLeftRail() {
    state.railManual = true;
    state.railCollapsed = !state.railCollapsed;
    els.leftRail.dataset.collapsed = state.railCollapsed ? 'true' : 'false';
    if (state.aiVisible && state.aiMode === 'floating') {
      window.setTimeout(() => updateOrbBounds(false), 250);
    }
  }

  function wireEvents() {
    // Attach QQ-bouncy jelly press feedback to primary interactive surfaces
    document.querySelectorAll('.create-card').forEach((card) => Physics.attachJellyPress(card, 0.85));
    Physics.attachJellyPress(els.homeOpenBtn, 1.0);
    Physics.attachJellyPress(els.aiToggleBtn, 0.9);
    Physics.attachJellyPress(els.specToggleBtn, 0.85);
    Physics.attachJellyPress(els.themeToggleBtn, 1.0);

    // Populate editor style pack dropdown from real style_packs.json catalog
    Catalog.STYLE_PACKS.forEach((pack) => {
      const opt = document.createElement('option');
      opt.value = pack.id;
      opt.textContent = `风格：${pack.name}`;
      els.editorStyleSelect.appendChild(opt);
    });
    els.editorStyleSelect.addEventListener('change', () => {
      applyEditorStylePack(els.editorStyleSelect.value);
    });

    // Titlebar App Menu
    els.appMenuBtn.addEventListener('click', (e) => {
      e.stopPropagation();
      const open = els.appMenu.hidden || els.appMenu.dataset.open === 'false';
      els.appMenuBtn.setAttribute('aria-expanded', open ? 'true' : 'false');
      if (open) {
        const rect = els.appMenuBtn.getBoundingClientRect();
        els.appMenu.style.left = rect.left + 'px';
        els.appMenu.style.top = rect.bottom + 6 + 'px';
        els.appMenu.style.transformOrigin = 'top left';
      }
      Physics.setAnimatedVisible(els.appMenu, open, 160);
    });

    els.appMenu.querySelectorAll('[data-menu-action]').forEach((item) => {
      item.addEventListener('click', () => {
        const action = item.dataset.menuAction;
        Physics.setAnimatedVisible(els.appMenu, false, 150);
        els.appMenuBtn.setAttribute('aria-expanded', 'false');
        if (action === 'new-text') createBlankDocument('text');
        else if (action === 'new-spreadsheet') createBlankDocument('spreadsheet');
        else if (action === 'new-presentation') createBlankDocument('presentation');
        else if (action === 'open-local') els.hiddenFileInput.click();
        else if (action === 'save') saveCurrentDocument(false);
        else if (action === 'save-as') saveCurrentDocument(true);
        else if (action === 'toggle-rail') toggleLeftRail();
        else if (action === 'toggle-ai-mode') toggleAiDockMode();
        else if (action === 'open-settings') openSettings('general');
        else if (action === 'open-about') Physics.setAnimatedVisible(els.aboutBackdrop, true, 180);
      });
    });

    // Close popovers on outside click
    document.addEventListener('click', (e) => {
      if (!els.appMenu.hidden && !els.appMenu.contains(e.target) && !els.appMenuBtn.contains(e.target)) {
        Physics.setAnimatedVisible(els.appMenu, false, 150);
        els.appMenuBtn.setAttribute('aria-expanded', 'false');
      }
      if (!els.modelMenu.hidden && !els.modelMenu.contains(e.target) && !els.modelSwitchBtn.contains(e.target)) {
        Physics.setAnimatedVisible(els.modelMenu, false, 150);
      }
    });

    // Titlebar controls
    els.pillHome.addEventListener('click', () => setView('home'));
    els.pillDoc.addEventListener('click', () => setView('editor'));
    els.tbUndoBtn.addEventListener('click', () => {
      Physics.animateJellyPop(els.tbUndoBtn, 0.88, 1.12, Physics.SPRING_POP);
      document.execCommand('undo');
    });
    els.tbRedoBtn.addEventListener('click', () => {
      Physics.animateJellyPop(els.tbRedoBtn, 0.88, 1.12, Physics.SPRING_POP);
      document.execCommand('redo');
    });
    els.tbSaveBtn.addEventListener('click', () => saveCurrentDocument(false));
    els.tbSaveAsBtn.addEventListener('click', () => saveCurrentDocument(true));

    els.themeToggleBtn.addEventListener('click', () => {
      state.theme = state.theme === 'dark' ? 'light' : 'dark';
      applyTheme();
      Physics.animateSpringScale(els.themeToggleBtn, 0.78, 1.0, Physics.SPRING_POP);
    });

    els.aiToggleBtn.addEventListener('click', () => {
      if (!state.aiVisible) {
        openAssistantPanel();
      } else if (state.aiMode === 'floating' && !state.aiFloatExpanded) {
        state.aiFloatExpanded = true;
        syncAssistantMount();
        window.setTimeout(() => els.composerInput.focus(), 80);
      } else {
        state.aiVisible = false;
        state.aiFloatExpanded = false;
        syncAssistantMount();
      }
    });

    els.settingsBtn.addEventListener('click', () => openSettings('general'));

    els.specToggleBtn.addEventListener('click', () => {
      const opening = els.specDrawer.hidden || els.specDrawer.dataset.open === 'false';
      Physics.setAnimatedVisible(els.specDrawer, opening, 180);
      els.specToggleBtn.dataset.active = opening ? 'true' : 'false';
      if (opening) {
        requestAnimationFrame(() => syncAllSegmentedIn(els.specDrawer, true));
      }
    });
    els.specCloseBtn.addEventListener('click', () => {
      Physics.setAnimatedVisible(els.specDrawer, false, 180);
      els.specToggleBtn.dataset.active = 'false';
    });

    document.querySelectorAll('[data-win-ctrl]').forEach((btn) => {
      btn.addEventListener('click', () => {
        toast('窗口最小化 / 最大化 / 关闭按钮将在 Windows Qt 6 桌面宿主中对接原生 Win32 窗口控制');
      });
    });

    // Left Rail
    els.railHome.addEventListener('click', () => setView('home'));
    els.railOpen.addEventListener('click', () => els.hiddenFileInput.click());
    els.railEditor.addEventListener('click', () => setView('editor'));
    els.railStyleProfile.addEventListener('click', () => openSettings('styles'));
    els.railSettings.addEventListener('click', () => openSettings('general'));
    els.railCollapseBtn.addEventListener('click', () => toggleLeftRail());

    // Home Workbench
    els.homeOpenBtn.addEventListener('click', () => els.hiddenFileInput.click());
    els.homeAiCapsule.addEventListener('click', () => openSettings('local'));
    els.clearRecentBtn.addEventListener('click', () => {
      state.recentFiles = [];
      persist();
      renderRecentFiles();
      toast('已清空最近使用记录');
    });

    document.querySelectorAll('[data-create]').forEach((card) => {
      card.addEventListener('click', () => createBlankDocument(card.dataset.create));
    });

    // File input & Drag-and-drop real local files
    els.hiddenFileInput.addEventListener('change', () => {
      const file = els.hiddenFileInput.files && els.hiddenFileInput.files[0];
      if (file) handleRealFile(file);
      els.hiddenFileInput.value = '';
    });

    ['dragenter', 'dragover'].forEach((evt) => {
      els.homeDropzone.addEventListener(evt, (e) => {
        e.preventDefault();
        els.homeDropzone.dataset.dragover = 'true';
      });
    });
    ['dragleave', 'drop'].forEach((evt) => {
      els.homeDropzone.addEventListener(evt, (e) => {
        e.preventDefault();
        els.homeDropzone.dataset.dragover = 'false';
      });
    });
    els.homeDropzone.addEventListener('drop', (e) => {
      const file = e.dataTransfer && e.dataTransfer.files && e.dataTransfer.files[0];
      if (file) handleRealFile(file);
    });

    // Editor Ribbon tabs
    els.ribbonTabs.querySelectorAll('.ribbon-tab').forEach((tab) => {
      tab.addEventListener('click', () => {
        state.ribbonTab = tab.dataset.tab;
        renderRibbon(true);
      });
    });

    // Word / Sheet / Slide live edits
    els.wordPaper.addEventListener('input', () => markDirty());

    els.formulaInput.addEventListener('keydown', (e) => {
      if (e.key === 'Enter') {
        const ref = colLetter(state.sheet.selectedCol) + (state.sheet.selectedRow + 1);
        state.sheet.cells[ref] = els.formulaInput.value;
        renderSheetGrid();
        markDirty();
      }
    });

    els.slideTitleEdit.addEventListener('input', () => {
      if (!state.slides[state.activeSlideIndex]) return;
      state.slides[state.activeSlideIndex].title = els.slideTitleEdit.textContent;
      markDirty();
      const thumb = els.slideThumbs.querySelector('.slide-thumb[data-active="true"] .slide-thumb-card div');
      if (thumb) thumb.textContent = els.slideTitleEdit.textContent || '空白页';
    });

    els.slideBodyEdit.addEventListener('input', () => {
      if (!state.slides[state.activeSlideIndex]) return;
      state.slides[state.activeSlideIndex].body = els.slideBodyEdit.textContent;
      markDirty();
    });

    let zoomHudTimer = 0;
    function applyZoom(nextZoom, showHud) {
      state.zoom = Math.max(70, Math.min(150, Math.round(nextZoom / 5) * 5));
      els.zoomSlider.value = String(state.zoom);
      els.zoomValue.textContent = state.zoom + '%';
      const scale = state.zoom / 100;
      els.wordPaper.style.transform = `scale(${scale})`;
      els.slideBoard.style.transform = `scale(${scale})`;
      if (writingFx) {
        requestAnimationFrame(() => {
          writingFx.updateCaret(true);
          writingFx.updateSelectionOverlay(true);
          writingFx.updateBlockHandle();
        });
      }
      if (showHud) {
        els.zoomHudPill.textContent = state.zoom + '%';
        Physics.setAnimatedVisible(els.zoomHudPill, true, 160);
        if (zoomHudTimer) clearTimeout(zoomHudTimer);
        zoomHudTimer = window.setTimeout(() => {
          Physics.setAnimatedVisible(els.zoomHudPill, false, 180);
        }, 900);
      }
    }

    els.zoomSlider.addEventListener('input', () => {
      applyZoom(parseInt(els.zoomSlider.value, 10), false);
    });

    // Ctrl + Wheel smooth zoom inside editor canvas
    els.editorCanvasWrap.addEventListener(
      'wheel',
      (e) => {
        if (!e.ctrlKey || !state.doc) return;
        e.preventDefault();
        const delta = e.deltaY < 0 ? 5 : -5;
        applyZoom(state.zoom + delta, true);
      },
      { passive: false }
    );

    // End spreadsheet drag range cleanly on mouseup anywhere
    document.addEventListener('mouseup', () => {
      state.sheet.dragging = false;
    });

    // Creation Flow quick buttons & popover
    function syncCreationPrefsUi() {
      els.focusModeQuickBtn.dataset.active = state.writingPrefs.focusSpotlight ? 'true' : 'false';
      els.creationPrefsPopover.querySelectorAll('[data-writing-pref]').forEach((sw) => {
        const key = sw.dataset.writingPref;
        sw.setAttribute('aria-checked', String(Boolean(state.writingPrefs[key])));
      });
    }

    els.focusModeQuickBtn.addEventListener('click', () => {
      state.writingPrefs.focusSpotlight = !state.writingPrefs.focusSpotlight;
      if (writingFx) writingFx.applyPreferences(state.writingPrefs);
      syncCreationPrefsUi();
      persist();
      Physics.animateJellyPop(els.focusModeQuickBtn, 1.08, 0.92, Physics.SPRING_POP);
      toast(state.writingPrefs.focusSpotlight ? '已开启专注段落聚光灯' : '已关闭专注段落聚光灯');
    });

    els.creationPrefsBtn.addEventListener('click', (e) => {
      e.stopPropagation();
      const opening = els.creationPrefsPopover.hidden || els.creationPrefsPopover.dataset.open === 'false';
      els.creationPrefsBtn.dataset.active = opening ? 'true' : 'false';
      if (opening) {
        syncCreationPrefsUi();
        const rect = els.creationPrefsBtn.getBoundingClientRect();
        const pw = 292;
        els.creationPrefsPopover.style.left = Math.max(12, Math.min(rect.right - pw, window.innerWidth - pw - 12)) + 'px';
        els.creationPrefsPopover.style.bottom = (window.innerHeight - rect.top + 8) + 'px';
      }
      Physics.setAnimatedVisible(els.creationPrefsPopover, opening, 160);
    });

    els.creationPrefsPopover.querySelectorAll('[data-writing-pref]').forEach((sw) => {
      sw.addEventListener('click', () => {
        const key = sw.dataset.writingPref;
        state.writingPrefs[key] = !state.writingPrefs[key];
        if (writingFx) writingFx.applyPreferences(state.writingPrefs);
        syncCreationPrefsUi();
        persist();
      });
    });

    document.addEventListener('click', (e) => {
      if (
        !els.creationPrefsPopover.hidden &&
        !els.creationPrefsPopover.contains(e.target) &&
        !els.creationPrefsBtn.contains(e.target)
      ) {
        Physics.setAnimatedVisible(els.creationPrefsPopover, false, 150);
        els.creationPrefsBtn.dataset.active = 'false';
      }
    });

    syncCreationPrefsUi();

    // Assistant panel controls
    els.aiNewChatBtn.addEventListener('click', () => {
      Physics.animateJellyPop(els.aiNewChatBtn, 0.88, 1.12, Physics.SPRING_POP);
      startNewConversation();
    });
    els.aiHistoryBtn.addEventListener('click', () => {
      Physics.animateJellyPop(els.aiHistoryBtn, 0.88, 1.12, Physics.SPRING_POP);
      state.aiHistoryView = !state.aiHistoryView;
      renderAssistantStream();
    });
    els.aiDockSwitchBtn.addEventListener('click', () => toggleAiDockMode());
    els.aiCloseBtn.addEventListener('click', () => {
      if (state.aiMode === 'floating') {
        state.aiFloatExpanded = false;
      } else {
        state.aiVisible = false;
      }
      syncAssistantMount();
    });

    els.modelSwitchBtn.addEventListener('click', (e) => {
      e.stopPropagation();
      if (!els.modelMenu.hidden && els.modelMenu.dataset.open !== 'false') {
        Physics.setAnimatedVisible(els.modelMenu, false, 150);
      } else {
        openModelMenu();
      }
    });

    els.composerInput.addEventListener('input', () => {
      resizeComposer();
      updateSlashPopup();
    });

    els.composerInput.addEventListener('keydown', (e) => {
      if (!els.slashPopup.hidden && slashMatches.length > 0) {
        if (e.key === 'ArrowDown') {
          e.preventDefault();
          slashIndex = (slashIndex + 1) % slashMatches.length;
          updateSlashPopup();
          return;
        }
        if (e.key === 'ArrowUp') {
          e.preventDefault();
          slashIndex = (slashIndex - 1 + slashMatches.length) % slashMatches.length;
          updateSlashPopup();
          return;
        }
        if (e.key === 'Tab' || (e.key === 'Enter' && !e.shiftKey)) {
          e.preventDefault();
          acceptSlashCommand(slashMatches[slashIndex], e.key === 'Enter');
          return;
        }
        if (e.key === 'Escape') {
          e.preventDefault();
          hideSlashPopup();
          return;
        }
      }
      if (e.key === 'Enter' && !e.shiftKey) {
        e.preventDefault();
        submitAssistantInput();
      }
    });

    els.sendBtn.addEventListener('click', () => {
      if (state.aiWorking || state.aiThinking) {
        cancelAiActivity(true);
      } else {
        submitAssistantInput();
      }
    });

    // Settings Modal
    document.querySelectorAll('[data-settings-tab]').forEach((btn) => {
      btn.addEventListener('click', () => {
        state.settingsTab = btn.dataset.settingsTab;
        renderSettingsModal(true);
      });
    });
    els.settingsCloseBtn.addEventListener('click', () => Physics.setAnimatedVisible(els.settingsBackdrop, false, 180));
    els.settingsBackdrop.addEventListener('click', (e) => {
      if (e.target === els.settingsBackdrop) Physics.setAnimatedVisible(els.settingsBackdrop, false, 180);
    });

    // Cloud Modal
    els.cloudCloseBtn.addEventListener('click', () => Physics.setAnimatedVisible(els.cloudBackdrop, false, 180));
    els.cloudCancelBtn.addEventListener('click', () => Physics.setAnimatedVisible(els.cloudBackdrop, false, 180));
    els.cloudSaveBtn.addEventListener('click', () => saveCloudModal());
    els.cloudBackdrop.addEventListener('click', (e) => {
      if (e.target === els.cloudBackdrop) Physics.setAnimatedVisible(els.cloudBackdrop, false, 180);
    });

    // About Modal
    els.aboutCloseBtn.addEventListener('click', () => Physics.setAnimatedVisible(els.aboutBackdrop, false, 180));
    els.aboutOkBtn.addEventListener('click', () => Physics.setAnimatedVisible(els.aboutBackdrop, false, 180));
    els.aboutBackdrop.addEventListener('click', (e) => {
      if (e.target === els.aboutBackdrop) Physics.setAnimatedVisible(els.aboutBackdrop, false, 180);
    });

    // Global Keyboard Shortcuts
    document.addEventListener('keydown', (e) => {
      const mod = e.ctrlKey || e.metaKey;
      if (mod && e.key.toLowerCase() === 'o') {
        e.preventDefault();
        els.hiddenFileInput.click();
      } else if (mod && e.shiftKey && e.key.toLowerCase() === 's') {
        if (state.doc) {
          e.preventDefault();
          saveCurrentDocument(true);
        }
      } else if (mod && e.key.toLowerCase() === 's') {
        if (state.doc) {
          e.preventDefault();
          saveCurrentDocument(false);
        }
      } else if (mod && e.shiftKey && e.key.toLowerCase() === 'a') {
        e.preventDefault();
        els.aiToggleBtn.click();
      } else if (e.key === 'Escape') {
        if (!els.cloudBackdrop.hidden) Physics.setAnimatedVisible(els.cloudBackdrop, false, 180);
        else if (!els.settingsBackdrop.hidden) Physics.setAnimatedVisible(els.settingsBackdrop, false, 180);
        else if (!els.aboutBackdrop.hidden) Physics.setAnimatedVisible(els.aboutBackdrop, false, 180);
        else if (!els.creationPrefsPopover.hidden) {
          Physics.setAnimatedVisible(els.creationPrefsPopover, false, 150);
          els.creationPrefsBtn.dataset.active = 'false';
        } else if (!els.specDrawer.hidden) {
          Physics.setAnimatedVisible(els.specDrawer, false, 180);
          els.specToggleBtn.dataset.active = 'false';
        }
      }
    });

    window.addEventListener('resize', () => {
      syncTitlebarNavPill(true);
      if (state.view === 'editor') syncRibbonUnderline(true);
      if (!els.settingsBackdrop.hidden) syncAllSegmentedIn(els.settingsBody, true);
      if (state.aiVisible && state.aiMode === 'floating') updateOrbBounds(true);
      if (!els.sheetStage.hidden) syncSheetSelectionFrame(true);
      if (writingFx) {
        writingFx.updateCaret(true);
        writingFx.updateSelectionOverlay(true);
        writingFx.updateBlockHandle();
      }
    });
  }

  /* ------------------------------------------------------------------------
     Bootstrap
     ------------------------------------------------------------------------ */
  function init() {
    writingFx = new WritingFx.WritingFxController({
      wrap: els.editorCanvasWrap,
      wordPaper: els.wordPaper,
      editables: [els.wordPaper, els.slideTitleEdit, els.slideBodyEdit],
      floatingBar: els.floatingFormatBar,
      blockHandle: els.blockPlusHandle,
      blockMenu: els.blockInsertMenu,
      prefs: state.writingPrefs,
      onMetricsChange: () => updateLiveMetrics(),
      onDirty: () => markDirty(),
      onAskAiSelection: (selectedText) => {
        openAssistantPanel();
        els.composerInput.value = `请帮我润色或优化这段选中文字：\n${selectedText}`;
        resizeComposer();
        els.composerInput.focus();
        toast('已将选中文字带入 AI 助手输入框');
      }
    });
    initOrbPhysics();
    initSpecInspector();
    wireEvents();
    applyTheme();
    syncModelSwitchLabel();
    renderRecentFiles();
    updateQuickBarForDoc();
    renderAssistantStream();
    updateDocumentChrome();
    setView('home', false);
  }

  init();
})();
