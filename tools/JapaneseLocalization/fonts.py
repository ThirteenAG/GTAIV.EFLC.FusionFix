import io
import os
import re
import shutil
import struct
import subprocess
import tempfile
import zlib
from pathlib import Path

from PIL import Image, ImageChops


PC_COLS, PC_CELL = 49, 41
XBOX_COLS, XBOX_CELL = 53, 38


def wtd_entries(path):
    raw = path.read_bytes()
    assert raw[:8] == b"RSC\x05\x08\0\0\0", path
    (flags,) = struct.unpack_from("<I", raw, 8)
    cpu_size = (flags & 0x7FF) << (8 + ((flags >> 11) & 15))
    gpu_size = ((flags >> 15) & 0x7FF) << (8 + ((flags >> 26) & 15))
    payload = zlib.decompress(raw[12:])
    assert len(payload) == cpu_size + gpu_size
    keys, n = struct.unpack_from("<IH", payload, 0x10)
    table, n2 = struct.unpack_from("<IH", payload, 0x18)
    assert n == n2
    out = {}
    for i in range(n):
        (key,) = struct.unpack_from("<I", payload, (keys & 0xFFFFFFF) + 4 * i)
        (tex,) = struct.unpack_from("<I", payload, (table & 0xFFFFFFF) + 4 * i)
        tex &= 0xFFFFFFF
        (name_p,) = struct.unpack_from("<I", payload, tex + 0x14)
        name_p &= 0xFFFFFFF
        name = payload[name_p : payload.index(0, name_p)].decode("ascii")
        name = re.split(r"[:/\\]", name)[-1]
        w, h, fmt = struct.unpack_from("<HH4s", payload, tex + 0x1C)
        (p,) = struct.unpack_from("<I", payload, tex + 0x48)
        pos = cpu_size + (p & 0xFFFFFFF)
        length = {b"DXT1": w * h // 2, b"DXT5": w * h, b"\x15\0\0\0": 4 * w * h}[fmt]
        mip = payload[tex + 0x27]
        assert (p >> 28) == 6 and pos + length <= len(payload) and name not in out
        out[name] = (key, w, h, fmt, mip, payload[pos : pos + length])
    return out


def pc_atlas(path):
    _, w, h, fmt, mips, pixels = wtd_entries(path)["font4.dds"]
    assert (w, h, fmt, mips) == (2048, 2048, b"DXT1", 1)
    header = [124, 0x81007, h, w, len(pixels), 0, 1] + [0] * 11
    header += [32, 4, int.from_bytes(fmt, "little")] + [0] * 5 + [0x1000] + [0] * 4
    return Image.open(io.BytesIO(b"DDS " + struct.pack("<31I", *header) + pixels)).convert("RGBA")


def block(text, label):
    return re.search(r"^\[" + label + r"\]\s*\n(.*?)^\[/" + label + r"\]", text, re.M | re.S)


def values(section):
    return [int(v) for line in section.splitlines() for v in line.split("#")[0].split()]


def rows(vals):
    return "".join(
        " ".join(f"{v:3}" for v in vals[i : i + 16]) + "\n" for i in range(0, len(vals), 16)
    )


def sections(text):
    return re.split(r"(?=^\[FONT_ID\]\n\d+)", text, flags=re.M)


def font_metrics(disc, stock, streamed, mapping, tables):
    header, *xb = sections(disc)
    pc_header, *pc = sections(stock)
    assert len(xb) == len(pc) == 4
    xbox_f4 = values(block(xb[2], "PROP").group(1))
    pc_f4 = values(block(pc[2], "PROP").group(1))
    rev = {p: s for s, p in mapping.items()}

    def pairs(path):
        return [
            tuple(int(v, 16) for v in line.split("="))
            for line in path.read_text(encoding="utf-8-sig").splitlines()
            if "=" in line
        ]

    western = {code: u for u, code in pairs(tables / "iv_table.txt")}
    pc_jp = dict(pairs(tables / "iv_table_jpn_pc.txt"))
    # PC reads six additional keyboard/keycap widths immediately following controller actions.
    prefix = pc_header[: pc_header.index("# FONT1.DDS")]
    out = []
    for num, source in enumerate(xb):
        if num == 2:
            s = pc[2]
            prop = block(s, "PROP")
            for i in range(len(pc_f4)):
                donor = rev.get(i + 32)
                if donor is not None:
                    pc_f4[i] = xbox_f4[donor - 32] if donor - 32 < 120 else 32 - 38
            s = s[: prop.start(1)] + rows(pc_f4) + s[prop.end(1) :]
            s = re.sub(r"(\[JAPANESE_SUBFONT_[12]_WIDTH\]\n)39", r"\g<1>38", s)
        else:
            # The PC loader has no Japanese-specific streamed dictionary. Use the regular
            # PC streamed font's atlas and the MAP/PROP shipped with the same PC episode.
            s = sections(streamed)[-1] if num == 3 else source
            data = block(s, "MAP")
            vals = values(data.group(1))
            if num != 3:
                vals = [
                    mapping.get(code, 32) if 32 <= mapping.get(code, 32) <= 255 else 32
                    for code in vals
                ]
            else:
                # The stock mapped Western font and its metrics are used together.
                vals = [
                    code if code < 128 else pc_jp.get(western.get(code, code), 32) for code in vals
                ]
                vals = [code if code < 256 else 32 for code in vals]
            s = s[: data.start(1)] + rows(vals) + s[data.end(1) :]
        out.append(s)
    return prefix + "".join(out)


def position(code, cols, cell):
    return ((code - 32) % cols) * cell, ((code - 32) // cols) * cell


def build_atlas(stock, source, mapping):
    atlas = stock.copy()
    alpha = source.getchannel("A")
    for src, dst in mapping.items():
        x, y = position(src, XBOX_COLS, XBOX_CELL)
        dx, dy = position(dst, PC_COLS, PC_CELL)
        tile = alpha.crop((x, y, x + 38, y + 38))
        bbox = tile.getbbox()
        # Native Japanese UVs begin two pixels down, and row 49 reaches the bottom
        # of the texture. Place the complete raster within the visible rectangle.
        yofs = 2
        if bbox and dy + 2 + bbox[3] >= atlas.height:
            yofs = atlas.height - 1 - dy - bbox[3]
        if bbox and (bbox[1] + yofs < 2 or yofs + bbox[3] > 40):
            raise ValueError(
                f"Ink outside native vertical sampling for donor {src:#x} / PC {dst:#x}: {bbox} offset {yofs}"
            )
        atlas.paste((255, 255, 255, 0), (dx, dy, dx + 41, min(dy + 41, atlas.height)))
        rgba = Image.new("RGBA", (38, 38), "white")
        rgba.putalpha(tile)
        atlas.paste(rgba, (dx, dy + yofs))
        actual = atlas.crop((dx, dy + yofs, dx + 38, dy + yofs + 38)).getchannel("A")
        assert ImageChops.difference(tile, actual).getbbox() is None, (src, dst)
    return atlas


def build(game, disc, builder, output, layouts, tables):
    stock_path = game / "pc/textures/fonts_j.wtd"
    stock = pc_atlas(stock_path)
    source = Image.open(disc / "DLC1/font4.dds").convert("RGBA")
    assert (disc / "DLC1/font4.dds").read_bytes() == (disc / "DLC2/font4.dds").read_bytes()
    stock_metrics = (game / "common/data/fonts_j.dat").read_text(encoding="latin1")
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=output.parent) as folder:
        temp = Path(folder)
        font4 = temp / "font4.dds"
        for ep, donor in [("TLAD", "DLC1"), ("TBoGT", "DLC2")]:
            src_to_dst = {c: c for c in range(32, 128)}
            src_to_dst.update({int(s): int(p) for s, p in layouts[ep].items()})
            assert all(32 <= s <= 2478 and 32 <= p < 2482 for s, p in src_to_dst.items())
            assert len(src_to_dst) == len(
                set(src_to_dst.values())
            ), "Each mapped raster needs its own destination"
            atlas = build_atlas(stock, source, src_to_dst)
            atlas.save(font4)
            texture_dir = output / ep / "pc/textures"
            data_dir = output / ep / "common/data"
            texture_dir.mkdir(parents=True, exist_ok=True)
            data_dir.mkdir(parents=True, exist_ok=True)
            dat = (disc / donor / "common/data/fonts.dat").read_text(encoding="latin1")
            regular = (game / ep / "common/data/fonts.dat").read_text(encoding="latin1")
            metrics = font_metrics(dat, stock_metrics, regular, src_to_dst, tables)
            (data_dir / "fonts_j.dat").write_bytes(metrics.replace("\n", "\r\n").encode("latin1"))
            files = [font4] + [
                disc / donor / name
                for name in (
                    ["font1.dds", "font3.dds"]
                    if ep == "TLAD"
                    else ["font1.dds", "font3.dds", "rstick_rotate.dds"]
                )
            ]
            target = temp / (ep + ".wtd")
            # fftdc needs a directory component and accepts ANSI paths. The temporary
            # input and output paths share a root, so their relative names are ASCII.
            inputs = [".\\" + os.path.relpath(path, temp) for path in files]
            subprocess.run(
                [str(builder), "-c_wtd_v8", ".\\" + target.name, "-d", *inputs],
                cwd=temp,
                check=True,
            )
            entries = wtd_entries(target)
            assert set(entries) == {p.name for p in files}
            known_keys = wtd_entries(stock_path)
            for f in files:
                key, w, h, fmt, mips, pixels = entries[f.name]
                assert mips == 1 and pixels == f.read_bytes()[128:], f
                if f.name in known_keys:
                    assert key == known_keys[f.name][0]
            out_file = texture_dir / "fonts_j.wtd"
            shutil.copyfile(target, out_file)
