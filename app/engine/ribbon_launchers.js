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

    let eyeEnabled = false, spotlightEnabled = false;
    const eyeLayer = document.createElement('div');
    eyeLayer.id = 'oo-eye-layer';
    eyeLayer.style.cssText = 'position:fixed;pointer-events:none;background:rgba(161,196,159,.22);mix-blend-mode:multiply;z-index:90;display:none';
    document.body.appendChild(eyeLayer);
    function workspaceRect() { return document.querySelector('#editor_sdk')?.getBoundingClientRect(); }
    function placeEye() {
        const r = workspaceRect(); if (!r) return;
        Object.assign(eyeLayer.style,{left:r.left+'px',top:r.top+'px',width:r.width+'px',height:r.height+'px'});
    }
    function toggleEye() { eyeEnabled = !eyeEnabled;placeEye();eyeLayer.style.display=eyeEnabled?'block':'none'; }
    window.addEventListener('resize',placeEye);
    const spotRow = document.createElement('div'), spotColumn = document.createElement('div');
    for (const layer of [spotRow,spotColumn]) { layer.style.cssText='position:fixed;pointer-events:none;background:rgba(213,176,53,.17);z-index:89;display:none';document.body.appendChild(layer); }
    function updateSpotlight() {
        if (!spotlightEnabled) return;
        const api = (window.Asc&&window.Asc.editor)||window.editor;
        const view = api?.wb?.getWorksheet?.();
        const selection = view?.model?.selectionRange?.getLast?.();
        const r = workspaceRect();
        const cell = selection && view.getCellCoord?.(selection.c1,selection.r1);
        if (!r || !cell) return;
        const left=cell.asc_getX?.(), top=cell.asc_getY?.(), width=cell.asc_getWidth?.(), height=cell.asc_getHeight?.();
        if (![left,top,width,height].every(Number.isFinite)) return;
        Object.assign(spotRow.style,{display:'block',left:r.left+'px',top:(r.top+top)+'px',width:r.width+'px',height:height+'px'});
        Object.assign(spotColumn.style,{display:'block',left:(r.left+left)+'px',top:r.top+'px',width:width+'px',height:r.height+'px'});
    }
    function toggleSpotlight() { spotlightEnabled=!spotlightEnabled;for(const l of [spotRow,spotColumn])l.style.display='none';updateSpotlight(); }
    if (sheet) { toolbar.api?.asc_registerCallback?.('asc_onSelectionChanged',updateSpotlight);window.addEventListener('resize',updateSpotlight); }
    window.addEventListener('keydown', e => {
        if (ignoreKey(e)) return;
        if (!sheet && !slides && e.ctrlKey && !e.altKey && !e.shiftKey && e.code === 'KeyD') {
            e.preventDefault(); e.stopImmediatePropagation(); paragraph(true); return;
        }
        let action = null;
        if (e.key === 'F1') action='shortcuts';
        if (e.ctrlKey && e.shiftKey && !e.altKey && e.code === 'KeyA') action='toggleAssistant';
        if (e.altKey && !e.ctrlKey && e.code === 'KeyT') { e.preventDefault();e.stopImmediatePropagation();byId('toolbox')?.click();return; }
        if (e.ctrlKey && e.shiftKey && e.code === 'KeyE') action='long';
        if (action) { e.preventDefault(); e.stopImmediatePropagation();window.AscDesktopEditor.execCommand('openoffice:toolbox',JSON.stringify({action})); }
    }, true);

    function toolbox() {
        const ribbon = toolbar.toolbar;
        const view = bar.querySelector('a[data-tab=view]')?.parentElement;
        if (!view || !ribbon?.$panels || bar.querySelector('a[data-tab=toolbox]')) return;
        const tab = document.createElement('li');
        tab.className = 'ribtab';
        tab.innerHTML = '<a role="tab" id="toolbox" data-tab="toolbox" data-title="工具箱">工具箱</a>';
        view.after(tab);
        const panel = document.createElement('section');
        panel.className = 'panel oo-tools';
        panel.dataset.tab = 'toolbox';
        panel.setAttribute('role','tabpanel');
        panel.setAttribute('aria-labelledby','toolbox');
        bar.querySelector('.box-panels').append(panel);
        ribbon.$tabs = ribbon.$tabs.add(tab);
        ribbon.$panels = ribbon.$panels.add(panel);
        const groups = [
            ['PDF 工具','#d85a50',[
                ['convert','PDF 转 Office','M5 4h13l-3-3m3 3-3 3M19 20H6l3 3m-3-3 3-3M4 9v6h2a3 3 0 0 0 0-6H4m8 0v6m4 0V9h5m-5 3h4'],
                ['merge','PDF 合并','M3 3h10v5M3 3v14h4M10 10h11v12H10zM13 16h5m-2.5-2.5v5'],
                ['extract','PDF 拆分','M4 9V3h16v6M4 15v6h16v-6M2 12h3m3 0h3m3 0h3m3 0h2'],
                ['rotate','旋转删页','M4 9V4m0 5h5M4 9a9 9 0 1 1-1 6M10 9h5v7h-5z'],
                ['encrypt','PDF 加解密','M5 10h14v11H5zM8 10V7a4 4 0 0 1 8 0v3m-4 4v3']]],
            ['图片与长图','#3586cc',[
                ['long','输出长图','M5 2h14v20H5zM5 11l4-4 5 5 5-4M5 18l6-5 8 6'],
                ['pages','逐页高清图','M3 5h18v14H3zM4 17l5-6 4 4 3-3 5 5M16 8v1'],
                ['image','PDF 转图片','M4 17H2V3h13v3M7 9h15v12H7zM8 19l5-5 3 3 2-2 4 4']]],
            ['批量与瘦身','#169983',[
                ['batch','批量转换','M2 6l10-4 10 4-10 5zM2 12l10 5 10-5M2 17l10 5 10-5'],
                ['slim','文档瘦身','M3 3l6 6M4 9h5V4m12 17-6-6m0 5v-5h5M3 15v6h6M15 3h6v6'],
                ['diff','文档对比','M3 4h7v16H3zM14 4h7v16h-7zM5 9h3m8 5h3m-1.5-1.5v3']]],
            ['效率工具','#8c76d0',sheet ? [
                ['dataClean','数据清洗','M3 4h18l-7 8v7l-4 2v-9zM16 16l2 2 4-5'],
                ['eye','护眼模式','M2 12q10-14 20 0q-10 14-20 0M9 12a3 3 0 1 0 6 0a3 3 0 1 0-6 0'],
                ['spotlight','聚光灯','M12 2v20M2 12h20'],
                ['duplicate','标出重复值','M3 4h18v16H3zM3 9h18M3 15h18M12 4v16M6 12h3m6 5h3'],
                ['combine','合并工作表','M3 4h18v6H3zM3 14h18v6H3zM9 4v6m0 4v6']] : slides ?
                [['font','统一字体','M3 19 9 4l6 15M5 14h8m3-4h6m-3 0v9'],
                 ['pages','导出全页图','M3 5h18v14H3zM4 17l5-6 4 4 3-3 5 5M16 8v1'],
                 ['slim','压缩演示图片','M3 3l6 6M4 9h5V4m12 17-6-6m0 5v-5h5M3 15v6h6M15 3h6v6']] : [
                ['wordStats','字数统计','M4 20V9m6 11V4m6 16v-7M2 20h20'],
                ['eye','护眼模式','M2 12q10-14 20 0q-10 14-20 0M9 12a3 3 0 1 0 6 0a3 3 0 1 0-6 0'],
                ['chinese','简繁互转','M3 4h18M12 2v3M6 7q3 9 12 13M18 7Q15 16 4 20'],
                ['cleanup','智能整理','M3 20 16 7l3 3L6 23zM5 2v6m-3-3h6m10 10v6m-3-3h6m-3-17v3'],
                ['watermark','水印/去水印','M12 2Q5 11 5 15a7 7 0 0 0 14 0Q19 11 12 2M9 15q0 3 3 3']]],
            ['快捷键','#64748b', [['shortcuts','快捷键速查表','M3 5h18v14H3zM6 9h2m2 0h2m2 0h2M6 13h12']]],
            ['免费模板','#3884ca',[['templates','免费模板中心','M3 3h7v8H3zM14 3h7v5h-7zM3 15h7v6H3zM14 12h7v9h-7z']]]
        ];
        for (const [title,color,items] of groups) {
            if (panel.childElementCount) panel.insertAdjacentHTML('beforeend','<div class="separator long"></div>');
            const group = document.createElement('div');
            group.className = 'group';
            for (const [action,text,path] of items) {
                const b = document.createElement('button');
                b.className = 'btn btn-toolbar';
                b.type = 'button';
                b.dataset.action = action;
                b.innerHTML = '<svg width="26" height="26" viewBox="0 0 24 24" fill="none" stroke="'+color+
                    '" stroke-linecap="round" stroke-linejoin="round" stroke-width="1.65"><path d="'+path+'"/></svg><span>'+text+'</span>';
                b.onclick = () => {
                    if (action === 'eye') { toggleEye(); b.setAttribute('aria-pressed', String(eyeEnabled)); return; }
                    if (action === 'spotlight') { toggleSpotlight(); b.setAttribute('aria-pressed', String(spotlightEnabled)); return; }
                    window.AscDesktopEditor.execCommand("openoffice:toolbox", JSON.stringify({action}));
                };
                group.appendChild(b);
            }
            label(group,title);
            panel.appendChild(group);
        }
        css.textContent += `
            .oo-tools .group button.btn { display:inline-flex; flex-direction:column; align-items:center;
                justify-content:center; gap:4px; padding:2px clamp(4px,.75vw,14px); height:52px; width:auto;
                font-size:12px; color:var(--text-normal); border-radius:4px; vertical-align:top; }
            .oo-tools .group button:hover { background:var(--highlight-button-hover,rgba(123,135,152,.18)); }
            .oo-tools .group { white-space:nowrap; display:inline-grid!important;
                grid-auto-flow:column; grid-template-rows:26px 26px; column-gap:1px; row-gap:1px; }
            .oo-tools .group button.btn { flex-direction:row; justify-content:flex-start;
                padding:2px 8px; gap:5px; height:25px; font-size:12px; }
            .oo-tools .group button svg { width:18px; height:18px; flex-shrink:0; }
            #toolbar .toolbar.oo-toolbox-active .panel.static { display:none!important; }
            #toolbar .toolbar .panel.oo-tools.active {
                display:flex!important; flex-wrap:nowrap; max-width:calc(100vw - 32px);
                overflow-x:auto; overflow-y:hidden; align-items:center;
            }
            #toolbar .oo-tools.active > * { flex-shrink:0; }
            .oo-tools::-webkit-scrollbar { height:4px; }
            .oo-tools::-webkit-scrollbar-thumb { background:#8995a8; }
        `;
    }
    toolbox();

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
        bar.classList.toggle('oo-toolbox-active', !!bar.querySelector('.oo-tools.active'));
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
