(() => {


  function desktopView(iframe, cursorLayer, blocker, bar, touchLayout, fullscreenTouchModes, queueCursor) {
    const viewport = document.createElement('div');
    viewport.className = 'tm-desktop-viewport';
    const layer = document.createElement('div');
    layer.className = 'tm-desktop-layer';
    iframe.before(viewport);
    viewport.append(layer);
    layer.append(iframe, cursorLayer, blocker);

    function makeButton(label) {
      const button = document.createElement('button');
      button.className = 'tm-collab-button';
      button.type = 'button';
      button.textContent = label;
      return button;
    }
    const focusButton = makeButton('Focus window');
    focusButton.classList.add('tm-focus-window');
    focusButton.hidden = !touchLayout;
    const fullscreenButton = makeButton('Full screen');
    fullscreenButton.classList.add('tm-fullscreen-button');
    fullscreenButton.setAttribute('aria-pressed', 'false');
    bar.append(fullscreenButton);
    const actions = document.createElement('div');
    actions.className = 'tm-focus-actions';
    actions.id = 'tm-fullscreen-actions';
    const fitButton = makeButton('Fit');
    const fillButton = makeButton('Fill');
    const keyboardButton = makeButton('Keyboard');
    keyboardButton.hidden = !touchLayout;
    const touchButton = makeButton('Direct touch');
    touchButton.hidden = !fullscreenTouchModes || navigator.maxTouchPoints === 0;
    touchButton.title = 'Switch between direct touch and trackpad';
    touchButton.setAttribute('aria-pressed', 'false');
    const localCursor = document.createElement('span');
    localCursor.className = 'tm-trackpad-cursor';
    localCursor.textContent = '➤';
    localCursor.setAttribute('aria-hidden', 'true');
    localCursor.hidden = true;
    layer.append(localCursor);
    const exitButton = makeButton('Exit full screen');
    exitButton.classList.add('tm-exit-fullscreen');
    const controlsButton = makeButton('⋯');
    controlsButton.classList.add('tm-focus-controls-toggle');
    controlsButton.setAttribute('aria-controls', actions.id);
    actions.append(focusButton, fitButton, fillButton, touchButton, keyboardButton, exitButton);
    viewport.append(actions, controlsButton);

    let scale = 1, left = 0, top = 0;
    let gesture, consumed = false, frameDocument;
    let fullscreenMode, focusSession, focusTimer, windowRect;
    let fill = false, viewZoom = 1, panX = .5, panY = .5, camera;
    let nativeFocus = false;
    let trackpad = false, finger, pointer;
    const historyKey = 'temporamanWindowFocus';
    const root = document.documentElement;
    function sourceRegion(rect, width, height) {
      if (!rect) return {x:0, y:0, width, height};
      const regions = [rect, ...(rect.popups || [])].filter(r => r && r.width > 0 && r.height > 0);
      const x = Math.max(0, Math.min(...regions.map(r => r.x)));
      const y = Math.max(0, Math.min(...regions.map(r => r.y)));
      const right = Math.min(width, Math.max(...regions.map(r => r.x + r.width)));
      const bottom = Math.min(height, Math.max(...regions.map(r => r.y + r.height)));
      return right > x && bottom > y ? {x, y, width:right-x, height:bottom-y} : {x:0,y:0,width,height};
    }
    function position(nextScale, nextLeft, nextTop) {
      scale = nextScale;
      left = Math.max(viewport.clientWidth * (1 - scale), Math.min(0, nextLeft));
      top = Math.max(viewport.clientHeight * (1 - scale), Math.min(0, nextTop));
      layer.style.transform = scale === 1 ? '' : `translate(${left}px,${top}px) scale(${scale})`;
    }

    function fitWindow(rect) {
      const canvas = frameDocument?.querySelector('#noVNC_container canvas');
      if (touchLayout && fullscreenMode && canvas?.width && canvas.height) {
        // Keep the phone's local VNC viewport in framebuffer coordinates.
        // Rotation/keyboard changes then affect only this camera, not the Linux desktop.
        const width = `${canvas.width}px`, height = `${canvas.height}px`;
        if (layer.style.width !== width || layer.style.height !== height) {
          layer.style.width = width;
          layer.style.height = height;
          requestAnimationFrame(() => { if (fullscreenMode) fitWindow(windowRect); });
        }
      }
      const image = canvas?.getBoundingClientRect();
      if (!canvas?.width || !canvas.height || !image.width || !image.height) {
        camera = undefined;
        layer.style.clipPath = '';
        position(scale, left, top);
        return;
      }
      const factorX = image.width / canvas.width;
      const factorY = image.height / canvas.height;
      const region = sourceRegion(rect, canvas.width, canvas.height);
      const x = image.left + region.x * factorX;
      const y = image.top + region.y * factorY;
      const right = x + region.width * factorX;
      const bottom = y + region.height * factorY;
      const width = right - x, height = bottom - y;
      if (width <= 0 || height <= 0) return fitWindow(null);

      const zoomX = viewport.clientWidth / width, zoomY = viewport.clientHeight / height;
      const base = fill ? Math.max(zoomX, zoomY) : Math.min(zoomX, zoomY);
      const zoom = base * viewZoom;
      const gapX = viewport.clientWidth - width * zoom, gapY = viewport.clientHeight - height * zoom;
      const centeredX = (gapX < 0 ? gapX * panX : gapX / 2) - x * zoom;
      const centeredY = (gapY < 0 ? gapY * panY : gapY / 2) - y * zoom;
      layer.style.clipPath = `inset(${y}px ${layer.clientWidth - right}px ${layer.clientHeight - bottom}px ${x}px)`;
      layer.style.transform = `translate(${centeredX}px,${centeredY}px) scale(${zoom})`;
      camera = {x,y,width,height,base,zoom,left:centeredX,top:centeredY};
      fitButton.setAttribute('aria-pressed', String(!fill && viewZoom === 1));
      fillButton.setAttribute('aria-pressed', String(fill && viewZoom === 1));
    }

    async function followWindow(session) {
      if (!document.hidden) {
        try {
          const request = new AbortController();
          const abort = () => request.abort();
          session.signal.addEventListener('abort', abort, {once:true});
          const timeout = window.setTimeout(abort, 2500);
          let response, rect;
          try {
            response = await fetch('/temporaman/active-window', {cache:'no-store', signal:request.signal});
            rect = response.ok ? await response.json() : null;
          }
          finally {clearTimeout(timeout);session.signal.removeEventListener('abort', abort);}
          if (focusSession !== session) return;
          if (response.ok) {
            if (windowRect?.id && rect?.id && windowRect.id !== rect.id) {
              viewZoom = 1;panX = panY = .5;fill = false;
            }
            windowRect = rect;
          }
        } catch (_) {
          if (focusSession !== session) return;
          // Keep the last usable view during a transient connection failure.
        }
        fitWindow(windowRect);
      }
      if (focusSession === session)
        focusTimer = window.setTimeout(() => followWindow(session), 500);
    }

    function fullscreenElement() {
      return document.fullscreenElement || document.webkitFullscreenElement;
    }

    function exitNativeFullscreen() {
      if (fullscreenElement() !== root) return;
      if (document.exitFullscreen) document.exitFullscreen().catch(() => {});
      else document.webkitExitFullscreen?.();
    }

    function showControls(visible) {
      actions.hidden = !visible;
      controlsButton.setAttribute('aria-expanded', String(visible));
      const label = visible ? 'Hide fullscreen controls' : 'Show fullscreen controls';
      controlsButton.setAttribute('aria-label', label);
      controlsButton.title = label;
    }

    function setFullscreenView(mode) {
      focusSession?.abort();
      focusSession = undefined;
      window.clearTimeout(focusTimer);
      windowRect = undefined;
      fullscreenMode = mode;
      finger = pointer = undefined;
      localCursor.hidden = true;
      gesture = undefined;
      consumed = false;
      fill = false;
      viewZoom = 1;
      panX = panY = .5;
      fitButton.hidden = !touchLayout;
      fillButton.hidden = !touchLayout;
      focusButton.textContent = mode === 'window' ? 'Show desktop' : 'Focus window';
      showControls(!(touchLayout && mode === 'window'));
      fitWindow(null);
      if (mode === 'window') {
        focusSession = new AbortController();
        followWindow(focusSession);
      }
    }

    function startFullscreen(mode, requestFullscreen) {
      if (fullscreenMode) return;
      // Preserve the noVNC iframe dimensions so fullscreen only changes this viewer.
      layer.style.width = `${layer.clientWidth}px`;
      layer.style.height = `${layer.clientHeight}px`;
      document.body.classList.add('tm-workspace-fullscreen');
      frameDocument?.documentElement.classList.add('tm-workspace-fullscreen');
      fullscreenButton.setAttribute('aria-pressed', 'true');
      setFullscreenView(mode);
      if (requestFullscreen) {
        try {
          const request = root.requestFullscreen
            ? root.requestFullscreen({navigationUI:'hide'}) : root.webkitRequestFullscreen?.();
          request?.then(() => {
            if (!fullscreenMode) exitNativeFullscreen();
          }).catch(() => {});
        } catch (_) {}
      }
    }

    function stopFullscreen(goBack) {
      if (!fullscreenMode) return;
      focusSession?.abort();
      fullscreenMode = focusSession = undefined;
      nativeFocus = false;
      window.clearTimeout(focusTimer);
      windowRect = gesture = undefined;
      finger = pointer = undefined;
      localCursor.hidden = true;
      consumed = false;
      document.body.classList.remove('tm-workspace-fullscreen');
      frameDocument?.documentElement.classList.remove('tm-workspace-fullscreen');
      fullscreenButton.setAttribute('aria-pressed', 'false');
      layer.style.width = layer.style.height = layer.style.clipPath = '';
      position(scale, left, top);
      exitNativeFullscreen();
      if (goBack && history.state?.[historyKey]) history.back();
    }

    function enterFullscreen() {
      history.pushState({...history.state, [historyKey]:'desktop'}, '');
      startFullscreen('desktop', true);
    }
    function restoreFullscreen() {
      const savedMode = history.state?.[historyKey];
      if (savedMode) {
        const wantsWindow = savedMode === 'window' || savedMode === true;
        startFullscreen(wantsWindow && touchLayout ? 'window' : 'desktop', false);
      } else {
        stopFullscreen(false);
      }
    }
    focusButton.addEventListener('click', () => {
      const mode = fullscreenMode === 'window' ? 'desktop' : 'window';
      history.replaceState({...history.state, [historyKey]:mode}, '');
      setFullscreenView(mode);
    });
    fullscreenButton.addEventListener('click', enterFullscreen);
    exitButton.addEventListener('click', () => stopFullscreen(true));
    controlsButton.addEventListener('click', () => showControls(actions.hidden));
    touchButton.addEventListener('click', () => {
      trackpad = !trackpad;
      touchButton.textContent = trackpad ? 'Trackpad' : 'Direct touch';
      touchButton.setAttribute('aria-pressed', String(trackpad));
      finger = pointer = undefined;
      localCursor.hidden = true;
      if (touchLayout) showControls(false);
    });
    fitButton.addEventListener('click', () => {
      fill = false;
      viewZoom = 1;
      panX = panY = .5;
      fitWindow(windowRect);
      if (touchLayout) showControls(false);
    });
    fillButton.addEventListener('click', () => {
      fill = true;
      viewZoom = 1;
      panX = panY = .5;
      fitWindow(windowRect);
      if (touchLayout) showControls(false);
    });
    keyboardButton.addEventListener('click', () => {
      showControls(false);
      frameDocument?.getElementById('noVNC_keyboard_button')?.click();
    });
    window.addEventListener('popstate', restoreFullscreen);
    function onFullscreenChange() {
      if (!fullscreenMode) return;
      if (fullscreenElement() === root) nativeFocus = true;
      else if (nativeFocus) {
        stopFullscreen(true);
        return;
      }
      fitWindow(windowRect);
    }
    document.addEventListener('fullscreenchange', onFullscreenChange);
    document.addEventListener('webkitfullscreenchange', onFullscreenChange);
    document.addEventListener('keydown', event => {
      if (event.key === 'Escape' && fullscreenMode) stopFullscreen(true);
    });
    restoreFullscreen();

    function track(event, framed) {
      if (event.touches.length < 2) {
        gesture = undefined;
        if (event.type === 'touchstart') consumed = false;
        return;
      }
      if (event.touches.length !== 2) return;
      const [a, b] = Array.from(event.touches);
      const viewportRect = viewport.getBoundingClientRect();
      const origin = framed ? iframe.getBoundingClientRect() : {left:0, top:0};
      const factor = framed ? origin.width / iframe.clientWidth : 1;
      const x = origin.left + (a.clientX + b.clientX) * factor / 2 - viewportRect.left;
      const y = origin.top + (a.clientY + b.clientY) * factor / 2 - viewportRect.top;
      const distance = Math.hypot(a.clientX - b.clientX, a.clientY - b.clientY) * factor;
      if (fullscreenMode) {
        if (!touchLayout || !camera || !distance) return;
        if (!gesture) gesture = {distance, viewZoom, anchorX:(x-camera.left)/camera.zoom,
          anchorY:(y-camera.top)/camera.zoom};
        consumed = true;
        if (event.cancelable) event.preventDefault();
        viewZoom = Math.max(1, Math.min(8, gesture.viewZoom * distance / gesture.distance));
        const nextZoom = camera.base * viewZoom;
        const gapX = viewport.clientWidth - camera.width * nextZoom;
        const gapY = viewport.clientHeight - camera.height * nextZoom;
        panX = gapX < 0 ? Math.max(0, Math.min(1, (x - gesture.anchorX * nextZoom + camera.x * nextZoom) / gapX)) : .5;
        panY = gapY < 0 ? Math.max(0, Math.min(1, (y - gesture.anchorY * nextZoom + camera.y * nextZoom) / gapY)) : .5;
        fitWindow(windowRect);
        return;
      }
      if (!gesture) {
        consumed = false;
        if (distance) gesture = {x, y, distance, scale, left, top};
        return;
      }
      const stretch = Math.abs(distance - gesture.distance);
      const travel = Math.hypot(x - gesture.x, y - gesture.y);
      if (!consumed && (gesture.scale > 1 ? Math.max(stretch, travel) < 5 :
        stretch < 8 || stretch <= travel)) return;
      consumed = true;
      if (event.cancelable) event.preventDefault();
      const nextScale = Math.max(1, Math.min(4, gesture.scale * distance / gesture.distance));
      const ratio = nextScale / gesture.scale;
      position(nextScale, x - (gesture.x - gesture.left) * ratio, y - (gesture.y - gesture.top) * ratio);
    }

    function bindTouch(target, framed) {
      for (const name of ['touchstart', 'touchmove', 'touchend', 'touchcancel'])
        target.addEventListener(name, event => {
          track(event, framed);
          if (framed && fullscreenMode && trackpad) moveTrackpad(event);
        }, {capture:true, passive:false});
    }

    function moveTrackpad(event) {
      const canvas = frameDocument.querySelector('#noVNC_container canvas');
      if (!canvas || event.target !== canvas) return;
      if (event.cancelable) event.preventDefault();
      event.stopImmediatePropagation();
      if (event.touches.length > 1 || event.type === 'touchcancel') {
        finger = undefined;
        return;
      }
      if (event.type !== 'touchstart' && !finger) return;
      const view = frameDocument.defaultView;
      const frameBox = iframe.getBoundingClientRect(), screenBox = viewport.getBoundingClientRect();
      const zoom = frameBox.width / iframe.clientWidth;
      if (!zoom) return;
      const box = canvas.getBoundingClientRect();
      const xFactor = box.width / canvas.width, yFactor = box.height / canvas.height;
      const rect = fullscreenMode === 'window' ? sourceRegion(windowRect,canvas.width,canvas.height) : null;
      const minX = Math.max(box.left, (screenBox.left - frameBox.left) / zoom,
        rect ? box.left + rect.x * xFactor : box.left);
      const maxX = Math.min(box.right, (screenBox.right - frameBox.left) / zoom,
        rect ? box.left + (rect.x + rect.width) * xFactor : box.right) - 1;
      const minY = Math.max(box.top, (screenBox.top - frameBox.top) / zoom,
        rect ? box.top + rect.y * yFactor : box.top);
      const maxY = Math.min(box.bottom, (screenBox.bottom - frameBox.top) / zoom,
        rect ? box.top + (rect.y + rect.height) * yFactor : box.bottom) - 1;
      if (!(minX <= maxX && minY <= maxY)) return;
      if (!pointer) pointer = {x:(minX + maxX) / 2, y:(minY + maxY) / 2};
      const dispatch = (type, buttons) => canvas.dispatchEvent(new view.MouseEvent(type, {
        bubbles:true, cancelable:true, clientX:pointer.x, clientY:pointer.y, button:0, buttons,
      }));
      const touch = event.touches[0];
      if (event.type === 'touchstart') {
        finger = {x:touch.clientX, y:touch.clientY, distance:0, time:performance.now()};
      } else if (event.type === 'touchmove' && finger) {
        const dx = touch.clientX - finger.x, dy = touch.clientY - finger.y;
        finger.distance += Math.hypot(dx, dy) * zoom;
        finger.x = touch.clientX;
        finger.y = touch.clientY;
        pointer.x += dx;
        pointer.y += dy;
      }
      pointer.x = Math.min(maxX, Math.max(minX, pointer.x));
      pointer.y = Math.min(maxY, Math.max(minY, pointer.y));
      localCursor.style.transform = `translate(${pointer.x}px,${pointer.y}px) rotate(-130deg)`;
      localCursor.hidden = false;
      dispatch('mousemove', 0);
      queueCursor(pointer.x / view.innerWidth, pointer.y / view.innerHeight);
      if (event.type === 'touchend') {
        if (finger && finger.distance < 7 && performance.now() - finger.time < 500) {
          dispatch('mousedown', 1);
          dispatch('mouseup', 0);
        }
        finger = undefined;
      }
    }
    if (touchLayout || !touchButton.hidden) bindTouch(blocker, false);
    function resizeViewer() {
      gesture = undefined;
      if (touchLayout) {
        root.style.setProperty('--tm-view-height', `${window.visualViewport?.height || innerHeight}px`);
        root.style.setProperty('--tm-view-top', `${window.visualViewport?.offsetTop || 0}px`);
      }
      if (fullscreenMode) fitWindow(windowRect);
      else position(scale, left, top);
    }
    window.addEventListener('resize', resizeViewer);
    if (touchLayout && window.visualViewport) {
      window.visualViewport.addEventListener('resize', resizeViewer);
      window.visualViewport.addEventListener('scroll', resizeViewer);
    }
    resizeViewer();
    return doc => {
      frameDocument = doc;
      const style = doc.createElement('style');
      style.textContent = '.tm-workspace-fullscreen #noVNC_control_bar_anchor { display: none !important; } #noVNC_keyboardinput { font-size:16px; }';
      doc.head.append(style);
      doc.documentElement.classList.toggle('tm-workspace-fullscreen', Boolean(fullscreenMode));
      if (fullscreenMode) fitWindow(windowRect);
      if (!touchLayout && touchButton.hidden) return;
      bindTouch(doc, true);
      let watchingCanvas;
      const observeCanvas = () => {
        const canvas = doc.querySelector('#noVNC_container canvas');
        if (!canvas || watchingCanvas === canvas) return;
        watchingCanvas = canvas;
        new ResizeObserver(() => {if (fullscreenMode) fitWindow(windowRect);}).observe(canvas);
        new MutationObserver(() => {if (fullscreenMode) fitWindow(windowRect);}).observe(canvas,{attributes:true,attributeFilter:['width','height']});
      };
      observeCanvas();
      new MutationObserver(observeCanvas).observe(doc.body,{childList:true,subtree:true});
      for (const name of ['gesturestart', 'gesturemove', 'gestureend']) {
        doc.addEventListener(name, event => {
          const type = event.detail?.type;
          if ((fullscreenMode && trackpad) || type === 'pinch' ||
              (consumed && (type === 'twodrag' || type === 'twotap')))
            event.stopPropagation();
        }, true);
      }
    };
  }

  function mount({iframe, bar, exclusiveControl = true, fullscreenTouchModes = false}) {
    if (!iframe || !bar || document.querySelector('.tm-panel')) return;
    const mobileControls = navigator.maxTouchPoints > 0 &&
      (matchMedia('(pointer: coarse)').matches || navigator.userAgentData?.mobile ||
       /Android|iPhone|iPad/.test(navigator.userAgent));
    const touchLayout = mobileControls || (navigator.maxTouchPoints > 0 && matchMedia('(max-width: 600px)').matches);
    document.body.classList.add('tm-workspace');
    document.body.classList.toggle('tm-touch-layout', touchLayout);
    bar.classList.add('tm-toolbar');
    iframe.classList.add('tm-workspace-frame');

    let nickname = localStorage.getItem('temporaman_nickname') || `Guest ${Math.floor(100 + Math.random() * 900)}`;
    let color = localStorage.getItem('temporaman_color') || `hsl(${Math.floor(Math.random() * 360)} 72% 55%)`;
    if (!color.startsWith('#')) {
      const canvas = document.createElement('canvas').getContext('2d');
      canvas.fillStyle = color;
      color = canvas.fillStyle;
    }
    let socket, ownId, controllerId = null, users = [], cursorPending = null, cursorFrame = 0;
    let pendingRequester = null, lastControlRequest = 0;
    const cursors = new Map();

    const toggle = document.createElement('button');
    toggle.className = 'tm-collab-button tm-chat-toggle';
    toggle.type = 'button';
    toggle.textContent = 'Chat';
    toggle.setAttribute('aria-controls', 'tm-chat-panel');
    const control = document.createElement('button');
    control.className = 'tm-collab-button';
    control.type = 'button';
    control.textContent = 'Take control';
    const paste = document.createElement('button');
    paste.className = 'tm-collab-button';
    paste.type = 'button';
    paste.textContent = 'Paste';
    paste.title = 'Paste copied text into the focused studio field';
    paste.disabled = true;
    const filesButton = document.createElement('button');
    filesButton.className = 'tm-collab-button tm-files-toggle';
    filesButton.type = 'button';
    filesButton.textContent = 'Files →';
    filesButton.title = 'Save a Temporaman file to this computer';
    const controlStatus = document.createElement('span');
    controlStatus.className = 'tm-control-status';
    controlStatus.textContent = 'Control: nobody';
    bar.insertBefore(toggle, bar.children[1] || null);
    bar.insertBefore(controlStatus, toggle.nextSibling);
    bar.insertBefore(control, controlStatus.nextSibling);
    bar.insertBefore(paste, control.nextSibling);
    bar.insertBefore(filesButton, paste.nextSibling);
    if (!exclusiveControl) {
      control.style.display = 'none';
      controlStatus.style.display = 'none';
      paste.disabled = false;
    }

    const panel = document.createElement('aside');
    panel.id = 'tm-chat-panel';
    panel.className = 'tm-panel';
    panel.innerHTML = `
      <div class="tm-panel-head"><div class="tm-panel-title"><h2>Chat</h2>
        <button class="tm-collab-button tm-chat-close" type="button" aria-label="Close chat">Close</button>
      </div><div class="tm-profile">
        <input class="tm-nickname" type="text" maxlength="24" aria-label="Nickname">
        <input class="tm-color" type="color" aria-label="Cursor color">
        <button class="tm-save" type="button">Set</button>
      </div></div>
      <div class="tm-users"></div>
      <div class="tm-messages" aria-live="polite"></div>
      <form class="tm-chat-form"><input maxlength="500" autocomplete="off" aria-label="Chat message"><button class="tm-send">Send</button></form>`;
    document.body.append(panel);
    const uploadPrompt = 'Choose a file from this device. Audio limit 10 MB, other files 64 MB.';
    const uploadDialog = document.createElement('div');
    uploadDialog.className = 'tm-upload-dialog';
    uploadDialog.innerHTML = `<div class="tm-upload-card" role="dialog" aria-modal="true" aria-labelledby="tm-upload-title">
      <h2 id="tm-upload-title">Upload a file</h2>
      <p class="tm-upload-status">${uploadPrompt}</p>
      <input class="tm-upload-file" id="tm-upload-file" type="file">
      <div class="tm-upload-actions"><label class="tm-upload-choose" for="tm-upload-file">Choose file</label><button class="tm-upload-cancel" type="button">Cancel</button></div>
    </div>`;
    document.body.append(uploadDialog);
    const downloadDialog = document.createElement('div');
    downloadDialog.className = 'tm-download-dialog';
    downloadDialog.innerHTML = `<div class="tm-download-card" role="dialog" aria-modal="true" aria-labelledby="tm-download-title">
      <div class="tm-download-head"><h2 id="tm-download-title">Save a file to this computer</h2><button class="tm-download-close" type="button">Close</button></div>
      <p class="tm-download-note">Exports are shown first, followed by imported source files.</p>
      <div class="tm-download-files"><div class="tm-download-empty">Loading files…</div></div>
    </div>`;
    document.body.append(downloadDialog);
    const controlDialog = document.createElement('div');
    controlDialog.className = 'tm-control-dialog';
    controlDialog.innerHTML = `<h2>Someone wants control</h2>
      <p><span class="tm-control-requester"></span> is trying to use the studio. Hand control over?</p>
      <div class="tm-control-actions"><button class="tm-control-grant" type="button">Hand over control</button><button class="tm-control-keep" type="button">Keep control</button></div>`;
    document.body.append(controlDialog);
    const cursorLayer = document.createElement('div');
    cursorLayer.className = 'tm-cursor-layer';
    const blocker = document.createElement('div');
    blocker.className = 'tm-input-blocker';
    document.body.append(cursorLayer, blocker);
    blocker.style.display = exclusiveControl ? 'block' : 'none';
    const attachDesktopView = desktopView(iframe, cursorLayer, blocker, bar, touchLayout, fullscreenTouchModes, queueCursor);

    const nicknameInput = panel.querySelector('.tm-nickname');
    const colorInput = panel.querySelector('.tm-color');
    const usersBox = panel.querySelector('.tm-users');
    const messages = panel.querySelector('.tm-messages');
    let followLatest = true;
    let chatScrollExtent = 0;
    function scrollChatToLatest() {
      if (!messages.clientHeight) return;
      chatScrollExtent = messages.scrollHeight - messages.clientHeight;
      if (followLatest) messages.scrollTop = chatScrollExtent;
    }
    function rememberChatPosition() {
      if (!messages.clientHeight) return;
      const extent = messages.scrollHeight - messages.clientHeight;
      if (extent === chatScrollExtent) followLatest = extent - messages.scrollTop <= 2;
      else scrollChatToLatest();
    }
    messages.addEventListener('scroll', rememberChatPosition);
    new ResizeObserver(scrollChatToLatest).observe(messages);
    const chatForm = panel.querySelector('.tm-chat-form');
    const chatInput = chatForm.querySelector('input');
    const uploadInput = uploadDialog.querySelector('.tm-upload-file');
    const uploadStatus = uploadDialog.querySelector('.tm-upload-status');
    const uploadChoose = uploadDialog.querySelector('.tm-upload-choose');
    const downloadFiles = downloadDialog.querySelector('.tm-download-files');
    nicknameInput.value = nickname;
    colorInput.value = color;

    function send(message) {
      if (socket && socket.readyState === WebSocket.OPEN) socket.send(JSON.stringify(message));
    }
    function requestControl() {
      if (!controllerId) {
        send({type:'control', action:'take'});
        return;
      }
      if (controllerId === ownId) return;
      const now = Date.now();
      if (now - lastControlRequest < 1500) return;
      lastControlRequest = now;
      send({type:'control', action:'request'});
      const owner = users.find(user => user.id === controllerId);
      controlStatus.textContent = `Asked ${owner ? owner.nickname : 'controller'} for control…`;
    }
    function showControlRequest(requester) {
      pendingRequester = requester;
      const name = controlDialog.querySelector('.tm-control-requester');
      name.textContent = requester.nickname;
      controlDialog.classList.add('tm-open');
    }
    function answerControlRequest(action) {
      if (!pendingRequester) return;
      send({type:'control', action, target:pendingRequester.id});
      pendingRequester = null;
      controlDialog.classList.remove('tm-open');
    }
    controlDialog.querySelector('.tm-control-grant').addEventListener('click', () => answerControlRequest('grant'));
    controlDialog.querySelector('.tm-control-keep').addEventListener('click', () => answerControlRequest('deny'));
    function showUploadDialog() {
      uploadStatus.textContent = uploadPrompt;
      uploadChoose.classList.remove('tm-disabled');
      uploadDialog.classList.add('tm-open');
    }
    function formatBytes(size) {
      if (size < 1024) return `${size} B`;
      if (size < 1048576) return `${(size / 1024).toFixed(1)} KB`;
      return `${(size / 1048576).toFixed(1)} MB`;
    }
    async function showDownloadDialog() {
      downloadDialog.classList.add('tm-open');
      downloadFiles.innerHTML = '<div class="tm-download-empty">Loading files…</div>';
      try {
        const response = await fetch('/temporaman/files', {cache:'no-store'});
        if (!response.ok) throw new Error('file list unavailable');
        const payload = await response.json();
        downloadFiles.replaceChildren();
        if (!payload.files.length) {
          downloadFiles.innerHTML = '<div class="tm-download-empty">There are no files to download yet.</div>';
          return;
        }
        for (const area of ['exports', 'imports']) {
          const files = payload.files.filter(file => file.area === area);
          if (!files.length) continue;
          const section = document.createElement('div');
          section.className = 'tm-download-section';
          section.textContent = area;
          downloadFiles.append(section);
          files.forEach(file => {
            const row = document.createElement('div');
            row.className = 'tm-download-row';
            const name = document.createElement('span');
            name.className = 'tm-download-name';
            name.textContent = file.name;
            name.title = file.name;
            const meta = document.createElement('span');
            meta.className = 'tm-download-meta';
            meta.textContent = formatBytes(file.size);
            const save = document.createElement('a');
            save.className = 'tm-download-save';
            save.textContent = 'Save to computer';
            save.href = `/temporaman/download?area=${encodeURIComponent(file.area)}&name=${encodeURIComponent(file.name)}`;
            row.append(name, meta, save);
            downloadFiles.append(row);
          });
        }
      } catch (_) {
        downloadFiles.innerHTML = '<div class="tm-download-empty">Could not load files. Try again.</div>';
      }
    }
    downloadDialog.querySelector('.tm-download-close').addEventListener('click', () => downloadDialog.classList.remove('tm-open'));
    filesButton.addEventListener('click', showDownloadDialog);
    uploadDialog.querySelector('.tm-upload-cancel').addEventListener('click', () => uploadDialog.classList.remove('tm-open'));
    uploadInput.addEventListener('change', async () => {
      const file = uploadInput.files[0];
      if (!file) return;
      if (file.size > 64 * 1024 * 1024) {
        uploadStatus.textContent = 'That file is larger than 64 MB.';
        uploadInput.value = '';
        return;
      }
      uploadChoose.classList.add('tm-disabled');
      uploadStatus.textContent = `Uploading ${file.name}…`;
      const form = new FormData();
      form.append('sample', file);
      try {
        const response = await fetch('/temporaman/upload', {
          method:'POST', body:form, headers:{Accept:'application/json'},
        });
        if (response.status !== 204) {
          uploadStatus.textContent = response.redirected
            ? 'Sign in again to upload files.'
            : response.headers.get('Content-Type')?.startsWith('text/plain')
              ? await response.text()
              : 'Upload failed. Please try again.';
          return;
        }
        uploadStatus.textContent = 'Uploaded to Imports.';
      } catch (_) {
        uploadStatus.textContent = 'Upload failed. Please try again.';
      } finally {
        uploadInput.value = '';
        uploadChoose.classList.remove('tm-disabled');
      }
    });
    function renderPresence() {
      usersBox.replaceChildren();
      users.forEach(user => {
        const item = document.createElement('span');
        item.className = 'tm-user';
        const dot = document.createElement('span');
        dot.className = 'tm-dot';
        dot.style.background = user.color;
        const name = document.createElement('span');
        name.textContent = user.nickname;
        item.append(dot, name);
        if (exclusiveControl && user.id === controllerId) {
          const badge = document.createElement('span');
          badge.className = 'tm-controller-badge';
          badge.textContent = 'control';
          item.append(badge);
        }
        usersBox.append(item);
      });
      toggle.textContent = `Chat (${users.length})`;
      const controller = users.find(user => user.id === controllerId);
      if (!exclusiveControl) {
        controllerId = null;
        control.style.display = 'none';
        controlStatus.style.display = 'none';
        paste.disabled = false;
        blocker.style.display = 'none';
        controlDialog.classList.remove('tm-open');
        return;
      }
      control.classList.toggle('tm-control-self', controllerId === ownId);
      if (!controllerId) {
        control.disabled = false;
        control.textContent = 'Take exclusive control';
        controlStatus.textContent = 'Control: open — everyone can interact';
      } else if (controllerId === ownId) {
        control.disabled = false;
        control.textContent = 'Release control';
        controlStatus.textContent = `Control: ${controller ? controller.nickname : nickname} (you)`;
      } else {
        control.disabled = false;
        control.textContent = `Ask ${controller ? controller.nickname : 'controller'}`;
        controlStatus.textContent = `Control: ${controller ? controller.nickname : 'someone'}`;
      }
      paste.disabled = Boolean(controllerId && controllerId !== ownId);
      blocker.style.display = controllerId && controllerId !== ownId ? 'block' : 'none';
      if (controllerId !== ownId) {
        pendingRequester = null;
        controlDialog.classList.remove('tm-open');
      }
      if (blocker.style.display === 'block') {
        iframe.blur();
        document.body.tabIndex = -1;
        document.body.focus();
      }
    }
    function addMessage(message) {
      const row = document.createElement('div');
      row.className = 'tm-message';
      const meta = document.createElement('div');
      meta.className = 'tm-message-meta';
      const name = document.createElement('span');
      name.className = 'tm-message-name';
      row.style.borderLeftColor = message.color;
      name.textContent = message.nickname;
      const time = document.createElement('span');
      time.textContent = ` · ${new Date(message.time * 1000).toLocaleTimeString([], {hour:'2-digit', minute:'2-digit'})}`;
      const body = document.createElement('div');
      body.className = 'tm-message-body';
      body.textContent = message.text;
      meta.append(name, time);
      row.append(meta, body);
      messages.append(row);
    }
    function renderCursor(message) {
      let cursor = cursors.get(message.id);
      if (!cursor) {
        cursor = document.createElement('div');
        cursor.className = 'tm-cursor';
        cursor.innerHTML = '<div class="tm-cursor-shape"></div><div class="tm-cursor-label"></div>';
        cursorLayer.append(cursor);
        cursors.set(message.id, cursor);
      }
      cursor.style.setProperty('--cursor-color', message.color);
      cursor.querySelector('.tm-cursor-label').textContent = message.nickname;
      cursor.style.display = message.visible ? 'block' : 'none';
      cursor.style.transform = `translate(${message.x * cursorLayer.clientWidth}px,${message.y * cursorLayer.clientHeight}px)`;
    }
    function queueCursor(x, y, visible = true) {
      cursorPending = {type:'cursor', x:Math.max(0,Math.min(1,x)), y:Math.max(0,Math.min(1,y)), visible};
      if (!cursorFrame) cursorFrame = requestAnimationFrame(() => {
        send(cursorPending);
        cursorPending = null;
        cursorFrame = 0;
      });
    }
    function pointerFromFrame(event) {
      const frameWindow = iframe.contentWindow;
      queueCursor(event.clientX / frameWindow.innerWidth, event.clientY / frameWindow.innerHeight);
    }
    const attachedFrames = new WeakSet();
    function attachFrameEvents() {
      try {
        const doc = iframe.contentDocument;
        if (!doc || attachedFrames.has(doc)) return;
        attachedFrames.add(doc);
        attachDesktopView(doc);
        doc.addEventListener('pointermove', pointerFromFrame, true);
        doc.addEventListener('pointerleave', () => send({type:'cursor', x:0, y:0, visible:false}), true);
      } catch (_) {}
    }
    async function pasteIntoStudio() {
      if (controllerId && controllerId !== ownId) return;
      let text;
      try {
        text = await navigator.clipboard.readText();
      } catch (_) {
        text = window.prompt('Paste text or a link here:');
      }
      if (!text) return;
      if (text.length > 65536) {
        window.alert('Clipboard text is too large. Temporaman can paste up to 64 KB at once.');
        return;
      }
      try {
        const doc = iframe.contentDocument;
        const clipboard = doc.getElementById('noVNC_clipboard_text');
        const canvas = doc.querySelector('#noVNC_container > div > canvas');
        if (!clipboard || !canvas) throw new Error('studio is not ready');
        clipboard.value = text;
        clipboard.dispatchEvent(new Event('change', {bubbles:true}));
        paste.textContent = 'Pasting…';
        window.setTimeout(() => {
          canvas.focus();
          const key = (type, value, code, ctrlKey) => canvas.dispatchEvent(new KeyboardEvent(type, {
            key:value, code, ctrlKey, bubbles:true, cancelable:true,
          }));
          key('keydown', 'Control', 'ControlLeft', true);
          key('keydown', 'v', 'KeyV', true);
          key('keyup', 'v', 'KeyV', true);
          key('keyup', 'Control', 'ControlLeft', false);
          paste.textContent = 'Pasted';
          window.setTimeout(() => { paste.textContent = 'Paste'; }, 1200);
        }, 250);
      } catch (error) {
        console.error('Temporaman paste failed:', error);
        paste.textContent = 'Paste failed';
        window.setTimeout(() => { paste.textContent = 'Paste'; }, 1800);
      }
    }
    blocker.addEventListener('pointermove', event => {
      const rect = blocker.getBoundingClientRect();
      queueCursor((event.clientX - rect.left) / rect.width, (event.clientY - rect.top) / rect.height);
    });
    blocker.addEventListener('pointerdown', event => {
      event.preventDefault();
      requestControl();
    });
    blocker.addEventListener('pointerleave', () => send({type:'cursor', x:0, y:0, visible:false}));
    iframe.addEventListener('load', attachFrameEvents);
    let desktopStarted = false;
    let desktopUrl;
    if (iframe.dataset.src) {
      const url = new URL(iframe.dataset.src, location.href);
      if (touchLayout) url.searchParams.set('resize', 'scale');
      desktopUrl = url;
    }
    function startDesktop() {
      if (!desktopStarted && desktopUrl) {
        desktopStarted = true;
        iframe.src = desktopUrl;
      }
    }
    startDesktop();
    try {
      if (iframe.contentDocument && iframe.contentDocument.readyState !== 'loading') attachFrameEvents();
    } catch (_) {}

    function connect() {
      const scheme = location.protocol === 'https:' ? 'wss:' : 'ws:';
      socket = new WebSocket(`${scheme}//${location.host}/temporaman/collab`);
      socket.onopen = () => send({type:'join', nickname, color});
      socket.onmessage = event => {
        const message = JSON.parse(event.data);
        if (message.type === 'welcome') {
          ownId = message.id;
          followLatest = true;
          messages.replaceChildren();
          message.history.forEach(addMessage);
          scrollChatToLatest();
        } else if (message.type === 'presence') {
          users = message.users;
          controllerId = message.controller;
          const active = new Set(users.map(user => user.id));
          for (const [id, cursor] of cursors) if (!active.has(id)) { cursor.remove(); cursors.delete(id); }
          renderPresence();
        } else if (message.type === 'chat') {
          rememberChatPosition();
          addMessage(message);
          scrollChatToLatest();
        }
        else if (message.type === 'cursor') renderCursor(message);
        else if (message.type === 'upload_request' && (controllerId === ownId || !exclusiveControl)) showUploadDialog();
        else if (message.type === 'download_request') showDownloadDialog();
        else if (message.type === 'control_request' && controllerId === ownId) showControlRequest(message.requester);
        else if (message.type === 'control_response') {
          window.setTimeout(() => {
            controlStatus.textContent = message.accepted
              ? `${message.nickname} handed control to you`
              : `${message.nickname} kept control`;
          }, 0);
          window.setTimeout(renderPresence, 2500);
        }
      };
      socket.onclose = () => setTimeout(connect, 1500);
    }
    connect();

    function setChatOpen(open) {
      panel.classList.toggle('tm-open', open);
      document.body.classList.toggle('tm-chat-open', open);
      toggle.setAttribute('aria-expanded', String(open));
      if (open) {
        followLatest = true;
        scrollChatToLatest();
      }
    }
    setChatOpen(!touchLayout);
    toggle.addEventListener('click', () => {
      const open = !panel.classList.contains('tm-open');
      setChatOpen(open);
      if (open && !touchLayout) chatInput.focus({preventScroll: true});
    });
    panel.querySelector('.tm-chat-close').addEventListener('click', () => {
      setChatOpen(false);
      toggle.focus({preventScroll: true});
    });
    panel.querySelector('.tm-save').addEventListener('click', () => {
      nickname = nicknameInput.value.trim().slice(0, 24) || nickname;
      color = colorInput.value;
      nicknameInput.value = nickname;
      localStorage.setItem('temporaman_nickname', nickname);
      localStorage.setItem('temporaman_color', color);
      send({type:'profile', nickname, color});
    });
    chatForm.addEventListener('submit', event => {
      event.preventDefault();
      const text = chatInput.value.trim();
      if (text) send({type:'chat', text});
      chatInput.value = '';
    });
    control.addEventListener('click', () => {
      if (controllerId === ownId) send({type:'control', action:'release'});
      else requestControl();
    });
    paste.addEventListener('click', pasteIntoStudio);

    if (!touchLayout && !localStorage.getItem('temporaman_nickname')) nicknameInput.focus({preventScroll: true});

  }

  window.TemporamanCollab = {mount};
})();
