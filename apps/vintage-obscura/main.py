#!/usr/bin/env python3
"""Launch the Vintage Obscura browser using the shared downloader UI."""
from pathlib import Path
import sys
_runtime = next((p / "libs/runtime" if (p / "libs/runtime/temporaman_paths.py").is_file() else p
                 for p in Path(__file__).resolve().parents
                 if (p / "libs/runtime/temporaman_paths.py").is_file() or (p / "temporaman_paths.py").is_file()),
                Path("/usr/local/share/temporaman"))
sys.path.insert(0,str(_runtime))
from temporaman_paths import configure, repository_root
configure(__file__,apps=("vintage-obscura",))

if __name__ == "__main__":
    import importlib.util
    from importlib.machinery import SourceFileLoader
    root=repository_root(__file__)
    source=root / "apps/downloader/main.py" if root else Path("/usr/local/libexec/temporaman-downloader")
    spec=importlib.util.spec_from_file_location("vintage_downloader",source,
        loader=SourceFileLoader("vintage_downloader",str(source)))
    module=importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    app=module.Downloader(vintage=True)
    try:
        from mobile.downloader import attach
        app.mobile=attach(app)
    except ImportError:
        pass
    app.run()
