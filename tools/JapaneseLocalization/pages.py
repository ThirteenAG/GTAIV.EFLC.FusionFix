"""Route the two region-specific TLAD storefront headings through native HTML text nodes."""

from pathlib import Path
import struct
import zlib

pages = [
    ("www.angelsofdeathonline.com/supportitems.whm", "AOD Dildo", "TLAD_WEB_AOD"),
    ("www.uptownriders.net/merch.whm", "UPTOWN RIDERS DOUBLE ENDER", "TLAD_WEB_UR"),
]


def read_page(path):
    packed = path.read_bytes()
    assert packed[:8] == b"RSC\x05\x01\x00\x00\x00"
    (flags,) = struct.unpack_from("<I", packed, 8)
    virtual_size = (flags & 0x7FF) << (8 + ((flags >> 11) & 15))
    physical_size = ((flags >> 15) & 0x7FF) << (8 + ((flags >> 26) & 15))
    resource = zlib.decompress(packed[12:])
    assert len(resource) == virtual_size + physical_size
    return packed[:12], bytearray(resource[:virtual_size]), resource[virtual_size:]


def word(data, offset):
    return struct.unpack_from("<I", data, offset)[0]


def pointer(data, offset):
    value = word(data, offset)
    assert value >> 28 == 5
    return value & 0x0FFFFFFF


def unique_reference(data, address):
    value = struct.pack("<I", address | 0x50000000)
    assert data.count(value) == 1
    ref = data.index(value)
    assert ref % 4 == 0
    return ref


def build(game, output):
    sample = game / "TBoGT/pc/html/www.eyefind.info/index.whm"
    _, reference, _ = read_page(sample)
    reference_label = reference.index(b"EYE_HOME_11\0")
    reference_node = unique_reference(reference, reference_label) - 224
    # This is an authored <text name="EYE_HOME_11"> under an unchanged PC page.
    assert word(reference, reference_node + 4) == 0
    assert not any(reference[reference_node + 12 : reference_node + 20])
    assert (
        word(reference, reference_node + 216) == 38 and word(reference, reference_node + 220) == 0
    )
    assert struct.unpack_from("<HH", reference, reference_node + 228) == (11, 16)

    for website, original, key in pages:
        rel = Path("TLAD/pc/html") / website
        header, virtual, physical = read_page(game / rel)
        label = original.encode("ascii") + b"\0"
        assert virtual.count(label) == 1
        leaf = unique_reference(virtual, virtual.index(label)) - 216
        assert word(virtual, leaf + 4) == 1
        parent = pointer(virtual, leaf + 8)
        assert word(virtual, parent + 4) == 0 and word(virtual, parent + 216) == 30
        assert struct.unpack_from("<HH", virtual, parent + 16)[0] == 1
        edge = pointer(virtual, parent + 12)
        assert unique_reference(virtual, leaf) == edge
        # Keep the original span, its layout, and all its siblings. The new leaf and key
        # fit (aligned) inside the last unused 256 bytes of the existing virtual page.
        new_leaf = len(virtual) - 256
        key_offset = len(virtual) - 16
        assert new_leaf % 256 == 0 and virtual[new_leaf:] == b"\xcd" * 256
        # Vtables are replaced on placement; copy the native element vtable found
        # in this same file. Keep the full original leaf's parent, child list and render state.
        virtual[new_leaf : new_leaf + 8] = virtual[parent : parent + 8]
        virtual[new_leaf + 8 : new_leaf + 216] = virtual[leaf + 8 : leaf + 216]
        virtual[new_leaf + 216 : new_leaf + 232] = reference[
            reference_node + 216 : reference_node + 232
        ]
        encoded = key.encode("ascii")
        assert len(encoded) < 16
        virtual[key_offset : key_offset + len(encoded) + 1] = encoded + b"\0"
        struct.pack_into("<IH", virtual, new_leaf + 224, 0x50000000 | key_offset, len(encoded))
        struct.pack_into("<I", virtual, edge, 0x50000000 | new_leaf)
        target = output / rel
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(header + zlib.compress(virtual + physical, 9))


def manifests(game, output):
    for episode in ("TLAD", "TBoGT"):
        original = (game / episode / "content.dat").read_bytes()
        lines = original.splitlines(keepends=True)
        indices = [
            i
            for i, line in enumerate(lines)
            if line.split() == [b"FONTTXDR", b"pc/textures/fonts_r.wtd"]
        ]
        if len(indices) != 1 or any(
            line.split()[:1] in ([b"FONTDATJ"], [b"FONTTXDJ"]) for line in lines
        ):
            raise ValueError(f"Unexpected font declarations in {episode}")
        i = indices[0] + 1
        nl = b"\r\n" if lines[i - 1].endswith(b"\r\n") else b"\n"
        lines[i:i] = [
            b"FONTDATJ common/data/fonts_j.dat" + nl,
            b"FONTTXDJ pc/textures/fonts_j.wtd" + nl,
        ]
        target = output / episode / "content.dat"
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(b"".join(lines))
        assert original == b"".join(lines[:i] + lines[i + 2 :])
