#!/usr/bin/env python3
"""Bake the shared sky-frequency LUT as tightly packed, x-fastest RGBA16F."""

import math
from pathlib import Path
import struct
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "BlackbodyLut"))
from blackbody_spectrum import (
    LUMA, blackbody_uv_normal_log_y, cie_xyz_at_wavelength, quadrature_samples,
    xyz_over_temperature, xyz_to_rgb,
)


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
# Representative vacuum wavelengths for solving a line mixture from CIE XYZ.
LINE_WAVELENGTHS = (645.0, 530.0, 460.0)
PACK_TEXEL = struct.Struct("<4e")
# Halfway to the smallest positive binary16 value; ties round to zero.
HALF_ZERO_LIMIT = 2.0 ** -25


def blackbody_track(samples):
    points = []
    for i in range(TRACK_SEGMENTS + 1):
        temperature = 2.0 ** (MIN_LOG_TEMP + i * LOG_TEMP_STEP)
        x, y, z = xyz_over_temperature(1.0 / temperature, samples)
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
            projection = (i + t, math.copysign(math.sqrt(distance_sq), sign))
    return projection


def luminance(r, g, b):
    return r * LUMA[0] + g * LUMA[1] + b * LUMA[2]


def signed_unit_luminance(r, g, b):
    y = luminance(r, g, b)
    if y == 0.0:
        return (0.0, 0.0, 0.0)
    return r / y, g / y, b / y


def uv_to_xyz(u, v):
    return 1.5 * u / v, 1.0, (4.0 - u - 10.0 * v) / (2.0 * v)


def uv_to_rgb(u, v):
    # Invert CIE 1960 UCS with Y=1, then convert signed XYZ to linear sRGB.
    return signed_unit_luminance(*xyz_to_rgb(*uv_to_xyz(u, v)))


def clamped_xyz_uv_to_rgb(u, v):
    # Keep Y=1, clamp negative X/Z to zero, then keep signed linear sRGB channels.
    x, y, z = uv_to_xyz(u, v)
    return signed_unit_luminance(*xyz_to_rgb(max(0.0, x), y, max(0.0, z)))


def spectral_columns(shift):
    return tuple(cie_xyz_at_wavelength(nm / shift) for nm in LINE_WAVELENGTHS)


def invert_3x3(matrix):
    (a, b, c), (d, e, f), (g, h, i) = matrix
    determinant = a * (e * i - f * h) - b * (d * i - f * g) + c * (d * h - e * g)
    return (
        ((e * i - f * h) / determinant, (c * h - b * i) / determinant, (b * f - c * e) / determinant),
        ((f * g - d * i) / determinant, (a * i - c * g) / determinant, (c * d - a * f) / determinant),
        ((d * h - e * g) / determinant, (b * g - a * h) / determinant, (a * e - b * d) / determinant),
    )


def spectral_xyz(weights, columns):
    r, g, b = weights
    return tuple(r * x + g * y + b * z for x, y, z in zip(*columns))


def log_shift_at(slice_offset):
    offset = abs(slice_offset)
    if offset <= INNER_SLICES:
        return INNER_LOG_SHIFT * slice_offset / INNER_SLICES
    exponent = (offset - INNER_SLICES) / OUTER_SLICES
    return math.copysign(INNER_LOG_SHIFT * (MAX_LOG_SHIFT / INNER_LOG_SHIFT) ** exponent, slice_offset)


def bake(output):
    samples = quadrature_samples()
    track = blackbody_track(samples)
    unshifted_columns = spectral_columns(1.0)
    unshifted_rows = tuple(tuple(column[row] for column in unshifted_columns) for row in range(3))
    unshifted_inverse = invert_3x3(unshifted_rows)
    unshifted_blackbodies = {}
    colors = []
    for y in range(HEIGHT):
        v = V_MIN + (V_MAX - V_MIN) * y / (HEIGHT - 1)
        for x in range(WIDTH):
            u = U_MIN + (U_MAX - U_MIN) * x / (WIDTH - 1)
            position, duv = project_to_track(u, v, track)
            t = min(1.0, max(0.0, (abs(duv) - 0.02) / 0.06))
            blackbody_weight = 1.0 - t * t * (3.0 - 2.0 * t)
            rgb = uv_to_rgb(u, v)
            xyz = uv_to_xyz(u, v)
            # Offline limitation: unreachable rectangle nodes may solve to negative
            # proxy-line weights; clip only those spectral weights to zero.
            weights = tuple(max(0.0, sum(row[i] * xyz[i] for i in range(3)))
                            for row in unshifted_inverse)
            line_y = spectral_xyz(weights, unshifted_columns)[1]
            residual_u = residual_v = 0.0
            if blackbody_weight > 0.0:
                if position not in unshifted_blackbodies:
                    temperature = 2.0 ** (MIN_LOG_TEMP + position * LOG_TEMP_STEP)
                    unshifted_blackbodies[position] = blackbody_uv_normal_log_y(temperature, samples)
                base_u, base_v, base_nu, base_nv, _ = unshifted_blackbodies[position]
                # Anchor the shift to the integrated reference, including at track endpoints.
                residual_u = u - (base_u + duv * base_nu)
                residual_v = v - (base_v + duv * base_nv)
            colors.append((rgb, weights, line_y, residual_u, residual_v, position, duv, blackbody_weight))

    center = INNER_SLICES + OUTER_SLICES
    data = bytearray((2 * center + 1) * WIDTH * HEIGHT * PACK_TEXEL.size)
    for z in range(2 * center + 1):
        if z == center:
            for index, color in enumerate(colors):
                PACK_TEXEL.pack_into(data, (z * WIDTH * HEIGHT + index) * PACK_TEXEL.size, *color[0], 1.0)
            continue
        log_shift = log_shift_at(z - center)
        columns = spectral_columns(2.0 ** log_shift)
        line_intensity_scale = 2.0 ** (4.0 * log_shift)
        shifted_blackbodies = {}
        for index, (rgb, weights, line_y, residual_u, residual_v, position, duv, weight) in enumerate(colors):
            thermal, spectral = rgb, rgb
            thermal_gain = spectral_gain = 0.0
            if weight > 0.0:
                if position not in shifted_blackbodies:
                    temperature = 2.0 ** (MIN_LOG_TEMP + position * LOG_TEMP_STEP + log_shift)
                    shifted_blackbodies[position] = blackbody_uv_normal_log_y(temperature, samples)
                u, v, nu, nv, log_y = shifted_blackbodies[position]
                thermal = clamped_xyz_uv_to_rgb(u + duv * nu + residual_u, v + duv * nv + residual_v)
                thermal_gain = weight * math.exp(log_y - unshifted_blackbodies[position][4])
            if weight < 1.0:
                xyz = spectral_xyz(weights, columns)
                if xyz[1] > 0.0:
                    spectral = signed_unit_luminance(*xyz_to_rgb(*xyz))
                    spectral_gain = (1.0 - weight) * line_intensity_scale * xyz[1] / line_y
            mixed = tuple(thermal_gain * bb + spectral_gain * line for bb, line in zip(thermal, spectral))
            gain = luminance(*mixed)
            encoded_gain = math.log1p(gain) / math.log(2.0)
            if encoded_gain <= HALF_ZERO_LIMIT:
                continue  # Keep the entire texel zero when its gain rounds to zero.
            PACK_TEXEL.pack_into(data, (z * WIDTH * HEIGHT + index) * PACK_TEXEL.size,
                                 *(channel / gain for channel in mixed), encoded_gain)

    temporary = output.with_suffix(".tmp")
    temporary.write_bytes(data)
    temporary.replace(output)


if __name__ == "__main__":
    bake(Path(sys.argv[1]))
