#!/usr/bin/env python3
"""Bake the shifted H-alpha line LUT as tightly packed, little-endian RGBA16F."""

from pathlib import Path
import struct
import sys

TOOL_DIR = Path(__file__).resolve().parent
sys.path.insert(0, str(TOOL_DIR.parent / "BlackbodyLut"))
sys.path.insert(0, str(TOOL_DIR))
from blackbody_spectrum import cie_xyz_at_wavelength
from generate import unit_luminance, xyz_to_rgb


SIZE = 1024
# Keep these wavelengths in sync with ShiftHAlphaColor in BlackHole_common.glsl.
MIN_WAVELENGTH = 359.0
MAX_WAVELENGTH = 831.0
REST_WAVELENGTH = 656.46
PACK_TEXEL = struct.Struct("<4e")


def bake(output):
    reference_y = cie_xyz_at_wavelength(REST_WAVELENGTH)[1]
    data = bytearray(SIZE * PACK_TEXEL.size)
    for index in range(SIZE):
        wavelength = MIN_WAVELENGTH + (MAX_WAVELENGTH - MIN_WAVELENGTH) * index / (SIZE - 1)
        shift = REST_WAVELENGTH / wavelength
        xyz = cie_xyz_at_wavelength(wavelength)
        gain = shift ** 4 * xyz[1] / reference_y
        rgb = unit_luminance(*xyz_to_rgb(*xyz))
        PACK_TEXEL.pack_into(data, index * PACK_TEXEL.size,
                             *(channel * gain for channel in rgb), 0.0)

    temporary = output.with_suffix(".tmp")
    temporary.write_bytes(data)
    temporary.replace(output)


if __name__ == "__main__":
    bake(Path(sys.argv[1]))
