// 随编辑器就绪加载。原生工具栏会在溢出菜单和选项卡之间移动整组节点。
(function () {
    'use strict';
    if (window.__openOfficeRibbon) return;
    const app = window.DE || window.SSE || window.PE;
    if (!app || !app.getController) return;
    const sheet = app === window.SSE;
    const slides = app === window.PE;
    const toolbar = app.getController('Toolbar');
    const holder = app.getController('DocumentHolder');
    if (!toolbar || !holder) return;

    const viewport = app.getController('Viewport');
    const bar = document.querySelector('#toolbar .toolbar');
    if (!bar || !/^zh(?:-|$)/i.test(viewport?.appConfig?.lang || document.documentElement.lang)) return;
    const byId = id => document.getElementById(id);
    const css = document.createElement('style');
    css.textContent = `
        .oo-group-label, .oo-launch { display:none; }
        #toolbar .toolbar:not(.folded).oo-titles { height:auto; }
        .oo-titles .box-controls:before,
        .toolbar:not(.folded).oo-titles .box-controls {
            height:calc(var(--toolbar-height-controls,66px) + 18px) !important;
        }
        .oo-titles .panel > .group.flex > .combo-dataview { transform:translateY(-9px); }
        .toolbar:not(.folded).oo-titles .panel > .group {
            position:relative; height:calc(var(--toolbar-group-height,52px) + 18px);
            padding-bottom:18px; box-sizing:border-box;
        }
        .oo-titles .panel > .separator.long:not(.invisible) {
            height:calc(var(--toolbar-group-height,52px) + 16px); background-color:rgba(123,135,152,.32);
        }
        .oo-titles .panel > .group > .oo-group-label {
            position:absolute; display:block; bottom:0; left:5px; right:0;
            text-align:center; color:#5B6475; font-size:11px; line-height:18px; height:18px;
            text-overflow:ellipsis; overflow:hidden; white-space:nowrap; pointer-events:none;
        }
        .oo-titles .panel > .group > .oo-group-label.oo-pair { right:-34px; }
        .oo-titles .panel > .group > .oo-group-label.oo-slides { right:-50px; }
        .oo-titles .panel > .group > .oo-launch {
            position:absolute; right:1px; bottom:1px; padding:0; margin:0;
            width:14px; height:14px; min-width:0; border:0; border-radius:3px;
            cursor:pointer; display:grid; place-items:center; color:#6B7280 !important; background:transparent;
        }
        .theme-type-dark .oo-titles .group > :is(.oo-launch,.oo-group-label) { color:#9AA4B5 !important; }
        .oo-titles .group > .oo-launch:hover:enabled { color:#374151 !important; background:rgba(119,147,185,.2); }
        .theme-type-dark .oo-titles .group > .oo-launch:hover:enabled { color:white !important; }
        .oo-launch:focus-visible { outline:1px solid currentColor; }
        .oo-launch:disabled { cursor:default; opacity:.45; }
        #toolbar .oo-micro button.btn-toolbar > .caption { display:none; }
        .oo-wide .panel[data-tab=home] .oo-micro,
        .oo-wide .panel[data-tab=home] .oo-micro > .btn-group,
        .oo-wide .panel[data-tab=home] .oo-micro button.btn-toolbar { width:auto; }
        .oo-wide .panel[data-tab=home] .oo-micro button.btn-toolbar {
            display:inline-flex; align-items:center; justify-content:center; padding:0 3px; gap:3px;
        }
        #toolbar .oo-wide .panel[data-tab=home] .oo-micro button.btn-toolbar > .caption {
            display:inline-block; font-size:11px; white-space:nowrap;
        }
        .oo-wide .panel[data-tab=home] .oo-micro button.btn-toolbar > .inner-box-caret { position:static; }
        .oo-titles:not(.oo-wide) #slot-btn-cell-format .inner-box-caption { display:none; }
    `;
    document.head.appendChild(css);

    function paragraph(font) {
        if (!slides) {
            // DocumentHolderExt 负责保存边框状态和 paraApply，并返回正在显示的窗口。
            const dialog = holder.advancedParagraphClick({});
            if (dialog) dialog.setActiveCategory(font ? 3 : 0);
            return;
        }
        // PE 的 onParagraphAdvanced 不返回窗口。按同一控制器的构造参数直接打开原生视图。
        const api = holder.api;
        const elements = api.getSelectedElements() || [];
        for (let i = elements.length - 1; i >= 0; --i) {
            if (elements[i].get_ObjectType() !== Asc.c_oAscTypeSelectElement.Paragraph) continue;
            const dialog = new app.Views.ParagraphSettingsAdvanced({
                api: api, paragraphProps: elements[i].get_ObjectValue(),
                handler: function (result, value) {
                    if (result === 'ok') api.paraApply(value.paragraphProps);
                    holder.editComplete();
                }
            });
            dialog.show();
            dialog.setActiveCategory(font ? 1 : 0);
            return;
        }
    }

    // 以原生控件定位，组在“更多”菜单内时不占用底栏空间。
    const titles = {
        'slot-btn-paste':'剪贴板', 'slot-field-fontname':'字体',
        'slot-btn-replace':sheet ? '查找与选择' : '编辑',
        'slot-btn-pagemargins':'页面设置', 'slot-img-movefrwd':'排列',
        'slot-btn-colorschemas':slides ? '自定义' : '主题', 'slot-btn-instable':'表格',
        'slot-btn-instext':'文本', 'slot-btn-insequation':'符号',
        'slot-field-styles':sheet ? '单元格样式' : slides ? '主题' : '样式',
        'slot-btn-markers':'段落'
    };
    Object.assign(titles, sheet ? {
        'slot-btn-top':'对齐方式', 'slot-btn-formula':'函数与编辑', 'slot-btn-format':'数字',
        'slot-btn-cell-ins':'单元格', 'slot-btn-cell-format':'格式', 'slot-btn-condformat':'条件与套表',
        'slot-btn-insimage':'插图', 'slot-btn-inschart':'图表', 'slot-btn-inshyperlink':'链接',
        'slot-btn-insslicer':'筛选器', 'slot-chk-print-gridlines':'工作表选项',
        'slot-btn-data-from-text':'获取数据', 'slot-btn-data-external-links':'外部链接',
        'slot-btn-custom-sort':'排序和筛选', 'slot-btn-text-column':'数据工具',
        'slot-btn-goal-seek':'预测与求解', 'slot-btn-group':'分级显示'
    } : slides ? {
        'slot-addslide':'幻灯片', 'slot-btn-arrange-shape':'排列', 'slot-btn-inserttable':'表格',
        'slot-btn-inssmartart':'插图与图表', 'slot-btn-insertlink':'链接', 'slot-btn-instextart':'文本与页眉',
        'slot-btn-insertequation':'符号', 'slot-btn-insaudio':'媒体', 'slot-btn-slidesize':'自定义'
    } : {
        'slot-btn-blankpage':'页面', 'slot-btn-insshape':'插图', 'slot-lbl-ind-left':'段落缩进',
        'slot-lbl-space-before':'段间距', 'slot-btn-watermark':'页面背景', 'slot-btn-controls':'内容控件'
    });

    function label(group, name, extra = '') {
        if (!group || group.querySelector(':scope > .oo-group-label')) return;
        const span = document.createElement('span');
        span.className = 'oo-group-label ' + extra;
        span.textContent = name;
        group.appendChild(span);
    }

    const micro = sheet ? {
        'slot-btn-condformat':'条件格式', 'slot-btn-table-tpl':'套用表格',
        'slot-btn-cell-ins':'插入', 'slot-btn-cell-del':'删除', 'slot-btn-clear':'清除'
    } : {'slot-btn-select-all':'全选', [slides ? 'slot-btn-arrange-shape' : 'slot-btn-clearstyle']:slides ? '排列' : '清除格式'};
    micro['slot-btn-replace'] = '查找替换';

    function decorate() {
        for (const tab of bar.querySelectorAll('a[role=tab]')) {
            if (!slides && tab.dataset.tab === 'layout' && tab.textContent.trim() === '布局')
                tab.textContent = '页面布局';
            if (tab.dataset.tab === 'review' && tab.textContent.trim() === '协作')
                tab.textContent = '审阅';
        }
        for (const [id, name] of Object.entries(titles)) {
            const group = byId(id)?.closest('.group');
            label(group, name, id === 'slot-btn-paste' ? 'oo-pair' : id === 'slot-addslide' ? 'oo-slides' : '');
        }
        if (sheet) {
            for (const slot of bar.querySelectorAll('[data-tab=home] .slot-sortdesc'))
                label(slot.closest('.group'), '排序和筛选');
            label(byId('slot-btn-rtl-sheet')?.closest('.group'), '工作表方向');
        } else if (!slides) {
            label(bar.querySelector('[data-tab=ins] .slot-comment')?.closest('.group'), '批注与链接');
            label(bar.querySelector('[data-tab=ins] .slot-headerfooter')?.closest('.group'), '页眉和页脚');
        }
        if (slides) label(bar.querySelector('[data-tab=home] .slot-combo-insertshape'), '绘图');
        for (const [id, name] of Object.entries(micro)) {
            const slot = byId(id);
            const caption = slot?.querySelector('button.btn-toolbar > .caption');
            if (!caption || caption.textContent === name) continue;
            slot.classList.add('oo-micro');
            caption.textContent = name;
        }
    }

    function attach(slot, title, open, disabled) {
        const group = slot?.closest('.group');
        if (!group) return;
        let button = group.querySelector(':scope > .oo-launch');
        if (!button) {
            button = document.createElement('button');
            button.type = 'button';
            button.className = 'oo-launch';
            button.title = title;
            button.setAttribute('aria-label', title);
            button.innerHTML = '<svg width="10" height="10" viewBox="0 0 10 10" aria-hidden="true">' +
                '<path d="M1 6V1H6 M3.6 3.6L9 9 M5 9H9V5" fill="none" stroke="currentColor" ' +
                'stroke-width="1.05" stroke-linecap="round" stroke-linejoin="round"/></svg>';
            button.addEventListener('mousedown', e => e.preventDefault());
            button.addEventListener('click', e => { e.stopPropagation(); open(); });
            group.appendChild(button);
        }
        const off = disabled ?? (!slot.firstElementChild ||
            !!slot.querySelector(':scope > .disabled, :scope > button:disabled, :scope > [aria-disabled=true]'));
        if (button.disabled !== off) button.disabled = off;
    }

    const right = app.getController('RightMenu');
    function launchers() {
        if (sheet) {
            if (toolbar.onCustomNumberFormat)
                attach(byId('slot-btn-format'), '单元格数字格式', () => toolbar.onCustomNumberFormat());
            // 用面板 ID 找到当前版本的 Cell 枚举值，避免硬编码枚举序号。
            const cell = Object.keys(right?._settings || {}).find(k => right._settings[k].panelId === 'id-cell-settings');
            if (cell && right.onRightMenuOpen) {
                const settings = right._settings[cell];
                const open = () => right.onRightMenuOpen(Number(cell));
                const off = !!settings.hidden || settings.btn.isDisabled();
                attach(byId('slot-btn-bold'), '字体 · 单元格设置', open, off);
                attach(byId('slot-btn-top'), '对齐方式 · 单元格设置', open, off);
            }
        } else {
            const selection = slides ? holder.api?.getSelectedElements() || [] : [];
            const selected = type => selection.some(el => el.get_ObjectType() === type);
            const unavailable = slides && !selected(Asc.c_oAscTypeSelectElement.Paragraph);
            if (slides ? app.Views.ParagraphSettingsAdvanced : holder.advancedParagraphClick) {
                attach(byId('slot-btn-bold'), '字体高级设置', () => paragraph(true), unavailable || undefined);
                attach(byId(slides ? 'slot-btn-halign' : 'slot-btn-align-left'), '段落设置',
                    () => paragraph(false), unavailable || undefined);
            }
            if (slides && holder.onShapeAdvanced)
                attach(bar.querySelector('[data-tab=home] .slot-combo-insertshape'), '形状高级设置',
                    () => holder.onShapeAdvanced(), !selected(Asc.c_oAscTypeSelectElement.Shape));
            if (slides && toolbar.onSlideSize)
                attach(byId('slot-btn-slidesize'), '幻灯片大小', () => toolbar.onSlideSize(null, {value: 'advanced'}));
        }
        if (!slides && toolbar.onPageMarginsSelect)
            attach(byId('slot-btn-pagemargins'), '页面设置', () => toolbar.onPageMarginsSelect(null, {value: 'advanced'}));
    }

    // 原生纵向布局同时管理工具栏、编辑区和状态栏，不能只改工具栏的 CSS 高度。
    function refresh() {
        decorate();
        launchers();
        const layout = viewport.viewport?.vlayout;
        const item = layout?.getItem('toolbar');
        if (!item) return;
        const expanded = !bar.classList.contains('folded');
        const wide = expanded && !window.__openOfficeDocked && bar.clientWidth >= (sheet ? 1500 : 1330);
        const changed = expanded !== bar.classList.contains('oo-titles') || wide !== bar.classList.contains('oo-wide');
        bar.classList.toggle('oo-titles', expanded);
        bar.classList.toggle('oo-wide', wide);
        // 主题切换会重置原生高度。以当前页签和控件区的实际尺寸为准，避免反复累加。
        const expandedHeight = bar.offsetHeight;
        if (expanded && expandedHeight > 60 && item.height !== expandedHeight) {
            item.height = expandedHeight;
            layout.doLayout();
        } else if (!changed) return;
        window.dispatchEvent(new Event('resize'));
        app.getController('Main')?.onResize?.();
        toolbar.onResize?.();
        toolbar.toolbar?.onResize?.();
    }

    function ignoreKey(e) {
        return e.defaultPrevented || e.repeat || e.isComposing || e.metaKey ||
            (e.target.id !== 'area_id' && e.target.closest?.('input,textarea,[contenteditable=true]')) ||
            document.querySelector('.modals-mask:not(.hidden),.asc-window.modal:not(.hidden)')?.offsetWidth;
    }
    // 缩略图获得焦点时 SDK 会吞掉 F5，却不启动放映。仅放映键在捕获阶段处理。
    if (slides && toolbar.onPreview) window.addEventListener('keydown', e => {
        if (e.key !== 'F5' || e.ctrlKey || e.altKey || ignoreKey(e) || bar.classList.contains('masked')) return;
        e.preventDefault();
        e.stopPropagation();
        if (e.shiftKey) toolbar.onPreview(toolbar.api.getCurrentPage(), false, true);
        else toolbar.onPreview(0, false, false);
    }, true);

    // 在原生快捷键处理后兜底，不接管 Ctrl+1 或 Ctrl+Shift+L。
    window.addEventListener('keydown', e => {
        if (ignoreKey(e)) return;
        if (sheet && e.altKey && !e.ctrlKey && !e.shiftKey && e.code === 'Equal') {
            const sum = byId('slot-btn-formula')?.querySelector('button:not(.dropdown-toggle)');
            if (sum && !sum.disabled) { e.preventDefault(); sum.click(); }
        } else if (e.ctrlKey && !e.shiftKey && !e.altKey) {
            const left = app.getController('LeftMenu');
            if (e.code === 'KeyH' && toolbar.onReplace) { e.preventDefault(); toolbar.onReplace(); }
            if (e.code === 'KeyF' && left?.onShortcut) { e.preventDefault(); left.onShortcut('search'); }
        }
    });

    let queued = false;
    function schedule() {
        if (queued) return;
        queued = true;
        requestAnimationFrame(() => { queued = false; refresh(); });
    }
    const observer = new MutationObserver(schedule);
    observer.observe(bar,
        {childList:true, subtree:true, attributes:true, attributeFilter:['class','disabled','aria-disabled']});
    observer.observe(bar.parentElement, {attributes:true, attributeFilter:['class','style']});
    observer.observe(document.body, {attributes:true, attributeFilter:['class']});
    const sizeObserver = new ResizeObserver(schedule);
    sizeObserver.observe(bar);
    window.addEventListener('resize', schedule);
    window.__openOfficeRibbon = observer;
    if (slides) holder.api?.asc_registerCallback?.('asc_onFocusObject', schedule);
    refresh();
})();
