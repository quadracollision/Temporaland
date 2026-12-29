# Shared native runtime

Reusable C audio/sample structures, WAV and sampler codecs, SDL drawing and
input helpers, and the Cython FigLib bridge used by TempSamp and TemporAcid.

`files.c` owns general audio/sampler I/O. `binary_io.h` contains shared binary
primitives. TemporAcid's project format stays in its app's `project.c`.
`figlib_fx.c` and `figlib_bridge.pyx` call the shared FigLib engine directly.
Build rules live in `build-support/native.mk`; app interfaces live under `apps`.
