#!/usr/bin/env python3
"""Bake separate linear-sRGB chromaticity and CIE Y blackbody textures."""

import math
from pathlib import Path
import struct
import sys

from blackbody_spectrum import LUMA, quadrature_samples, xyz_over_temperature, xyz_to_rgb


# Coordinate and normalization used by BlackHole_common.glsl.
SIZE = 256
MIN_TEMP = 100.0
REFERENCE_TEMP = 100000.0


def bake(chromaticity_path, luminance_path):
    points = quadrature_samples()
    reference = xyz_over_temperature(1 / REFERENCE_TEMP, points)[1]
    with chromaticity_path.open("wb") as color, luminance_path.open("wb") as luminance:
        for index in range(SIZE):
            coordinate = index / (SIZE - 1)
            xyz = xyz_over_temperature(coordinate**2 / MIN_TEMP, points)
            rgb = xyz_to_rgb(*xyz)
            y = sum(a * b for a, b in zip(LUMA, rgb))
            color.write(struct.pack("<4e", *(channel / y for channel in rgb), 0.0))
            luminance.write(struct.pack("<f", math.log2(xyz[1] / reference)))


if __name__ == "__main__":
    bake(Path(sys.argv[1]), Path(sys.argv[2]))
