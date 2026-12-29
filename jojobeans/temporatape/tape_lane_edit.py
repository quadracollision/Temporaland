"""Timeline range edits for automation, independent of the GTK interface."""
import numpy as np


def value_at(lane, tick):
    points = {0: lane.initial, **dict(lane.points)}
    times, values = zip(*sorted(points.items()))
    if lane.smooth:
        value = float(np.interp(tick, times, values))
        return round(value) if lane.integer else value
    return float(values[max(0, np.searchsorted(times, tick, side='right') - 1)])


def slice_points(lane, start, end):
    points = {tick - start: value for tick, value in lane.points if start <= tick <= end}
    points[0], points[end - start] = value_at(lane, start), value_at(lane, end)
    return sorted(points.items())


def replace_points(lane, start, end, replacement=()):
    # Keep the curve outside the edit. One tick is the project's finest time
    # resolution; guards prevent a smooth curve pulling adjacent audio along.
    guards = {end + 1: value_at(lane, end + 1)}
    if start > 0:
        guards[start - 1] = value_at(lane, start - 1)
    points = {tick: value for tick, value in lane.points if tick < start or tick > end}
    points.update(guards)
    points[start] = points[end] = lane.initial
    points.update((start + tick, value) for tick, value in replacement)
    lane.points = sorted(points.items())


def move_points(lane, start, end, target):
    if target == start:
        return
    points = slice_points(lane, start, end)
    replace_points(lane, start, end)
    replace_points(lane, target, target + end - start, points)


def split_points(lane, ticks):
    points = dict(lane.points)
    for tick in ticks:
        value = value_at(lane, tick)
        points[tick] = round(value) if lane.integer else value
    lane.points = sorted(points.items())
