(() => {
  function mount({bar, iframe, toggleListening, isListening}) {
    const button = document.createElement('button');
    button.type = 'button';
    button.className = 'tm-toolbar-button';
    button.textContent = 'Hide';
    button.title = 'Hide workspace (Alt+Shift+H)';
    bar.firstElementChild.after(button);

    const style = document.createElement('style');
    style.textContent = `
      .tm-cover-active body > :not(#tm-work-cover) { visibility: hidden !important; }
      #tm-work-cover { position: fixed; inset: 0; z-index: 2147483647; overflow: auto;
        background: #fff; color: #243047; font: 16px system-ui, sans-serif; }
      #tm-work-cover section { max-width: 33rem; margin: min(24vh, 12rem) auto 0;
        padding: 0 1.25rem; text-align: center; }
      #tm-work-cover h1 { margin: 0 0 1.5rem; }
      #tm-work-cover h1 img { display: block; width: 15rem; max-width: 75%; height: auto;
        margin: 0 auto; }
      #tm-work-cover input { box-sizing: border-box; width: 100%; padding: .75rem; font: inherit;
        color: inherit; background: #fff; border: 1px solid #a8b2c1; border-radius: .375rem; }
      #tm-work-cover .search-actions { display: flex; flex-wrap: wrap; justify-content: center;
        gap: .5rem; margin-top: .9rem; }
      #tm-work-cover button { padding: .625rem 1rem; font: inherit; cursor: pointer;
        color: #fff; background: #244871; border: 0; border-radius: .375rem; }
      #tm-work-cover button[type="button"] { color: #243047; background: #eef2f7; }
    `;
    document.head.append(style);
    const cover = document.createElement('main');
    cover.id = 'tm-work-cover';
    cover.hidden = true;
    cover.innerHTML = '<section><h1><img src="/temporaman/temporaman-work-cover-logo.png"'
      + ' alt="Google" width="544" height="184"></h1><form>'
      + '<input type="search" aria-label="Search the web" autocomplete="off">'
      + '<div class="search-actions"><button type="submit">Search</button>'
      + '<button type="button" aria-pressed="false">I’m Feeling Lucky</button></div></form></section>';
    document.body.append(cover);
    const search = cover.querySelector('input');
    const lucky = cover.querySelector('button[type="button"]');
    function syncListening() {
      lucky.setAttribute('aria-pressed', String(isListening()));
    }
    lucky.addEventListener('click', () => {
      toggleListening();
      syncListening();
    });

    function setCovered(hiding) {
      if (cover.hidden === !hiding) return;
      document.documentElement.classList.toggle('tm-cover-active', hiding);
      cover.hidden = !hiding;
      if (hiding) {
        syncListening();
        if (!document.hidden && document.hasFocus()) search.focus();
      } else {
        search.value = '';
        button.focus();
      }
    }
    button.addEventListener('click', () => setCovered(true));
    cover.querySelector('form').addEventListener('submit', (event) => {
      event.preventDefault();
      setCovered(false);
    });
    function coverIfHidden() {
      if (document.hidden) setCovered(true);
    }
    document.addEventListener('visibilitychange', coverIfHidden);
    window.addEventListener('blur', () => {
      // Wait for the focus transition so a click inside the desktop frame keeps it open.
      window.setTimeout(() => {
        if (!document.hasFocus()) setCovered(true);
      }, 0);
    });
    coverIfHidden();

    function shortcut(event) {
      const hotkey = event.altKey && event.shiftKey && event.code === 'KeyH';
      if (!hotkey && (cover.hidden || event.key !== 'Escape')) return;
      event.preventDefault();
      event.stopImmediatePropagation();
      if (event.type === 'keydown' && !event.repeat) setCovered(cover.hidden);
    }
    function bindShortcuts(target) {
      target.addEventListener('keydown', shortcut, true);
      target.addEventListener('keyup', shortcut, true);
    }
    bindShortcuts(window);
    function bindFrame() {
      try {
        if (iframe.contentWindow) bindShortcuts(iframe.contentWindow);
      } catch (_) {
        // The toolbar shortcut is still available if the frame is inaccessible.
      }
    }
    iframe.addEventListener('load', bindFrame);
    bindFrame();
  }
  window.TemporamanWorkView = {mount};
})();
