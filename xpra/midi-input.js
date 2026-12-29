(() => {
  function mount(bar) {
    const toggle = document.createElement('button');
    toggle.type = 'button';
    toggle.className = 'tm-collab-button';
    toggle.textContent = 'MIDI Input';
    bar.insertBefore(toggle, bar.querySelector('#audio'));

    const dialog = document.createElement('dialog');
    dialog.className = 'tm-recording-input';
    dialog.setAttribute('aria-label', 'MIDI Input');
    dialog.innerHTML = `
      <h2>MIDI Input</h2>
      <button type="button" data-allow>Find MIDI devices</button>
      <label>Device <select data-device disabled></select></label>
      <label>Output channel <select data-channel><option value="">Use device channel</option></select></label>
      <p role="status">Connect a MIDI controller to this computer.</p>
      <button type="button" data-connect disabled>Connect MIDI</button>
      <button type="button" data-stop disabled>Disconnect</button>
      <form method="dialog"><button>Close</button></form>`;
    document.body.append(dialog);
    const allow = dialog.querySelector('[data-allow]');
    const device = dialog.querySelector('[data-device]');
    const channel = dialog.querySelector('[data-channel]');
    const status = dialog.querySelector('[role=status]');
    const connect = dialog.querySelector('[data-connect]');
    const disconnect = dialog.querySelector('[data-stop]');
    for (let i = 1; i <= 16; i++) channel.add(new Option(String(i), String(i)));
    let access, input, socket, timer;
    const systemMessages = new Set([0xf2, 0xf3, 0xf6, 0xf8, 0xfa, 0xfb, 0xfc]);

    function listDevices() {
      const selected = device.value;
      const inputs = [...(access?.inputs.values() || [])].filter(port => port.state === 'connected');
      device.replaceChildren(...inputs.map(port => new Option(port.name || 'MIDI controller', port.id)));
      if (inputs.some(port => port.id === selected)) device.value = selected;
      device.disabled = connect.disabled = Boolean(socket) || !inputs.length;
      if (!socket) status.textContent = inputs.length ? 'Choose a controller.' : 'No MIDI controllers found.';
    }

    function send({data}) {
      if (socket?.readyState !== WebSocket.OPEN || !data?.length) return;
      if (data[0] >= 0xf0 && !systemMessages.has(data[0])) return;
      if (socket.bufferedAmount > 1024) {
        stop('The connection could not keep up with MIDI.');
        return;
      }
      if (channel.value && data[0] < 0xf0) data = Uint8Array.of((data[0] & 0xf0) | (Number(channel.value) - 1), ...data.subarray(1));
      socket.send(data);
    }

    function stop(message) {
      clearTimeout(timer);
      const port = input;
      input = null;
      port?.removeEventListener('midimessage', send);
      port?.close().catch(() => {});
      const current = socket;
      socket = null;
      if (current) {
        current.onclose = null;
        current.close();
      }
      toggle.textContent = 'MIDI Input';
      disconnect.disabled = true;
      allow.disabled = false;
      channel.disabled = false;
      listDevices();
      status.textContent = message;
    }

    toggle.addEventListener('click', () => dialog.showModal());
    disconnect.addEventListener('click', () => stop('MIDI disconnected.'));
    window.addEventListener('pagehide', () => stop('MIDI disconnected.'));
    allow.addEventListener('click', async () => {
      if (!navigator.requestMIDIAccess) {
        status.textContent = 'This browser cannot access MIDI devices. Try Chrome.';
        return;
      }
      allow.disabled = true;
      try {
        if (!access) {
          access = await navigator.requestMIDIAccess({sysex: false});
          access.addEventListener('statechange', () => {
            if (input?.state === 'disconnected') stop('The MIDI controller was disconnected.');
            else listDevices();
          });
        }
        listDevices();
      } catch {
        status.textContent = 'MIDI permission was denied or is unavailable.';
      } finally {
        allow.disabled = false;
      }
    });

    connect.addEventListener('click', () => {
      const selected = access?.inputs.get(device.value);
      if (socket || selected?.state !== 'connected') return;
      const url = new URL('/temporaman/midi-input', location.href);
      url.protocol = location.protocol === 'https:' ? 'wss:' : 'ws:';
      const current = socket = new WebSocket(url);
      input = selected;
      allow.disabled = device.disabled = connect.disabled = channel.disabled = true;
      disconnect.disabled = false;
      status.textContent = 'Connecting MIDI…';
      timer = setTimeout(() => stop('The MIDI connection timed out.'), 7000);
      current.onmessage = async ({data}) => {
        if (socket !== current || data !== 'ready') return;
        try {
          await selected.open();
        } catch {
          if (socket === current) stop('The MIDI controller could not be opened.');
          return;
        }
        if (socket !== current) return;
        clearTimeout(timer);
        selected.addEventListener('midimessage', send);
        toggle.textContent = 'MIDI connected';
        status.textContent = `${input.name || 'MIDI controller'} is connected to the Browser MIDI port.`;
      };
      current.onclose = ({code, reason}) => {
        if (socket === current) stop(code === 1013 || code === 1008 ? reason : 'MIDI connection closed.');
      };
    });
  }

  window.TemporamanMidiInput = {mount};
})();
