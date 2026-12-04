/* ==========================================================================
   Real Project Catalog Data (Mirrored verbatim from app/assistant/)
   - ZERO fake user documents, ZERO fake chat history, ZERO fake hardware stats
   - Contains ONLY the real static definitions shipped in the repository:
       1. 9 style packs from app/assistant/style_packs.json
       2. Exact WCAG palette algorithm from app/assistant/document_style.cpp
       3. 3 local models from app/assistant/model_catalog.cpp
       4. Real slash commands from app/assistant/assistant_commands.cpp
   ========================================================================== */

(function (global) {
  'use strict';

  const STYLE_PACKS = [
    {
      id: 'steady-blue',
      name: '稳重蓝',
      description: '深蓝标题、宋体正文、深蓝实色表头，正式稳重',
      prior: 1.0,
      palette: { hue: 215, chroma: 0.6 },
      fonts: { heading: 'Microsoft YaHei', body: 'SimSun' },
      sizes: { title: 22, heading: 16, subheading: 14, body: 12 },
      title: { align: 'center' },
      headings: { rule: true },
      table: { header: 'solid', banded: true }
    },
    {
      id: 'official-classic',
      name: '公文黑白',
      description: '黑体标题、仿宋正文、不用彩色，像正式公文',
      prior: 0.7,
      palette: { hue: 0, chroma: 0 },
      fonts: { heading: 'SimHei', body: 'FangSong' },
      sizes: { title: 22, heading: 16, subheading: 16, body: 16 },
      title: { align: 'center' },
      headings: { rule: false },
      table: { header: 'line', banded: false }
    },
    {
      id: 'slate-minimal',
      name: '简约灰蓝',
      description: '灰蓝标题、等线正文、浅色表头，干净克制',
      prior: 0.9,
      palette: { hue: 210, chroma: 0.2 },
      fonts: { heading: 'Microsoft YaHei', body: 'DengXian' },
      sizes: { title: 20, heading: 15, subheading: 13, body: 11 },
      title: { align: 'left' },
      headings: { rule: true },
      table: { header: 'tint', banded: false }
    },
    {
      id: 'tech-teal',
      name: '科技青',
      description: '青色标题、等线正文、青色实色表头，清爽利落',
      prior: 0.7,
      palette: { hue: 188, chroma: 0.65 },
      fonts: { heading: 'Microsoft YaHei', body: 'DengXian' },
      sizes: { title: 20, heading: 15, subheading: 13, body: 11 },
      title: { align: 'left' },
      headings: { rule: true },
      table: { header: 'solid', banded: true }
    },
    {
      id: 'fresh-green',
      name: '清新绿',
      description: '绿色标题、等线正文、浅绿表头，轻松清新',
      prior: 0.6,
      palette: { hue: 145, chroma: 0.5 },
      fonts: { heading: 'Microsoft YaHei', body: 'DengXian' },
      sizes: { title: 20, heading: 15, subheading: 13, body: 11 },
      title: { align: 'center' },
      headings: { rule: false },
      table: { header: 'tint', banded: true }
    },
    {
      id: 'vivid-orange',
      name: '活力橙',
      description: '橙色标题、等线正文、橙色实色表头，热情有活力',
      prior: 0.5,
      palette: { hue: 24, chroma: 0.75 },
      fonts: { heading: 'Microsoft YaHei', body: 'DengXian' },
      sizes: { title: 22, heading: 15, subheading: 13, body: 11 },
      title: { align: 'center' },
      headings: { rule: true },
      table: { header: 'solid', banded: true }
    },
    {
      id: 'festive-red',
      name: '喜庆红',
      description: '中国红标题、宋体正文、红色实色表头，喜庆隆重',
      prior: 0.3,
      palette: { hue: 2, chroma: 0.8 },
      fonts: { heading: 'SimHei', body: 'SimSun' },
      sizes: { title: 22, heading: 16, subheading: 14, body: 12 },
      title: { align: 'center' },
      headings: { rule: true },
      table: { header: 'solid', banded: true }
    },
    {
      id: 'elegant-purple',
      name: '典雅紫',
      description: '紫色楷体标题、宋体正文、浅紫表头，温和典雅',
      prior: 0.3,
      palette: { hue: 275, chroma: 0.45 },
      fonts: { heading: 'KaiTi', body: 'SimSun' },
      sizes: { title: 22, heading: 16, subheading: 14, body: 12 },
      title: { align: 'center' },
      headings: { rule: false },
      table: { header: 'tint', banded: false }
    },
    {
      id: 'academic-three-line',
      name: '学术三线表',
      description: '黑体标题、宋体正文、三线表，像论文和研究报告',
      prior: 0.4,
      palette: { hue: 30, chroma: 0.25 },
      fonts: { heading: 'SimHei', body: 'SimSun' },
      sizes: { title: 18, heading: 14, subheading: 12, body: 12 },
      title: { align: 'center' },
      headings: { rule: false },
      table: { header: 'line', banded: false }
    }
  ];

  // Exact port of paletteFor() from app/assistant/document_style.cpp
  function clamp(v, lo, hi) {
    return Math.min(hi, Math.max(lo, v));
  }

  function hslToRgb(hue, saturation, lightness) {
    const h = (((hue % 360) + 360) % 360) / 360;
    const s = clamp(saturation, 0, 1);
    const l = clamp(lightness, 0, 1);
    const q = l < 0.5 ? l * (1 + s) : l + s - l * s;
    const p = 2 * l - q;
    const ch = (t) => {
      let x = t;
      if (x < 0) x += 1;
      if (x > 1) x -= 1;
      if (x < 1 / 6) return p + (q - p) * 6 * x;
      if (x < 0.5) return q;
      if (x < 2 / 3) return p + (q - p) * (2 / 3 - x) * 6;
      return p;
    };
    const byte = (v) => Math.round(clamp(v, 0, 1) * 255);
    return { r: byte(ch(h + 1 / 3)), g: byte(ch(h)), b: byte(ch(h - 1 / 3)) };
  }

  function rgbToHex(c) {
    return (
      '#' +
      [c.r, c.g, c.b]
        .map((n) => n.toString(16).padStart(2, '0'))
        .join('')
        .toUpperCase()
    );
  }

  function luminance(c) {
    const lin = (val) => {
      const v = val / 255;
      return v <= 0.03928 ? v / 12.92 : Math.pow((v + 0.055) / 1.055, 2.4);
    };
    return 0.2126 * lin(c.r) + 0.7152 * lin(c.g) + 0.0722 * lin(c.b);
  }

  function contrast(a, b) {
    const la = luminance(a);
    const lb = luminance(b);
    return (Math.max(la, lb) + 0.05) / (Math.min(la, lb) + 0.05);
  }

  function darkUntil(hue, sat, lightness, against, ratio) {
    let l = lightness;
    let c = hslToRgb(hue, sat, l);
    while (contrast(c, against) < ratio && l > 0.02) {
      l -= 0.01;
      c = hslToRgb(hue, sat, l);
    }
    return c;
  }

  function lightUntil(hue, sat, lightness, on, ratio) {
    let l = lightness;
    let c = hslToRgb(hue, sat, l);
    while (contrast(on, c) < ratio && l < 0.995) {
      l += 0.005;
      c = hslToRgb(hue, sat, l);
    }
    return c;
  }

  function paletteFor(hue, chroma) {
    const white = { r: 255, g: 255, b: 255 };
    const text = { r: 0x26, g: 0x26, b: 0x26 };
    const grey = chroma <= 0.001;
    const sat = (base, scale) => (grey ? 0 : clamp(base + scale * chroma, 0, 1));

    const primary = darkUntil(hue, sat(0.15, 0.7), 0.32, white, 7.0);
    const accent = darkUntil(hue, sat(0.2, 0.75), 0.45, white, 4.5);
    const tint = lightUntil(hue, sat(0.25, 0.5), 0.95, text, 12.0);
    let lStrong = 0.86;
    let strong = hslToRgb(hue, sat(0.3, 0.5), lStrong);
    while ((contrast(primary, strong) < 4.5 || contrast(text, strong) < 7.0) && lStrong < 0.995) {
      lStrong += 0.005;
      strong = hslToRgb(hue, sat(0.3, 0.5), lStrong);
    }
    const border = hslToRgb(hue, sat(0.2, 0.4), grey ? 0.65 : 0.72);
    return {
      primary: rgbToHex(primary),
      accent: rgbToHex(accent),
      tint: rgbToHex(tint),
      tintStrong: rgbToHex(strong),
      border: rgbToHex(border),
      text: rgbToHex(text),
      primaryContrast: contrast(primary, white)
    };
  }

  // Real model catalog from app/assistant/model_catalog.cpp
  const LOCAL_MODELS = [
    {
      id: 'qwen3-1.7b',
      title: 'Qwen3 1.7B',
      repo: 'Qwen/Qwen3-1.7B-GGUF',
      file: 'Qwen3-1.7B-Q8_0.gguf',
      gigabytes: 1.8,
      recommended: false,
      note: '最快，适合内存小、没有独立显卡的电脑；写得简单些'
    },
    {
      id: 'qwen3-4b',
      title: 'Qwen3 4B',
      repo: 'Qwen/Qwen3-4B-GGUF',
      file: 'Qwen3-4B-Q4_K_M.gguf',
      gigabytes: 2.5,
      recommended: true,
      note: '快和好的折中，大多数电脑都合适'
    },
    {
      id: 'qwen3-8b',
      title: 'Qwen3 8B',
      repo: 'Qwen/Qwen3-8B-GGUF',
      file: 'Qwen3-8B-Q4_K_M.gguf',
      gigabytes: 5.0,
      recommended: false,
      note: '写得最好，需要 8 GB 左右显存的独立显卡'
    }
  ];

  // Real slash commands from app/assistant/assistant_commands.cpp & assistant_ball.cpp
  const SLASH_COMMANDS = [
    { word: '新对话', usage: '/新对话', description: '开始一个新对话；现在这个留在历史里', takesText: false },
    { word: '历史', usage: '/历史', description: '查看、打开、重命名或删除以前的对话', takesText: false },
    { word: '命令', usage: '/命令', description: '列出当前助手支持的命令', takesText: false },
    { word: '状态', usage: '/状态', description: '查看当前打开文档的真实状态与统计', takesText: false },
    { word: '新建', usage: '/新建 文档', description: '新建空白文档', takesText: true },
    { word: '保存', usage: '/保存', description: '保存当前文档修改', takesText: false },
    { word: '插入', usage: '/插入 文字', description: '把你输入的文字插入到当前文档', takesText: true },
    { word: '选中', usage: '/选中', description: '读取编辑器里当前选中的文字', takesText: false },
    { word: '全文', usage: '/全文', description: '读取当前文档里的真实文字内容', takesText: false },
    { word: '撤销', usage: '/撤销', description: '撤销上一步编辑操作', takesText: false },
    { word: '重做', usage: '/重做', description: '重做上一步被撤销的操作', takesText: false }
  ];

  global.OpenOfficeCatalog = {
    STYLE_PACKS,
    LOCAL_MODELS,
    SLASH_COMMANDS,
    paletteFor
  };
})(window);
