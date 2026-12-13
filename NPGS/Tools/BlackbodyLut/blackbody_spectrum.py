"""Planck integration on the shared vacuum-wavelength CIE 1931 grid."""

import csv
import math
from pathlib import Path


PLANCK_C2_NM_K = 1.438776877e7


def quadrature_samples():
    """Two-point Gauss–Legendre on the nonuniform vacuum wavelength grid."""
    table_path = Path(__file__).with_name("CIE_xyz_1931_2deg_vacuum.csv")
    with table_path.open(encoding="ascii", newline="") as table:
        nodes = [tuple(map(float, row)) for row in csv.reader(table)]
    points = []
    for left, right in zip(nodes, nodes[1:]):
        interval_nm = right[0] - left[0]
        for offset in (0.5 - math.sqrt(1 / 12), 0.5 + math.sqrt(1 / 12)):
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
