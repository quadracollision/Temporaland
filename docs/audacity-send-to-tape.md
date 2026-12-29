Audacity: Send to Tape
======================

Choose **Tools → Send to Tape**. Enter a clip name and choose Current selection
or Whole project, then choose the destination TempTape track in the same
Append dialog used by the other applications. Audio appends after that track's
last clip. Whole project temporarily selects all tracks and restores your
original track and time selection after export.

The installer adds the Nyquist tool and a systemd path unit. No persistent
Audacity scripting connection is needed. The path unit runs a worker only
when an export is ready; it converts the WAV into a compatible format and
calls the existing `temporatape-send` helper. Canceling the destination dialog
does not send audio. Failed transfers retain their exported WAV in
`~/.local/share/temporatape/audacity-send/`.

Save and reopen Audacity after installation so its Tools menu discovers the
new plug-in. Installation does not close a running Audacity session.
