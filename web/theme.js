// LDEVLINK237 — web/theme.js — thème et taille du texte, appliqués avant le premier
// affichage : chargé en tête de page, sans attendre l'application.
(() => {
  const system = matchMedia('(prefers-color-scheme:dark)'), root = document.documentElement;
  const apply = () => {
    const want = localStorage.getItem('ldv.theme'), dark = want === 'dark' || (want !== 'light' && system.matches), scale = +localStorage.getItem('ldv.text') || 100;
    root.dataset.theme = dark ? 'dark' : 'light';
    root.style.fontSize = scale === 100 ? '' : Math.min(150, Math.max(80, scale)) + '%';
    document.querySelector('meta[name=theme-color]').content = dark ? '#211815' : '#ffffff';
    window.chrome?.webview?.postMessage({ t: 'theme', dark }); // barre de titre de l'application Windows.
  };
  window.ldvLook = apply; system.addEventListener('change', apply); addEventListener('storage', apply); apply();
})();
