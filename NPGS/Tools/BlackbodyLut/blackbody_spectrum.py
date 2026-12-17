"""Planck integration on the shared vacuum-wavelength CIE 1931 grid."""

from bisect import bisect_right
import csv
from functools import lru_cache
import math
from pathlib import Path


PLANCK_C2_NM_K = 1.438776877e7
GAUSS_OFFSETS = (0.5 - math.sqrt(1 / 12), 0.5 + math.sqrt(1 / 12))
# W3C CSS Color 4, matching the forward transform in Common/LinearSrgb.glsl.
LUMA = (87098 / 409605, 175762 / 245763, 12673 / 175545)
XYZ_TO_RGB = (
    (12831 / 3959, -329 / 214, -1974 / 3959),
    (-851781 / 878810, 1648619 / 878810, 36519 / 878810),
    (705 / 12673, -2585 / 12673, 705 / 667),
)


def xyz_to_rgb(x, y, z):
    """Convert CIE XYZ to linear sRGB, preserving signed channels."""
    return tuple(row[0] * x + row[1] * y + row[2] * z for row in XYZ_TO_RGB)


@lru_cache(maxsize=1)
def cie_nodes():
    table_path = Path(__file__).with_name("CIE_xyz_1931_2deg_vacuum.csv")
    with table_path.open(encoding="ascii", newline="") as table:
        return tuple(tuple(map(float, row)) for row in csv.reader(table))


def cie_xyz_at_wavelength(wavelength):
    """Interpolate the CIE 1931 functions at a vacuum wavelength in nm."""
    nodes = cie_nodes()
    right = bisect_right(nodes, (wavelength, math.inf))
    if right == len(nodes) and wavelength == nodes[-1][0]:
        return nodes[-1][1:]
    if right == 0 or right == len(nodes):
        return (0.0, 0.0, 0.0)
    left, right = nodes[right - 1], nodes[right]
    offset = (wavelength - left[0]) / (right[0] - left[0])
    return tuple(a + offset * (b - a) for a, b in zip(left[1:], right[1:]))


def quadrature_samples():
    """Two-point Gauss–Legendre on the nonuniform vacuum wavelength grid."""
    nodes = cie_nodes()
    points = []
    for left, right in zip(nodes, nodes[1:]):
        interval_nm = right[0] - left[0]
        for offset in GAUSS_OFFSETS:
            wavelength = left[0] + offset * interval_nm
            scale = (0.5 * interval_nm) * (555.0 / wavelength) ** 4
            xyz = tuple(scale * (a + offset * (b - a)) for a, b in zip(left[1:], right[1:]))
            points.append((PLANCK_C2_NM_K / wavelength, xyz))
    return points


def xyz_over_temperature(inverse_temperature, points):
    # (h c / λ k T) / expm1(h c / λ k T) tends to 1 at T=∞.
    x = y = z = 0.0
    for exponent_scale, (cx, cy, cz) in points:
        exponent = exponent_scale * inverse_temperature
        weight = exponent / math.expm1(exponent) if exponent else 1.0
        x += weight * cx
        y += weight * cy
        z += weight * cz
    return x, y, z


def blackbody_uv_normal_log_y(temperature, points):
    """Integrate Planck color, its CIE 1960 normal, and log visible luminance."""
    inverse_temperature = 1.0 / temperature
    reference = 0.0
    if temperature < 100.0:
        # Scale out the common exponential and resolve the narrow red tail.
        # Beyond 64 relative exponents the omitted weight is below 2e-28.
        reference = PLANCK_C2_NM_K * inverse_temperature / cie_nodes()[-1][0]
        points = cold_quadrature_samples(inverse_temperature, reference)

    inverse_scale = math.exp(-reference)
    x = y = z = dx = dy = dz = 0.0
    for exponent_scale, (cx, cy, cz) in points:
        exponent = exponent_scale * inverse_temperature
        if reference:
            weight = exponent * math.exp(reference - exponent) / -math.expm1(-exponent)
            slope = weight * (exponent - reference + weight * inverse_scale)
        else:
            weight = exponent / math.expm1(exponent)
            slope = weight * (exponent + weight)
        x += weight * cx
        y += weight * cy
        z += weight * cz
        dx += slope * cx
        dy += slope * cy
        dz += slope * cz

    denominator = x + 15.0 * y + 3.0 * z
    slope_denominator = dx + 15.0 * dy + 3.0 * dz
    u = 4.0 * x / denominator
    v = 6.0 * y / denominator
    du = 4.0 * dx - u * slope_denominator
    dv = 6.0 * dy - v * slope_denominator
    length = math.hypot(du, dv)
    # The quadrature uses B_lambda / T up to a common normalization.
    # Restore T and account for the exponential factored out in the cold case.
    return u, v, -dv / length, du / length, math.log(y) + math.log(temperature) - reference


def cold_quadrature_samples(inverse_temperature, reference):
    nodes = cie_nodes()
    cutoff = PLANCK_C2_NM_K * inverse_temperature / (reference + 64.0)
    for left, right in zip(reversed(nodes[:-1]), reversed(nodes[1:])):
        wl, wr = left[0], right[0]
        if wr <= cutoff:
            break
        lower = max(wl, cutoff)
        exponent_width = PLANCK_C2_NM_K * inverse_temperature * (1.0 / lower - 1.0 / wr)
        steps = max(1, math.ceil(2.0 * exponent_width))
        width = (wr - lower) / steps
        for step in range(steps):
            for offset in GAUSS_OFFSETS:
                wavelength = lower + (step + offset) * width
                fraction = (wavelength - wl) / (wr - wl)
                scale = 0.5 * width * (555.0 / wavelength) ** 4
                xyz = tuple(scale * (a + fraction * (b - a)) for a, b in zip(left[1:], right[1:]))
                yield PLANCK_C2_NM_K / wavelength, xyz
