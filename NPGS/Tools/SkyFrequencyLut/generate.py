#!/usr/bin/env python3
"""Bake the shared sky-frequency LUT as tightly packed, x-fastest RGBA16F."""

import math
from pathlib import Path
import struct
import sys

from cie1931 import CIE_XYZ_1931_2DEG


WIDTH = HEIGHT = 128
# Keep these coordinates in sync with ShiftSkyColor in BlackHole_common.glsl.
U_MIN, U_MAX = 0.12, 0.46
V_MIN, V_MAX = 0.10, 0.38
INNER_SLICES, OUTER_SLICES = 24, 8  # Per side of the zero-shift slice.
INNER_LOG_SHIFT = math.log2(1.5)
MAX_LOG_SHIFT = 14.0

MIN_LOG_TEMP, MAX_LOG_TEMP = math.log2(1000.0), math.log2(1e6)
TRACK_SEGMENTS = 384
LOG_TEMP_STEP = (MAX_LOG_TEMP - MIN_LOG_TEMP) / TRACK_SEGMENTS
LUMA = (0.2126729, 0.7151522, 0.0721750)
PACK_TEXEL = struct.Struct("<4e")


def blackbody_track():
    points = []
    for i in range(TRACK_SEGMENTS + 1):
        temperature = 2.0 ** (MIN_LOG_TEMP + i * LOG_TEMP_STEP)
        x = y = z = 0.0
        for nm, cx, cy, cz in CIE_XYZ_1931_2DEG:
            spectrum = (555.0 / nm) ** 5 / math.expm1(1.438776877e7 / (nm * temperature))
            if nm in (360, 830):
                spectrum *= 0.5
            x += spectrum * cx
            y += spectrum * cy
            z += spectrum * cz
        denominator = x + 15.0 * y + 3.0 * z
        points.append((4.0 * x / denominator, 6.0 * y / denominator))

    segments = []
    for (u, v), (next_u, next_v) in zip(points, points[1:]):
        du, dv = next_u - u, next_v - v
        inverse_length_sq = 1.0 / (du * du + dv * dv)
        inverse_length = math.sqrt(inverse_length_sq)
        segments.append((u, v, du, dv, inverse_length_sq, -dv * inverse_length, du * inverse_length))
    return segments


def project_to_track(u, v, track):
    best_distance_sq = math.inf
    for i, (pu, pv, du, dv, inverse_length_sq, nu, nv) in enumerate(track):
        offset_u, offset_v = u - pu, v - pv
        t = min(1.0, max(0.0, (offset_u * du + offset_v * dv) * inverse_length_sq))
        residual_u, residual_v = offset_u - t * du, offset_v - t * dv
        distance_sq = residual_u * residual_u + residual_v * residual_v
        if distance_sq < best_distance_sq:
            best_distance_sq = distance_sq
            sign = residual_u * nu + residual_v * nv
            duv = math.copysign(math.sqrt(distance_sq), sign)
            projection = (i + t, duv, pu + t * du + duv * nu, pv + t * dv + duv * nv)
    return projection


def restore_color(position, duv, track):
    position = min(float(TRACK_SEGMENTS), max(0.0, position))
    i = min(int(position), TRACK_SEGMENTS - 1)
    t = position - i
    u, v, du, dv, _, nu, nv = track[i]
    return u + t * du + duv * nu, v + t * dv + duv * nv


def unit_luminance(r, g, b):
    r, g, b = max(r, 0.0), max(g, 0.0), max(b, 0.0)
    y = r * LUMA[0] + g * LUMA[1] + b * LUMA[2]
    return r / y, g / y, b / y


def uv_to_rgb(u, v):
    # Invert CIE 1960 UCS with Y=1, then convert XYZ to linear sRGB.
    x = 1.5 * u / v
    z = (4.0 - u - 10.0 * v) / (2.0 * v)
    return unit_luminance(
        3.2404542 * x - 1.5371385 - 0.4985314 * z,
        -0.9692660 * x + 1.8760108 + 0.0415560 * z,
        0.0556434 * x - 0.2040259 + 1.0572252 * z,
    )


def wavelength_rgb(wavelength):
    # Same three-line fallback as WavelengthToRgb in BlackHole_common.glsl.
    if wavelength <= 380.0:
        r, g, b = 1.0, 0.0, 1.0
    elif wavelength < 440.0:
        r, g, b = (440.0 - wavelength) / 60.0, 0.0, 1.0
    elif wavelength < 490.0:
        r, g, b = 0.0, (wavelength - 440.0) / 50.0, 1.0
    elif wavelength < 510.0:
        r, g, b = 0.0, 1.0, (510.0 - wavelength) / 20.0
    elif wavelength < 580.0:
        r, g, b = (wavelength - 510.0) / 70.0, 1.0, 0.0
    elif wavelength < 645.0:
        r, g, b = 1.0, (645.0 - wavelength) / 65.0, 0.0
    else:
        r, g, b = 1.0, 0.0, 0.0

    edge_fade = min(1.0, max(0.0, (wavelength - 380.0) / 40.0),
                    max(0.0, (750.0 - wavelength) / 105.0))
    scale = (0.3 + 0.7 * edge_fade) * (0.1 * (r + g + b) + 0.9)
    scale /= math.hypot(r, 1.5 * g, 0.6 * b)
    return r * scale, g * scale, b * scale


def spectral_columns(shift):
    return [
        tuple(weight * component for component in wavelength_rgb(max(limit, nm / shift)))
        for weight, limit, nm in ((1.0, 453.0, 645.0), (1.5, 416.0, 510.0), (0.6, 380.0, 440.0))
    ]


def log_shift_at(slice_offset):
    offset = abs(slice_offset)
    if offset <= INNER_SLICES:
        return INNER_LOG_SHIFT * slice_offset / INNER_SLICES
    exponent = (offset - INNER_SLICES) / OUTER_SLICES
    return math.copysign(INNER_LOG_SHIFT * (MAX_LOG_SHIFT / INNER_LOG_SHIFT) ** exponent, slice_offset)


def bake(output):
    track = blackbody_track()
    colors = []
    for y in range(HEIGHT):
        v = V_MIN + (V_MAX - V_MIN) * y / (HEIGHT - 1)
        for x in range(WIDTH):
            u = U_MIN + (U_MAX - U_MIN) * x / (WIDTH - 1)
            position, duv, fit_u, fit_v = project_to_track(u, v, track)
            t = min(1.0, max(0.0, (abs(duv) - 0.02) / 0.06))
            blackbody_weight = 1.0 - t * t * (3.0 - 2.0 * t)
            # Retain the residual even when the nearest point is a track endpoint.
            colors.append((uv_to_rgb(u, v), u - fit_u, v - fit_v, position, duv, blackbody_weight))

    center = INNER_SLICES + OUTER_SLICES
    data = bytearray((2 * center + 1) * WIDTH * HEIGHT * PACK_TEXEL.size)
    for z in range(2 * center + 1):
        if z == center:
            continue  # Zero RGB delta gives exact identity at g = 1.
        log_shift = log_shift_at(z - center)
        log_temp_offset = log_shift / LOG_TEMP_STEP
        columns = spectral_columns(2.0 ** log_shift)
        for index, (rgb, residual_u, residual_v, position, duv, weight) in enumerate(colors):
            thermal = rgb
            if weight > 0.0:
                u, v = restore_color(position + log_temp_offset, duv, track)
                thermal = uv_to_rgb(u + residual_u, v + residual_v)
            spectral = rgb
            if weight < 1.0:
                spectral = unit_luminance(*(
                    rgb[0] * columns[0][channel] + rgb[1] * columns[1][channel]
                    + rgb[2] * columns[2][channel] for channel in range(3)
                ))
            delta = tuple(weight * bb + (1.0 - weight) * line - original
                          for bb, line, original in zip(thermal, spectral, rgb))
            PACK_TEXEL.pack_into(data, (z * WIDTH * HEIGHT + index) * PACK_TEXEL.size, *delta, 0.0)

    temporary = output.with_suffix(".tmp")
    temporary.write_bytes(data)
    temporary.replace(output)


if __name__ == "__main__":
    bake(Path(sys.argv[1]))
