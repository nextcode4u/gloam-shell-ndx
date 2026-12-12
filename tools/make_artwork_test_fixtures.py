#!/usr/bin/env python3
"""Generate ID3 parser fixtures containing our own test images, not audio tracks."""

import argparse
from io import BytesIO
import struct
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parents[1]


def syncsafe(size: int) -> bytes:
    return bytes((size >> shift) & 127 for shift in (21, 14, 7, 0))


def picture_frame(version: int, mime: bytes, data: bytes, encoding: int = 0,
                  description: bytes = b"", kind: int = 3) -> bytes:
    picture = bytes([encoding]) + mime + b"\0" + bytes([kind]) + description + b"\0" + data
    length = struct.pack(">I", len(picture)) if version == 3 else syncsafe(len(picture))
    return b"APIC" + length + b"\0\0" + picture


def tag_from_frames(version: int, *frames: bytes) -> bytes:
    payload = b"".join(frames)
    return b"ID3" + bytes([version, 0, 0]) + syncsafe(len(payload)) + payload


def make_tag(version: int, mime: bytes, data: bytes, encoding: int = 0, description: bytes = b"") -> bytes:
    return tag_from_frames(version, picture_frame(version, mime, data, encoding, description))


def make_jpegs(destination: Path) -> None:
    cases = (
        ("odd-444", (113, 77), "RGB", 0, False),
        ("odd-422", (91, 145), "RGB", 1, False),
        ("odd-420", (121, 93), "RGB", 2, False),
        ("gray", (81, 33), "L", 0, False),
        ("oversize", (640, 638), "RGB", 2, False),
        ("over-limit", (769, 77), "RGB", 2, False),
        ("progressive-over-limit", (640, 100), "RGB", 2, True),
    )
    for name, size, mode, subsampling, progressive in cases:
        width, height = size
        pattern = bytes((n * 13 + n // width * 37) % 256 for n in range(width * height * len(mode)))
        image = Image.frombytes(mode, size, pattern)
        stream = BytesIO()
        image.save(stream, "JPEG", subsampling=subsampling, progressive=progressive, quality=85)
        data = stream.getvalue()
        (destination / f"{name}.jpg").write_bytes(data)
        (destination / f"{name}.mp3").write_bytes(make_tag(3, b"image/jpeg", data))


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("destination", type=Path)
    args = parser.parse_args()
    args.destination.mkdir(parents=True, exist_ok=True)
    jpeg = (ROOT / "tests/fixtures/cover.jpg").read_bytes()
    png = (ROOT / "tests/fixtures/album-example.png").read_bytes()
    for version, mime, data, encoding, description in (
        (3, b"image/jpeg", jpeg, 0, b""),
        (4, b"image/png", png, 1, "Album".encode("utf-16") + b"\0"),
    ):
        tag = make_tag(version, mime, data, encoding, description)
        (args.destination / f"album-v{version}.mp3").write_bytes(tag)
        broken = bytearray(tag)
        broken[6] = 255
        (args.destination / f"invalid-v{version}.mp3").write_bytes(broken)
    (args.destination / "jpeg-alias.mp3").write_bytes(make_tag(3, b"image/JPG", jpeg))
    (args.destination / "uppercase-png.mp3").write_bytes(make_tag(4, b"IMAGE/PNG", png))
    alternate = picture_frame(4, b"image/png", png, kind=4)
    front = picture_frame(4, b"image/jpeg", jpeg)
    broken_front = picture_frame(4, b"image/jpeg", b"damaged")
    (args.destination / "preferred-cover.mp3").write_bytes(tag_from_frames(4, alternate, front))
    (args.destination / "fallback-cover.mp3").write_bytes(tag_from_frames(4, broken_front, alternate))
    make_jpegs(args.destination)
    print("Wrote tagged image fixtures; they contain no playable audio")


if __name__ == "__main__":
    main()
