#!/usr/bin/env python3
"""Bake the shifted H-alpha line LUT as tightly packed, little-endian RGBA16F."""

from pathlib import Path
import struct
import sys

TOOL_DIR = Path(__file__).resolve().parent
sys.path.insert(0, str(TOOL_DIR.parent / "BlackbodyLut"))
from blackbody_spectrum import LUMA, cie_xyz_at_wavelength, xyz_to_rgb


SIZE = 1024
# Keep these wavelengths in sync with ShiftHAlphaColor in BlackHole_common.glsl.
MIN_WAVELENGTH = 359.0
MAX_WAVELENGTH = 831.0
REST_WAVELENGTH = 656.46
PACK_TEXEL = struct.Struct("<4e")
PACK_GREEN_BLUE = struct.Struct("<2e")


def bake(output):
    reference_y = cie_xyz_at_wavelength(REST_WAVELENGTH)[1]
    data = bytearray(SIZE * PACK_TEXEL.size)
    for index in range(SIZE):
        wavelength = MIN_WAVELENGTH + (MAX_WAVELENGTH - MIN_WAVELENGTH) * index / (SIZE - 1)
        shift = REST_WAVELENGTH / wavelength
        xyz = cie_xyz_at_wavelength(wavelength)
        scale = shift ** 4 / reference_y
        _, green, blue = xyz_to_rgb(*xyz)
        # Opposite-signed channels amplify independent rounding errors in Y.
        # Round G and B first, then use R to carry the remaining luminance.
        green, blue = PACK_GREEN_BLUE.unpack(PACK_GREEN_BLUE.pack(green * scale, blue * scale))
        red = (xyz[1] * scale - LUMA[1] * green - LUMA[2] * blue) / LUMA[0]
        PACK_TEXEL.pack_into(data, index * PACK_TEXEL.size, red, green, blue, 0.0)

    temporary = output.with_suffix(".tmp")
    temporary.write_bytes(data)
    temporary.replace(output)


if __name__ == "__main__":
    bake(Path(sys.argv[1]))
