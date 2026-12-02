"""Build the Japanese Complete Edition add-on from local game files."""

import argparse
import shutil
import tempfile
import zlib
from pathlib import Path

import disc
import fonts
import gxt
import pages
import scripts

REPO = Path(__file__).resolve().parents[2]


def build(game, xbox, output):
    if output.exists():
        raise FileExistsError(f"Choose a new output directory: {output}")
    plugin = REPO / "bin/GTAIV.EFLC.FusionFix.asi"
    labels = [
        REPO / "data/update/common/text" / (src.stem + ".gxt")
        for src in sorted((REPO / "text").glob("*FF.txt"))
    ]
    for path in [plugin, *labels]:
        if not path.is_file():
            raise FileNotFoundError(
                f"Missing {path.name}. Build the Release plugin and run buildgxt.bat first."
            )
    required = {gxt.jenkins(label) for label in ("LANG_J", "TLAD_WEB_AOD", "TLAD_WEB_UR")}
    for path in labels:
        if not required.issubset(gxt.read(path)["MAIN"]):
            raise ValueError(f"Recompile {path.name} with buildgxt.bat from this branch.")
    if not __debug__:
        raise ValueError("Run Python with assertions enabled to verify the game resources.")
    cipher = scripts.ScriptCipher(game / "GTAIV.exe")
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=output.parent) as temporary:
        temp = Path(temporary)
        donor = temp / "disc"
        package = temp / "package"
        update = package / "update"
        print("Reading the Japanese EFLC disc...", flush=True)
        disc.extract_members(xbox, donor)
        disc.extract_fonts(donor)
        print("Building Japanese text and fonts...", flush=True)
        gxt.build(game, donor, update, REPO)
        fonts.build(
            game,
            donor,
            REPO / "tools/ResourceBuilder/fftdc.exe",
            update,
            gxt.glyph_maps()[1],
            REPO / "tools/GXTCompiler/tables",
        )
        print("Building episode scripts and menus...", flush=True)
        scripts.build(game, REPO, update, cipher)
        pages.build(game, update)
        pages.manifests(game, update)
        for path in labels:
            shutil.copyfile(path, update / "common/text" / path.name)
        (package / "plugins").mkdir()
        shutil.copyfile(plugin, package / "plugins" / plugin.name)
        package.rename(output)
    print(f"Built Japanese localization in {output}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--game",
        type=Path,
        required=True,
        help="Unmodified Complete Edition 1.2.0.59 folder containing GTAIV.exe",
    )
    parser.add_argument(
        "--disc",
        type=Path,
        required=True,
        help="Extracted Japanese Xbox 360 EFLC disc containing common.rpf, DLC1 and DLC2",
    )
    parser.add_argument(
        "--output",
        type=Path,
        required=True,
        help="New directory for the installable plugins and update folders",
    )
    args = parser.parse_args()
    try:
        build(args.game.resolve(), args.disc.resolve(), args.output.resolve())
    except (OSError, ValueError, zlib.error) as error:
        parser.exit(1, f"{error}\n")
