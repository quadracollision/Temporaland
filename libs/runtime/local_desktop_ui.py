"""Native startup chooser for local and hosted workspaces."""

def startup(workspace):
    """Choose local window, remote workspace, or self-host setup."""
    import json
    import gi
    gi.require_version('Gtk', '3.0')
    from gi.repository import Gtk
    window = Gtk.Window(title='Temporaland')
    window.set_default_size(490, 290)
    window.set_position(Gtk.WindowPosition.CENTER)
    box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=12, margin=20)
    window.add(box)
    box.pack_start(Gtk.Label(label='Temporaland', xalign=0), False, False, 0)
    result = []
    def select(mode, value=None):
        result.append((mode, value))
        window.destroy()
    window.connect('destroy', Gtk.main_quit)
    local = Gtk.Button(label='Open local desktop')
    local.connect('clicked', lambda _: select('desktop'))
    box.pack_start(local, False, False, 0)
    row = Gtk.Box(spacing=8)
    entry = Gtk.Entry()
    entry.set_placeholder_text('https://your-workspace/temporaman/')
    try:
        entry.set_text(json.loads((workspace.data/'connections/last.json').read_text())['url'])
    except (OSError, ValueError, KeyError):
        pass
    row.pack_start(entry, True, True, 0)
    connect = Gtk.Button(label='Connect')
    row.pack_end(connect, False, False, 0)
    box.pack_start(row, False, False, 0)
    status = Gtk.Label(xalign=0, wrap=True)
    def remote(_):
        from urllib.parse import urlparse
        url = entry.get_text().strip()
        try:
            parsed = urlparse(url)
        except ValueError:
            status.set_text('Enter a valid workspace address.')
            return
        if parsed.scheme not in ('https','http') or not parsed.hostname:
            status.set_text('Enter the full address of an existing workspace.')
            return
        try:
            workspace.connect(url)
        except (OSError, ValueError, RuntimeError) as error:
            status.set_text(str(error))
            return
        select('connected', url)
    connect.connect('clicked', remote)
    entry.connect('activate', remote)
    box.pack_start(status, False, False, 0)
    host = Gtk.Button(label='Host your own workspace…')
    def hosting(_):
        dialog = Gtk.MessageDialog(transient_for=window, modal=True, buttons=Gtk.ButtonsType.CLOSE,
            text='Self-host Temporaland', secondary_text=(
                'On your Ubuntu 24.04 server, run:\n\n'
                'sudo ./temporaland host --url https://your-site/temporaman/\n\n'
                'The installer sets up the shared desktop, login, audio and application services. '
                'Configure the HTTPS site using docs/workspace.md. Other people can then use Connect '
                'with your workspace address. Local desktop mode does not require this setup.'))
        dialog.run()
        dialog.destroy()
    host.connect('clicked', hosting)
    box.pack_end(host, False, False, 0)
    window.show_all()
    Gtk.main()
    return result[0] if result else None


def launch_error(message):
    import gi
    gi.require_version('Gtk', '3.0')
    from gi.repository import Gtk
    first, _, details = str(message).partition('\n')
    dialog = Gtk.MessageDialog(modal=True, buttons=Gtk.ButtonsType.CLOSE,
                               message_type=Gtk.MessageType.ERROR,
                               text=first, secondary_text=details)
    dialog.set_title('Temporaland')
    dialog.run()
    dialog.destroy()
