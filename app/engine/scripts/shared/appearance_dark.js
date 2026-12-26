// The editor's own theme machinery (web-apps Common.UI.Themes): going dark remembers the light
// theme in use and picks its dark partner (the modern "White" theme pairs with "Night", the others
// with "Dark"), then turns on the editor's dark document mode; going light restores the remembered
// theme. Display only; the document file is unaffected.
(function(){try{var t=window.Common&&Common.UI&&Common.UI.Themes;if(!t)return;
var current=t.currentThemeId();if(!t.isDarkTheme(current))window.__openOfficeLightTheme=current;
var light=window.__openOfficeLightTheme||current;
t.setTheme(/white/.test(light)?'theme-night':'theme-dark','native');
t.setContentTheme('dark',true);}catch(e){}})();
