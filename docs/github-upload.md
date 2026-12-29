# Getting the repository onto GitHub

Use this checkout or the contents of a source release archive as the repository root. App sources are under `apps/`; shared code is under `libs/`. See [architecture](architecture.md) for the full map.

The repository contains the complete Ubuntu 24.04 installer, web interface,
systemd and Nginx configuration, Audacity PeteShift plug-in, FigSynth2 and
FigLib sources, launchers, validation scripts, and deployment documentation.
The installer downloads Ubuntu packages and pinned third-party application
builds, so the target server requires internet access during installation.

After cloning the repository onto an Ubuntu 24.04 server:

```bash
./scripts/validate-repository.sh
sudo env STUDIO_URL=https://studio.example.com/temporaman/ ./deploy/install.sh
```

Include `/etc/nginx/snippets/temporaman.conf` in the site’s HTTPS nginx server
block and reload nginx. Certificates and unrelated sites are managed separately.

No deployment password, cookie, SSH key, uploaded sample, chat database, or
server backup is included. The installer generates a password when necessary.

This project does not yet declare a repository-wide license. Keep the GitHub
repository private, or choose and add an appropriate project license before
describing it as open source. Bundled third-party material retains its own
license.
