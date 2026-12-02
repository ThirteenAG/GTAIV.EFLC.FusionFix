import hashlib
from pathlib import Path
import struct
import subprocess
import zlib

# Member extents in Japanese EFLC (Xbox 360 media ID 198350D4).
# Only these seven members are read. Check their digests before interpreting any data.
MEMBERS = {
    "common": [
        (
            "text/japanese.gxt",
            2551808,
            3029014,
            3029014,
            "447c9866b6be079fa2a031cf7b85c31ba3ffb9dbbe9a4706e3ba474a5a04f10e",
        ),
    ],
    "DLC1": [
        (
            "xbox360/textures/fonts.xtd",
            8261632,
            756841,
            756841,
            "dba05565d72db89e7c62b5fce1aa484b30d412fefa31eee647b1a34641497f24",
        ),
        (
            "common/text/japanese.gxt",
            253952,
            896096,
            896096,
            "4b4a4b676e1f055be82ce306fd8fa7ef78499f48144bcaccdecd6d11591c025e",
        ),
        (
            "common/data/fonts.dat",
            36864,
            3731,
            17290,
            "f1d345621e930adddadd70f23e3ad553e1dc0100ba197f5d4c6f40607d455239",
        ),
    ],
    "DLC2": [
        (
            "xbox360/textures/fonts.xtd",
            5404672,
            732711,
            732711,
            "b672145b3c2d39abcfbb73550be94b5cec94b15aa7715c2996bfcc66889bf5c3",
        ),
        (
            "common/text/japanese.gxt",
            542720,
            1127504,
            1127504,
            "1d1c52a90081908e8e765f97b69b5b0ccf749a3503c1cb95d33f8053555189f8",
        ),
        (
            "common/data/fonts.dat",
            32768,
            3751,
            17345,
            "13fa634779f35b70a1672f2993a2713b4a0e51c755f0714af7f32c6c9c5c9e4b",
        ),
    ],
}


def extract_members(disc, output):
    for group, members in MEMBERS.items():
        archive = disc / ("common.rpf" if group == "common" else group + "/DLC.rpf")
        with archive.open("rb") as fp:
            for name, offset, stored, size, digest in members:
                fp.seek(offset)
                data = fp.read(stored)
                if stored != size:
                    data = zlib.decompress(data, -15)
                if len(data) != size or hashlib.sha256(data).hexdigest() != digest:
                    raise ValueError(f"{archive}: expected the Japanese EFLC disc member {name}")
                target = output / group / name
                target.parent.mkdir(parents=True, exist_ok=True)
                target.write_bytes(data)


def unpack_xtd(path, temp):
    data = path.read_bytes()
    assert data[:8] == b"RSC\x05\x07\0\0\0" and data[12:16] == bytes.fromhex("0ff512ef")
    (flags,) = struct.unpack_from("<I", data, 8)
    cpu_size = (flags & 0x7FF) << (8 + ((flags >> 11) & 15))
    gpu_size = ((flags >> 15) & 0x7FF) << (8 + ((flags >> 26) & 15))
    # Windows' cabinet decoder accepts the disc's LZX frames with a 128 KiB window.
    # Give it a single member, preserving the compressed bytes and each frame boundary.
    blocks = bytearray()
    pos = 20
    count = 0
    total = 0
    while pos < len(data):
        if data[pos] == 255:
            unpacked, packed = struct.unpack_from(">HH", data, pos + 1)
            pos += 5
        else:
            (packed,) = struct.unpack_from(">H", data, pos)
            unpacked = 32768
            pos += 2
        assert 0 < packed <= len(data) - pos and 0 < unpacked <= 32768
        blocks.extend(struct.pack("<IHH", 0, packed, unpacked) + data[pos : pos + packed])
        pos += packed
        total += unpacked
        count += 1
    assert total == cpu_size + gpu_size
    member = struct.pack("<IIHHHH", total, 0, 0, 0x21, 0, 32) + b"fonts.bin\0"
    first_block = 44 + len(member)
    header = b"MSCF" + struct.pack(
        "<5IBB5H", 0, first_block + len(blocks), 0, 44, 0, 3, 1, 1, 1, 0, 0, 0
    )
    cab = temp / "fonts.cab"
    cab.write_bytes(header + struct.pack("<IHH", first_block, count, 0x1103) + member + blocks)
    decoded = temp / "fonts.bin"
    subprocess.run(
        ["expand.exe", cab.name, decoded.name], cwd=temp, check=True, stdout=subprocess.DEVNULL
    )
    payload = decoded.read_bytes()
    assert len(payload) == total
    return payload[:cpu_size], payload[cpu_size:]


formats = {18: (b"DXT1", 8), 19: (b"DXT3", 16), 20: (b"DXT5", 16)}


def tiled_block(x, y, blocks_wide, block_size):
    # Xbox 360 texture tile addressing, in BC blocks.
    pitch_shift = block_size.bit_length() - 1
    pitch_tiles = (blocks_wide + 31) // 32
    macro = ((x // 32) + (y // 32) * pitch_tiles) << (pitch_shift + 7)
    micro = ((x & 7) + ((y & 6) << 2)) << pitch_shift
    addr = (
        macro
        + ((micro & ~15) << 1)
        + (micro & 15)
        + ((y & 8) << (pitch_shift + 3))
        + ((y & 1) << 4)
    )
    return (
        ((addr & ~511) << 3)
        + ((addr & 448) << 2)
        + (addr & 63)
        + ((y & 16) << 7)
        + ((((y & 8) >> 2) + (x >> 3)) % 4 << 6)
    )


def extract_texture(cpu, gpu, texture):
    name_ptr, fetch_ptr = (v & 0xFFFFFFF for v in struct.unpack_from(">II", cpu, texture + 0x14))
    name = Path(cpu[name_ptr : cpu.index(0, name_ptr)].decode("ascii")).name
    assert name.endswith(".dds")
    fetch = struct.unpack_from(">13I", cpu, fetch_ptr)
    address, dimensions = fetch[8:10]
    width = (dimensions & 0x1FFF) + 1
    height = ((dimensions >> 13) & 0x1FFF) + 1
    fourcc, block_size = formats[address & 63]
    assert ((address >> 6) & 3) == 1, "Expected 8-in-16 GPU byte order"
    start = address & 0x0FFFF000
    blocks_wide, blocks_high = (width + 3) // 4, (height + 3) // 4
    linear = bytearray(blocks_wide * blocks_high * block_size)
    for y in range(blocks_high):
        for x in range(blocks_wide):
            i = start + tiled_block(x, y, blocks_wide, block_size)
            j = (y * blocks_wide + x) * block_size
            assert i + block_size <= len(gpu)
            linear[j : j + block_size] = gpu[i : i + block_size]
    linear[0::2], linear[1::2] = linear[1::2], linear[0::2]
    fields = [124, 0x81007, height, width, len(linear), 0, 1] + [0] * 11
    fields += [32, 4, int.from_bytes(fourcc, "little")] + [0] * 5 + [0x1000] + [0] * 4
    dds = b"DDS " + struct.pack("<31I", *fields) + linear
    return name, dds


def extract_fonts(folder):
    for group in ("DLC1", "DLC2"):
        target = folder / group
        cpu, gpu = unpack_xtd(target / "xbox360/textures/fonts.xtd", target)
        table, count = struct.unpack_from(">IH", cpu, 0x18)
        for (texture,) in struct.iter_unpack(
            ">I", cpu[table & 0xFFFFFFF : (table & 0xFFFFFFF) + 4 * count]
        ):
            name, data = extract_texture(cpu, gpu, texture & 0xFFFFFFF)
            (target / name).write_bytes(data)
