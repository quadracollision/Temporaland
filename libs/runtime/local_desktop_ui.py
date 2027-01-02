"""Native Applications window shown inside the local nested desktop."""
from pathlib import Path
import subprocess


def applications(workspace):
    import gi
    gi.require_version('Gtk', '3.0')
    from gi.repository import GdkPixbuf, Gtk
    from local_workspace import APPS
    window = Gtk.Window(title='Applications — Temporaland')
    window.set_default_size(670, 490)
    window.connect('destroy', Gtk.main_quit)
    outer = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=8, margin=12)
    window.add(outer)
    scroll = Gtk.ScrolledWindow()
    scroll.set_policy(Gtk.PolicyType.NEVER, Gtk.PolicyType.AUTOMATIC)
    outer.pack_start(scroll, True, True, 0)
    grid = Gtk.Grid(column_spacing=8, row_spacing=8)
    scroll.add(grid)
    status = Gtk.Label(xalign=0, wrap=True)
    def launch(name):
        try:
            workspace.launch(name)
            status.set_text('Opened '+APPS[name][0])
        except (OSError, ValueError, RuntimeError) as error:
            status.set_text(str(error))
    for index, (name, (label, icon, _)) in enumerate((item for item in APPS.items() if item[0] != 'applications')):
        button = Gtk.Button()
        box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=4, margin=8)
        image = Gtk.Image()
        file = workspace.root/'deploy/desktop/icons'/icon
        if file.is_file():
            try:
                image.set_from_pixbuf(GdkPixbuf.Pixbuf.new_from_file_at_scale(str(file), 42, 42, True))
            except Exception:
                image.set_from_icon_name('applications-multimedia', Gtk.IconSize.DIALOG)
        else:
            image.set_from_icon_name(icon, Gtk.IconSize.DIALOG)
        box.pack_start(image, False, False, 0)
        ready = workspace.available(name)
        box.pack_start(Gtk.Label(label=label if ready else label+'\n(not installed)'), False, False, 0)
        button.add(box)
        button.set_size_request(145, 95)
        button.set_sensitive(ready)
        button.connect('clicked', lambda _, app=name: launch(app))
        grid.attach(button, index % 4, index // 4, 1, 1)
    outer.pack_start(status, False, False, 0)
    actions = Gtk.Box(spacing=8)
    outer.pack_start(actions, False, False, 0)
    files = Gtk.Button(label='Workspace files')
    files.connect('clicked', lambda _: launch('files'))
    actions.pack_start(files, False, False, 0)
    connect_button = Gtk.Button(label='Connect to workspace…')
    def connect_existing(_):
        dialog = Gtk.Dialog(title='Connect to workspace', transient_for=window, modal=True)
        dialog.add_buttons('Cancel', Gtk.ResponseType.CANCEL, 'Connect', Gtk.ResponseType.OK)
        entry = Gtk.Entry(margin=12)
        entry.set_placeholder_text('https://your-workspace/temporaman/')
        entry.set_size_request(400, -1)
        dialog.get_content_area().add(entry)
        dialog.show_all()
        if dialog.run() == Gtk.ResponseType.OK:
            try:
                workspace.connect(entry.get_text().strip())
                status.set_text('Opened remote workspace.')
            except (OSError, ValueError, RuntimeError) as error:
                status.set_text(str(error))
        dialog.destroy()
    connect_button.connect('clicked', connect_existing)
    actions.pack_start(connect_button, False, False, 0)
    hosting = Gtk.Button(label='Optional hosting…')
    def explain(_):
        dialog = Gtk.MessageDialog(transient_for=window, modal=True, buttons=Gtk.ButtonsType.CLOSE,
            text='Hosting is optional', secondary_text=(
                'This window runs locally. To install the browser-hosted workspace on an Ubuntu 24.04 machine, use:\n\n'
                'sudo ./temporaland host --url https://your-site/temporaman/\n\n'
                'See docs/local-desktop.md and docs/workspace.md in the source folder. '
                'Local files stay in '+str(workspace.data)+'. Hosting uses its separate server installation.'))
        dialog.run()
        dialog.destroy()
    hosting.connect('clicked', explain)
    actions.pack_end(hosting, False, False, 0)
    window.show_all()
    Gtk.main()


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
