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

    const css = document.createElement('style');
    css.textContent = [
        '.group.oo-launch-group { padding-right: 18px !important; }',
        '.oo-launch-group > .oo-launch { position:absolute; right:0; bottom:1px; padding:0; margin:0;',
        '  width:16px; height:16px; border:0; border-radius:4px; cursor:pointer; display:grid;',
        '  place-items:center; color:var(--text-normal, inherit); background:transparent; }',
        '.oo-launch-group > .oo-launch:hover { background:rgba(119,147,185,.23); }',
        '.oo-launch-group > .oo-launch:active { background:rgba(119,147,185,.39); }',
        '.oo-launch-group > .oo-launch:focus-visible { outline:1px solid currentColor; }',
        '.oo-launch-group > .oo-launch:disabled { cursor:default; opacity:.45; background:transparent; }'
    ].join('\n');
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

    function attach(id, label, open) {
        const slot = document.getElementById(id);
        const group = slot && slot.closest('.group');
        if (!group) return;
        let button = group.querySelector(':scope > .oo-launch');
        if (!button) {
            group.classList.add('oo-launch-group');
            button = document.createElement('button');
            button.type = 'button';
            button.className = 'oo-launch';
            button.title = label;
            button.setAttribute('aria-label', label);
            button.innerHTML = '<svg width="14" height="14" viewBox="0 0 16 16" aria-hidden="true">' +
                '<path d="M2.5 9V2.5H9 M6 6l7 7 M8 13h5V8" fill="none" stroke="currentColor" ' +
                'stroke-width="1.5" stroke-linecap="round" stroke-linejoin="round"/></svg>';
            button.addEventListener('mousedown', e => e.preventDefault());
            button.addEventListener('click', e => { e.stopPropagation(); open(); });
            group.appendChild(button);
        }
        const disabled = !slot.firstElementChild || !!slot.querySelector('.disabled,button:disabled,[aria-disabled="true"]');
        if (button.disabled !== disabled) button.disabled = disabled;
    }

    function refresh() {
        if (sheet && toolbar.onCustomNumberFormat)
            attach('slot-btn-format', '单元格数字格式', () => toolbar.onCustomNumberFormat());
        if (!sheet && (slides ? app.Views.ParagraphSettingsAdvanced : holder.advancedParagraphClick)) {
            attach('slot-btn-bold', '字体高级设置', () => paragraph(true));
            attach(slides ? 'slot-btn-halign' : 'slot-btn-align-left', '段落设置', () => paragraph(false));
        }
        if (!slides && toolbar.onPageMarginsSelect)
            attach('slot-btn-pagemargins', '页面设置', () => toolbar.onPageMarginsSelect(null, {value: 'advanced'}));
    }

    let queued = false;
    function schedule() {
        if (queued) return;
        queued = true;
        requestAnimationFrame(() => { queued = false; refresh(); });
    }
    const observer = new MutationObserver(schedule);
    observer.observe(document.querySelector('.box-panels')?.parentElement || document.body,
        {childList:true, subtree:true, attributes:true, attributeFilter:['class','disabled','aria-disabled']});
    window.addEventListener('resize', schedule);
    window.__openOfficeRibbon = observer;
    refresh();
})();
