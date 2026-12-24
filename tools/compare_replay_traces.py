#!/usr/bin/env python3
"""Compare OpenClonk --debugrecwrite traces through N complete simulation frames."""

import argparse
from pathlib import Path
import struct

HEADER = struct.Struct("=II")
FRAME = struct.Struct("=i")
RCT_DBG_FRAME = 0x81
RCT_BLOCK = 0x82


def packets(stream):
    while (header := stream.read(HEADER.size)):
        if len(header) != HEADER.size:
            raise ValueError(f"{stream.name} ends inside a packet header")
        kind, size = HEADER.unpack(header)
        data = stream.read(size)
        if len(data) != size:
            raise ValueError(f"{stream.name} ends inside a packet")
        yield kind, data


def compare(reference, candidate, frames):
    frame = completed = 0
    other = packets(candidate)
    for index, (kind, data) in enumerate(packets(reference)):
        if next(other, None) != (kind, data):
            raise ValueError(f"mismatch at packet {index}, frame {frame}, expected type {kind:#x}")
        if kind == RCT_DBG_FRAME:
            frame, = FRAME.unpack(data)
        elif kind == RCT_BLOCK and data == b"eGame\x00":
            completed += 1
            if completed == frames:
                return
    raise ValueError(f"only {completed} complete frames in reference")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("reference", type=Path)
    parser.add_argument("candidate", type=Path)
    parser.add_argument("--frames", type=int, required=True)
    args = parser.parse_args()
    if args.frames < 1:
        parser.error("--frames must be positive")
    try:
        with args.reference.open("rb") as reference, args.candidate.open("rb") as candidate:
            compare(reference, candidate, args.frames)
    except (OSError, ValueError, struct.error) as exc:
        parser.exit(1, f"{exc}\n")
    print(f"Identical through {args.frames} complete simulation frames")


if __name__ == "__main__":
    main()
