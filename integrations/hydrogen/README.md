# Hydrogen exports

The pinned Hydrogen 1.2.2 build uses `tape-export.patch` to add
**Project → Send Song to…** with these destinations:

- **TempTape** uses the existing Tape sender and is shown while Tape is open.
- **TempSamp** sends the rendered song to an empty sample pad.
- **TemporAcid** sends the rendered song to an empty sample channel.

The export renders a stereo WAV, then waits for the shared sender to copy and
import it before removing the temporary render. It opens the destination when
needed and refuses to replace an occupied pad/channel. Sending doesn't change
the user's normal export preferences.

The installer applies this patch to the checksum-verified upstream release and
builds the binary under `/usr/local/libexec/temporaman-hydrogen/`. Runtime
sender overrides are `TEMPORATAPE_SEND` and `TEMP_SUITE_SEND`.
