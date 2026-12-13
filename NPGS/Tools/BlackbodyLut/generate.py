#!/usr/bin/env python3
"""Bake separate linear-sRGB chromaticity and CIE Y blackbody textures."""

import math
from pathlib import Path
import struct
import sys

from blackbody_spectrum import quadrature_samples, xyz_over_temperature


# Coordinate and normalization used by BlackHole_common.glsl.
SIZE = 256
MIN_TEMP = 100.0
REFERENCE_TEMP = 100000.0
LUMA = (0.2126729, 0.7151522, 0.0721750)
XYZ_TO_RGB = (
    (3.24096994, -1.53738318, -0.49861076),
    (-0.96924364, 1.87596750, 0.04155506),
    (0.05563008, -0.20397696, 1.05697151),
)


def bake(chromaticity_path, luminance_path):
    points = quadrature_samples()
    reference = xyz_over_temperature(1 / REFERENCE_TEMP, points)[1]
    with chromaticity_path.open("wb") as color, luminance_path.open("wb") as luminance:
        for index in range(SIZE):
            coordinate = index / (SIZE - 1)
            xyz = xyz_over_temperature(coordinate**2 / MIN_TEMP, points)
            rgb = tuple(max(0.0, sum(a * b for a, b in zip(row, xyz))) for row in XYZ_TO_RGB)
            y = sum(a * b for a, b in zip(LUMA, rgb))
            color.write(struct.pack("<4e", *(channel / y for channel in rgb), 0.0))
            luminance.write(struct.pack("<f", math.log2(xyz[1] / reference)))


if __name__ == "__main__":
    bake(Path(sys.argv[1]), Path(sys.argv[2]))
