TempTape automation editing
==========================

Click an FX lane's heading to collapse or expand it. Right-click the heading
for lane settings and range editing. Collapsing only changes its height; the
automation remains active, and the layout is saved in the project.

Click in an expanded lane to add a point, drag a point to change it, or
right-click a point to delete it. Shift-drag (or the Select tool) highlights a
range. Ctrl+C copies it, Ctrl+X cuts it, and Ctrl+V pastes at the playhead into
the active lane for the same effect and parameter. Delete resets that range
to the lane's default value. In Move mode, drag inside a highlighted range to
move its curve. Ctrl+I adds split points at the selection edges or playhead;
Ctrl+D duplicates the selected curve immediately after it. Ctrl+Z undoes edits.
Audio clip edits and automation range edits have separate targets.

Playback still renders automation completely before starting. Render results
are reused through unchanged FX stages, including between playback and export.
Collapsing lanes, track names, mute/solo and track volume do not invalidate FX
renders. Cache memory is capped at 96 MiB. Changing source audio invalidates it.

FigLib54's reverb uses the same sparse comb/allpass transfer functions with a
linear-time implementation. Its Moog and 303 filters have optional compiled
float32 mono/stereo kernels; other dtypes retain the Python reference. The
installer builds the kernels with the system C compiler, without fast-math.
There is no realtime playback path or reduction in render quality. Other FX
continue to use their existing implementations and can still take longer.
