#!/usr/bin/env python3
"""
sofa2hrir.py  --  Convert a SOFA HRTF file (SimpleFreeFieldHRIR) into the
compact little-endian ".hrir" format read by the NearField Binaural plugin.

Why a converter?  Parsing SOFA (which is HDF5/netCDF-4) from C++ needs HDF5 +
zlib + libmysofa, which is painful to build on Windows.  Doing the one-time
conversion in Python keeps the C++ plugin dependency-free (JUCE only).

Requirements:
    pip install numpy netCDF4

Usage:
    python sofa2hrir.py input.sofa output.hrir [--length 256] [--normalize]

Recommended data (real dummy-head, "binaural recording" quality):
    SADIE II database, Neumann KU100 (D1/D2), 48 kHz:
        https://www.york.ac.uk/sadie-project/database.html
    Other good sets: HUTUBS, ARI, RIEC, BiLi.

.hrir layout (all little-endian):
    char   magic[4] = "HRIR"
    uint32 version  = 1
    uint32 sampleRate
    uint32 numMeasurements
    uint32 hrirLength
    float32 refDistance          # metres (median measurement radius)
    repeat numMeasurements:
        float32 az, el, r        # degrees, degrees, metres
        float32 L[hrirLength]
        float32 R[hrirLength]
"""

import argparse
import struct
import sys

import numpy as np

try:
    from netCDF4 import Dataset
except ImportError:
    sys.exit("Missing dependency. Run:  pip install numpy netCDF4")


def cart_to_sph(pos):
    """Cartesian (x,y,z) -> (az_deg, el_deg, r).  x=front, y=left, z=up."""
    x, y, z = pos[:, 0], pos[:, 1], pos[:, 2]
    r = np.sqrt(x * x + y * y + z * z)
    az = np.degrees(np.arctan2(y, x))
    el = np.degrees(np.arcsin(np.clip(z / np.maximum(r, 1e-9), -1.0, 1.0)))
    return np.stack([az, el, r], axis=1)


def read_sofa(path, want_distance=None):
    """Return (sph[M,3], ir[M,2,N], sample_rate)."""
    ds = Dataset(path, "r")
    ir = np.asarray(ds.variables["Data.IR"][:], dtype=np.float64)  # (M, R, N)
    if ir.ndim != 3 or ir.shape[1] < 2:
        sys.exit(f"{path}: unexpected Data.IR shape {ir.shape}; need (M, 2, N).")

    sr = int(round(float(np.asarray(ds.variables["Data.SamplingRate"][:]).flatten()[0])))

    src = np.asarray(ds.variables["SourcePosition"][:], dtype=np.float64)  # (M,3)
    stype = getattr(ds.variables["SourcePosition"], "Type", "spherical").lower()
    sph = cart_to_sph(src) if "cart" in stype else src.copy()
    ds.close()

    if want_distance is not None:
        uniq = np.unique(np.round(sph[:, 2], 3))
        target = uniq[int(np.argmin(np.abs(uniq - want_distance)))]
        keep = np.abs(np.round(sph[:, 2], 3) - target) < 1e-3
        sph, ir = sph[keep], ir[keep]
    return sph, ir, sr


def main():
    ap = argparse.ArgumentParser(
        description="Convert one or more SOFA HRTFs into a single .hrir. "
                    "Pass several files (e.g. the KU100 NF set split per distance) "
                    "to build one multi-distance set the plugin can morph across.")
    ap.add_argument("inputs", nargs="+", help="One or more .sofa files")
    ap.add_argument("-o", "--out", required=True, help="Output .hrir path")
    ap.add_argument("--length", type=int, default=0,
                    help="Truncate each HRIR to N samples (0 = keep original, max 1024)")
    ap.add_argument("--normalize", action="store_true",
                    help="Scale so the loudest HRIR across ALL inputs peaks at ~0.98 "
                         "(applied globally to preserve level differences between distances)")
    ap.add_argument("--distance", type=float, default=None,
                    help="From each input keep only the source distance nearest this "
                         "value (metres). Omit to keep every distance in each file.")
    args = ap.parse_args()

    all_sph, all_ir = [], []
    sample_rate = None
    n_min = None

    for path in args.inputs:
        sph, ir, sr = read_sofa(path, args.distance)
        if sample_rate is None:
            sample_rate = sr
        elif sr != sample_rate:
            sys.exit(f"{path}: sample rate {sr} != {sample_rate}. Mixed rates unsupported.")
        n_min = ir.shape[2] if n_min is None else min(n_min, ir.shape[2])
        dists = ", ".join(f"{u:.3f}" for u in np.unique(np.round(sph[:, 2], 3)))
        print(f"  {path}: {ir.shape[0]} meas, distances(m)=[{dists}]")
        all_sph.append(sph)
        all_ir.append(ir)

    length = n_min if args.length <= 0 else min(args.length, n_min)
    length = min(length, 1024)

    sph = np.concatenate(all_sph, axis=0)
    left = np.concatenate([x[:, 0, :length] for x in all_ir], axis=0).astype(np.float32)
    right = np.concatenate([x[:, 1, :length] for x in all_ir], axis=0).astype(np.float32)
    M = sph.shape[0]

    if args.normalize:
        peak = max(float(np.max(np.abs(left))), float(np.max(np.abs(right))), 1e-9)
        scale = 0.98 / peak
        left *= scale
        right *= scale

    ref_distance = float(np.median(sph[:, 2])) if np.any(sph[:, 2] > 0) else 1.5

    with open(args.out, "wb") as f:
        f.write(b"HRIR")
        f.write(struct.pack("<IIII", 1, sample_rate, M, length))
        f.write(struct.pack("<f", ref_distance))
        for m in range(M):
            f.write(struct.pack("<fff", float(sph[m, 0]), float(sph[m, 1]), float(sph[m, 2])))
            f.write(left[m].tobytes())
            f.write(right[m].tobytes())

    all_d = ", ".join(f"{u:.3f}" for u in np.unique(np.round(sph[:, 2], 3)))
    print(f"Wrote {args.out}")
    print(f"  measurements = {M}")
    print(f"  distances(m) = [{all_d}]")
    print(f"  hrir length  = {length} samples")
    print(f"  sample rate  = {sample_rate} Hz")


if __name__ == "__main__":
    main()
