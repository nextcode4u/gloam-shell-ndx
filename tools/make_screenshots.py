#!/usr/bin/env python3
"""Capture the actual host renderer with authored SD content for documentation."""

import argparse
import configparser
import shutil
import subprocess
import tempfile
from pathlib import Path

from PIL import Image, ImageDraw

ROOT = Path(__file__).resolve().parents[1]


def top_layout_gallery(preview, output):
    """Show theme compositions with the same example selection for comparison."""
    layouts = {
        "sidebar": "phosphor",
        "scene": "nocturne",
        "poster": "eclipse",
        "spotlight": "prism",
    }
    with tempfile.TemporaryDirectory(prefix="top-layouts-", dir=ROOT / "build") as temporary:
        work = Path(temporary)
        card = work / "sd"
        settings = card / "_nds/dsi-frontend"
        content = card / "roms"
        content.mkdir(parents=True)
        # The renderer only inspects this example. It is not a runnable title.
        (content / "Lunar Atlas.nds").write_bytes(bytes(16 * 1024))
        cover = Image.new("RGB", (96, 112), "#242747")
        draw = ImageDraw.Draw(cover)
        draw.rectangle((3, 3, 92, 108), outline="#7e88b5")
        draw.ellipse((22, 18, 73, 69), fill="#ebc08e")
        draw.ellipse((36, 12, 79, 57), fill="#242747")
        for x, y in [(13, 44), (19, 25), (63, 25), (81, 29), (76, 58)]:
            draw.point((x, y), fill="#f3e0be")
        draw.text((48, 87), "LUNAR ATLAS", anchor="mm", fill="#f3e0be")
        cover.save(content / "Lunar Atlas.nds.png")
        for layout, theme in layouts.items():
            source = ROOT / "sdroot/_nds/dsi-frontend/themes" / theme
            shutil.copytree(source, settings / "themes" / theme)
            (settings / "state.ini").write_text(
                f"version=1\ntheme_id={theme}\ntop_content=0\nshow_extensions=0\n",
                encoding="utf-8",
            )
            prefix = work / layout
            subprocess.run([str(preview), str(card), str(prefix), "1"], check=True)
            with Image.open(f"{prefix}-top.ppm") as image:
                image.save(output / f"showcase-top-{layout}.png", optimize=True)


def selection_gallery(preview, output):
    """Compare focused and ordinary rows through the native renderer at 1:1 size."""
    names = sorted(
        p.parent.name
        for p in (ROOT / "sdroot/_nds/dsi-frontend/themes").glob("*/theme.ini")
    )
    gallery = Image.new("RGB", (512, ((len(names) + 1) // 2) * 116), "#090d12")
    with tempfile.TemporaryDirectory(
        prefix="selection-previews-", dir=ROOT / "build"
    ) as temporary:
        card = Path(temporary) / "sd"
        shutil.copytree(ROOT / "sdroot", card)
        for index, name in enumerate(names):
            (card / "_nds/dsi-frontend/state.ini").write_text(
                f"version=1\ntheme_id={name}\nbrowser_style=1\nicon_size=0\n"
            )
            prefix = Path(temporary) / name
            subprocess.run([str(preview), str(card), str(prefix), "1"], check=True)
            config = configparser.ConfigParser()
            config.read(card / "_nds/dsi-frontend/themes" / name / "theme.ini")
            height = 34 + config.getint("layout", "row_padding", fallback=0)
            x, y = (index % 2) * 256, (index // 2) * 116
            ImageDraw.Draw(gallery).text((x + 8, y + 3), name.title(), fill="white")
            with Image.open(str(prefix) + "-bottom.ppm") as image:
                gallery.paste(image.crop((0, 41, 256, 41 + height * 2)), (x, y + 20))
    gallery.save(output / "theme-selections.png", optimize=True)
    print("Updated native selection comparison.")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--theme-variants",
        nargs="?",
        const="boundary",
        choices=("boundary", "atmosphere", "personality"),
        help="Render a theme gallery",
    )
    parser.add_argument(
        "--theme-dialogs", action="store_true", help="Render settings and cover pickers"
    )
    parser.add_argument(
        "--theme-selections",
        action="store_true",
        help="Compare focused and ordinary rows",
    )
    parser.add_argument(
        "--top-layouts", action="store_true", help="Render homepage top-screen examples"
    )
    args = parser.parse_args()
    if (
        sum(
            bool(option)
            for option in (
                args.theme_dialogs,
                args.theme_variants,
                args.theme_selections,
                args.top_layouts,
            )
        )
        > 1
    ):
        parser.error("Choose one theme preview mode")
    preview = ROOT / "build/host/preview"
    if not preview.is_file():
        raise SystemExit("Run tools/host-check.sh to build the host renderer first.")
    output = ROOT / "docs/images"
    output.mkdir(parents=True, exist_ok=True)
    if args.top_layouts:
        top_layout_gallery(preview, output)
        return
    if args.theme_selections:
        selection_gallery(preview, output)
        return
    with tempfile.TemporaryDirectory(
        prefix="screenshots-", dir=ROOT / "build"
    ) as temporary:
        card = Path(temporary) / "sd"
        shutil.copytree(ROOT / "sdroot", card)
        state = card / "_nds/dsi-frontend/state.ini"
        examples = [("browser", "nocturne", []), ("settings", "tide", ["settings"])]
        if args.theme_variants:
            names = (
                (
                    "copper",
                    "slate",
                    "folio",
                    "nocturne",
                    "tide",
                    "phosphor",
                    "eclipse",
                    "prism",
                    "ember",
                    "glacier",
                    "garnet",
                )
                if args.theme_variants == "personality"
                else (
                    ("ember", "glacier", "garnet")
                    if args.theme_variants == "atmosphere"
                    else ("phosphor", "eclipse", "prism")
                )
            )
            examples = [(theme, theme, []) for theme in names]
        if args.theme_dialogs:
            examples = [
                (f"{theme}-{mode}", theme, [mode])
                for mode in ("settings", "picker")
                for theme in ("copper", "folio", "tide", "prism")
            ]
            artwork = card / "media/artwork"
            artwork.mkdir(parents=True, exist_ok=True)
            for filename in ("Botanical cover.png", "Coastal cover.png"):
                shutil.copy2(
                    ROOT / "tests/fixtures/cover-example.png", artwork / filename
                )
        columns = 4 if args.theme_dialogs or args.theme_variants == "personality" else 3
        rows = (len(examples) + columns - 1) // columns
        gallery = Image.new("RGB", (256 * columns, 420 * rows), "#090d12")
        for index, (name, theme, extra) in enumerate(examples):
            views = {
                "phosphor": (0, 0),
                "eclipse": (3, 1),
                "prism": (3, 1),
                "ember": (1, 1),
                "glacier": (3, 1),
                "garnet": (2, 0),
            }
            view, size = views.get(theme, (1, 0)) if args.theme_variants else (0, 0)
            state.write_text(
                f"version=1\ntheme_id={theme}\nbrowser_style={view}\nicon_size={size}\n"
            )
            prefix = Path(temporary) / name
            subprocess.run(
                [str(preview), str(card), str(prefix), "1", *extra], check=True
            )
            combined = Image.new("RGB", (256, 396), "#090d12")
            for screen, y in [("top", 0), ("bottom", 204)]:
                with Image.open(str(prefix) + f"-{screen}.ppm") as image:
                    combined.paste(image, (0, y))
            if args.theme_variants or args.theme_dialogs:
                x, y = (index % columns) * 256, (index // columns) * 420
                gallery.paste(combined, (x, y + 24))
                ImageDraw.Draw(gallery).text(
                    (x + 8, y + 6),
                    (
                        name.replace("-", " / ").title()
                        if args.theme_dialogs
                        else theme.title()
                    ),
                    fill="white",
                )
            else:
                combined.save(output / f"{name}.png", optimize=True)
        if args.theme_variants or args.theme_dialogs:
            filename = (
                "theme-personalities.png"
                if args.theme_variants == "personality"
                else (
                    "theme-atmosphere.png"
                    if args.theme_variants == "atmosphere"
                    else "theme-variants.png"
                )
            )
            if args.theme_dialogs:
                filename = "theme-controls.png"
            gallery.save(output / filename, optimize=True)
    print("Updated documentation screenshots from the host renderer.")


if __name__ == "__main__":
    main()
