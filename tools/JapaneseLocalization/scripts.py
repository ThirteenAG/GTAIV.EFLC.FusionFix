from pathlib import Path
import hashlib
import struct
import re
from Crypto.Cipher import AES

from gxt import LINKS, anchor

NATIVE_SOURCE = Path(__file__).resolve().parents[2] / "source/natives.ixx"
HASHES = {
    name: int(value, 16)
    for name, value in re.findall(
        r"^\s*([A-Z0-9_]+) = 0x([\dA-Fa-f]+),", NATIVE_SOURCE.read_text(), re.M
    )
}


def require(test, message):
    if not test:
        raise ValueError(message)


def executable_key(exe):
    data = exe.read_bytes()
    if (
        hashlib.sha256(data).hexdigest()
        != "8ed78206c4b95393c5eb14fb5ee7b5f2337264a493772eb9cc84a1668100e004"
    ):
        raise ValueError(
            "The script builder requires an unmodified Complete Edition 1.2.0.59 GTAIV.exe."
        )
    # The archive key in the verified PC executable.
    offset = 0xC5B73C
    return data[offset : offset + 32]


def archive_entries(path, cipher, wanted):
    """Read directory + requested payloads only; reject malformed boundaries."""
    with path.open("rb") as f:
        size = path.stat().st_size
        h = f.read(20)
        require(len(h) == 20, "short IMG header")
        encrypted = h[:4] != struct.pack("<I", 0xA94E2A52)
        if encrypted:
            h = cipher.decrypt(h[:16]) + h[16:]
        magic, version, count, toc_size, stride, _ = struct.unpack("<4I2H", h)
        require((magic, version, stride) == (0xA94E2A52, 3, 16), "unsupported IMG header")
        require(
            16 * count <= toc_size <= min(size - 20, (64 * 1024 * 1024)),
            "invalid IMG directory size",
        )
        entries, names = f.read(16 * count), f.read(toc_size - 16 * count)
        if encrypted:
            entries, names = cipher.decrypt(entries), cipher.decrypt(names)
        pos = 0
        for i in range(count):
            end = names.find(b"\0", pos)
            require(end >= pos and end - pos <= 255, "invalid IMG filename")
            name = names[pos:end].decode("ascii").lower()
            pos = end + 1
            if name not in wanted:
                continue
            flags, kind, block, blocks, pad = struct.unpack_from("<IIIHH", entries, 16 * i)
            length = blocks * 2048 - (pad & 0x7FF) if flags & 0xC0000000 else flags
            offset = block * 2048
            require(
                0 < length <= (64 * 1024 * 1024)
                and offset >= 20 + toc_size
                and offset + length <= size,
                "invalid IMG entry extent",
            )
            f.seek(offset)
            yield name, f.read(length)


class ScriptCipher:
    def __init__(self, exe):
        self.cipher = AES.new(executable_key(exe), AES.MODE_ECB)

    def transform(self, data, operation):
        size = len(data) & ~15
        blocks = bytes(data[:size])
        for _ in range(16):
            blocks = operation(blocks)
        return blocks + data[size:]

    def decrypt(self, data):
        return self.transform(data, self.cipher.decrypt)

    def encrypt(self, data):
        return self.transform(data, self.cipher.encrypt)


def script_code(data, cipher):
    (size,) = struct.unpack_from("<I", data, 4)
    return cipher.decrypt(data[24 : 24 + size])


def instructions(code):
    # GTA IV SCO instruction widths per Flitskikker/SCO-ToolBox clsSCO.cs.
    pos = 0
    while pos < len(code):
        op = code[pos]
        size = {34: 5, 35: 5, 36: 5, 40: 3, 41: 5, 42: 5, 45: 7, 46: 5, 47: 4, 48: 3}.get(op, 1)
        if op == 66:
            size = 2 + 8 * code[pos + 1]
        elif op == 67:
            size = 2 + code[pos + 1]
        assert pos + size <= len(code), (pos, size, len(code))
        yield pos, code[pos : pos + size]
        pos += size


def native(name, args, returns):
    return bytes([45, args, returns]) + struct.pack("<I", HASHES[name])


def jump(op, target):
    return bytes([op]) + struct.pack("<I", target)


def pushf(v):
    return bytes([42]) + struct.pack("<f", v)


def pad_instructions(length):
    # RAGE's IV interpreter rejects opcode 0. Preserve original code offsets with
    # stack-neutral instructions: PUSH_0, DROP, or PUSH_0, NOT, DROP for an odd length.
    if length % 2:
        assert length >= 3
        return b"\x60\x06\x2c" + b"\x60\x2c" * ((length - 3) // 2)
    return b"\x60\x2c" * (length // 2)


def targets(code):
    out = set()
    for _, b in instructions(code):
        if b[0] in (34, 35, 36, 46):
            out.add(struct.unpack_from("<I", b, 1)[0])
        if b[0] == 66:
            for i in range(b[1]):
                out.add(struct.unpack_from("<I", b, 6 + i * 8)[0])
    return out


class Script:
    def __init__(self, data, c):
        assert data[:4] == b"scr\x0e"
        self.original = data
        self.code = bytearray(script_code(data, c))
        n = len(self.code)
        assert c.encrypt(self.code) == data[24 : 24 + n]
        self.ins = dict(instructions(self.code))
        self.destinations = targets(self.code)
        self.old_size = n
        self.helpers = {}

    def conditional(self, predicate, args, returns, when_true, otherwise):
        # Appended functions leave all existing script addresses and saved PCs stable.
        definition = (predicate, args, returns, when_true, otherwise)
        if definition not in self.helpers:
            addr = len(self.code)
            entry = bytes([47, args, args + 2, 0]) + native(predicate, 0, 1)
            leave = bytes([48, args, returns])
            fallback = addr + len(entry) + 5 + len(when_true) + len(leave)
            self.code.extend(entry + jump(35, fallback) + when_true + leave + otherwise + leave)
            self.helpers[definition] = addr
        return jump(46, self.helpers[definition])

    def replace_for_language(self, sites, old, args, returns, when_japanese, otherwise):
        call = self.conditional("IS_JAPANESE_VERSION", args, returns, when_japanese, otherwise)
        for site in sites:
            end = site + len(old)
            assert site in self.ins and end in self.ins and self.code[site:end] == old
            assert not self.destinations.intersection(range(site + 1, end))
            self.code[site:end] = call + pad_instructions(len(old) - 5)

    def fonts(self, count):
        op = native("SET_TEXT_FONT", 1, 0)
        sites = [p for p, b in self.ins.items() if b == op]
        assert len(sites) == count
        self.replace_for_language(sites, op, 1, 0, b"\x62" + op, b"\x36\x31" + op)

    def floats(self, entries):
        for old, new, sites in entries:
            self.replace_for_language(sites, pushf(old), 0, 1, pushf(new), pushf(old))

    def hd_value(self, hd, standard):
        return self.conditional("GET_IS_HIDEF", 0, 1, pushf(hd), pushf(standard))

    def panel_width(self, getter, sites):
        # A save may restore pre-localization script statics. The Japanese disc
        # chooses the panel width by display mode whenever the sprite is drawn.
        old = jump(46, getter)
        assert [at for at, b in self.ins.items() if b == old] == sites
        self.replace_for_language(sites, old, 0, 1, self.hd_value(0.367, 0.405), old)

    def stats_text_scale(self, count):
        old = pushf(0.207) + pushf(0.329)
        full = old + native("SET_TEXT_SCALE", 2, 0)
        sites = [at for at in self.ins if self.code[at : at + len(full)] == full]
        assert len(sites) == count
        japanese = self.conditional("GET_IS_HIDEF", 0, 2, old, pushf(0.230) + pushf(0.372))
        self.replace_for_language(sites, old, 0, 2, japanese, old)

    def seal(self, c):
        assert targets(self.code).issubset(dict(instructions(self.code)).keys())
        new = (
            self.original[:4]
            + struct.pack("<I", len(self.code))
            + self.original[8:24]
            + c.encrypt(self.code)
            + self.original[24 + self.old_size :]
        )
        assert script_code(new, c) == self.code
        return new


def git_blob(data):
    return hashlib.sha1(b"blob " + str(len(data)).encode() + b"\0" + data).hexdigest()


def archive(rows):
    names = b"".join(n.encode() + b"\0" for n in rows)
    n = len(rows)
    length = 16 * n + len(names)
    sector = (20 + length + 2047) // 2048
    toc, body = bytearray(), bytearray()
    for blob in rows.values():
        sectors = (len(blob) + 2047) // 2048
        toc.extend(struct.pack("<IIIHH", len(blob), 0, sector, sectors, 0))
        body.extend(blob + bytes(sectors * 2048 - len(blob)))
        sector += sectors
    head = struct.pack("<4I2H", 0xA94E2A52, 3, n, length, 16, 0xE9) + toc + names
    img = head + bytes(-len(head) % 2048) + body
    for i, (name, data) in enumerate(rows.items()):
        size, kind, start, blocks, _ = struct.unpack_from("<IIIHH", img, 20 + 16 * i)
        assert size == len(data) and img[start * 2048 : start * 2048 + size] == data
    return img


FULL_LABELS = {
    "IV": (0x7E6, 0x45D, (0x7F9, 0xBDD)),
    "TLAD": (0x867, 0x4AE, (0x89F, 0xCCA)),
    "TBoGT": (0x849, 0x490, (0x881, 0xCAC)),
}


def literal(value):
    encoded = value.encode("ascii") + b"\x00"
    return bytes([67, len(encoded)]) + encoded


def fix_anchors(script, ep):
    append = native("ADD_STRING_TO_HTML_SCRIPT_OBJECT", 2, 0)
    markup = native("ADD_TO_HTML_SCRIPT_OBJECT", 2, 0)
    compare = native("COMPARE_STRING", 2, 1)
    sites = [p for p, b in script.ins.items() if b == append]
    assert len(sites) == 1
    site = sites[0]
    assert script.code[site - 5 : site] == bytes.fromhex("36 31 31 37 31")
    leave = bytes([48, 2, 0])
    assert script.code[site + 7 : site + 10] == leave
    obj, key = bytes.fromhex("36 31"), bytes.fromhex("37 31")
    address = len(script.code)
    helper = bytearray([47, 2, 4, 0])
    for _, original, suffix, url in LINKS[ep]:
        guard = key + literal(original) + compare
        body = obj + literal(anchor(url)) + markup + obj + literal(suffix) + append + leave
        next_test = address + len(helper) + len(guard) + 5 + len(body)
        helper.extend(guard + jump(35, next_test) + body)
    helper.extend(obj + key + append + leave)
    script.code.extend(helper)
    script.code[site : site + 7] = jump(46, address) + pad_instructions(2)


def fix_full_labels(script, ep):
    regular, named, sites = FULL_LABELS[ep]
    assert script.ins[named][:2] == bytes([47, 3])
    assert literal('<text name="') in script.code[named : named + 180]
    args = bytes.fromhex("36 31 37 31")
    call = jump(46, regular)
    script.replace_for_language(
        sites, call, 2, 0, args + bytes([95]) + jump(46, named), args + call
    )


REPLY_PREFIX_SITES = {
    "IV": (0x783, 0x45D, 0x1058),
    "TLAD": (0x804, 0x4AE, 0x2C34),
    "TBoGT": (0x7E6, 0x490, 0x1152),
}


def fix_prefixes(script, builder, named, site, limit=10):
    partial = native("ADD_FIRST_N_CHARACTERS_OF_STRING_TO_HTML_SCRIPT_OBJECT", 3, 0)
    exists = native("DOES_TEXT_LABEL_EXIST", 1, 1)
    arg0, arg1, arg2, buffer = (
        bytes.fromhex("36 31"),
        bytes.fromhex("37 31"),
        bytes.fromhex("38 31"),
        bytes([59]),
    )
    leave = bytes([48, 3, 0])
    assert [i for i, b in script.ins.items() if b == partial] == [site]
    assert script.code[builder : builder + 10] == bytes.fromhex("2f 05 07 00 37 31 36 31 45 10")
    assert script.code[named : named + 4] == bytes.fromhex("2f 03 09 00")
    # Three arguments, two frame slots, and the same 16-byte local as the stock named-text helper.
    start = len(script.code)
    head = bytes.fromhex("2f 03 09 00")
    # Alias lookups apply only to character counts on which the constructor can misclassify a real reply.
    count_check = arg2 + bytes([96 + limit, 12])
    make_name = buffer + arg1 + arg2 + bytes([95, 95]) + jump(46, builder)
    check_alias = buffer + exists
    # The named helper takes a pointer to the HTML object ID. The standard native takes its value.
    show_alias = bytes([54]) + buffer + bytes([95]) + jump(46, named) + leave
    fallback = start + len(head + count_check + make_name + check_alias + show_alias) + 10
    code = (
        head
        + count_check
        + jump(35, fallback)
        + make_name
        + check_alias
        + jump(35, fallback)
        + show_alias
    )
    assert start + len(code) == fallback
    script.code.extend(code + arg0 + arg1 + arg2 + partial + leave)
    script.code[site : site + 7] = jump(46, start) + pad_instructions(2)
    return start


# Git blob identities for the script revisions with the instruction sites below.
SCRIPT_BLOBS = {
    "TLAD": {
        "ability_stats": "bfd0689e1230cdee52b94d89b576314db0005fce",
        "recurringloststats": "fc53fbb6d8732eb2e898f54929c3c36f6d092caa",
        "webemail": "3ba13435e08190fa86cadc615c38edf268c829fe",
        "puzzle": "6c336b0172b9571ee40c69e0c88e84b6be174f24",
        "policetest": "458c187791783282208a63f3cb974ccc3bfc5f92",
    },
    "TBoGT": {
        "golf": "58c7d9173a42f4c565dd335ccc6ad7f5501ee0be",
        "puzzle": "3d3a28cbfc0453acd31d172b059139201710c597",
        "webemail": "e1dad12a3a4ed469a69694be0fda93010c9bb75d",
    },
    "IV": {"webemail": "85772cca4a26b262a2cac4bcb250f9330e4a4cb2"},
}


def localize_script(episode, name, data, cipher):
    script = Script(data, cipher)
    if name == "ability_stats":
        script.fonts(2)
        script.panel_width(0x617, [0x63B, 0x85B, 0x1F11, 0x1F30])
        script.stats_text_scale(20)
        for at, old, hd, sd in [
            (0x643, 0.137, 0.172, 0.188),
            (0x64B, 0.21, 0.265, 0.292),
            (0x653, 0.145, 0.18, 0.203),
        ]:
            script.replace_for_language([at], pushf(old), 0, 1, script.hd_value(hd, sd), pushf(old))
        script.floats(
            [
                (0.175, 0.228, [0x1FBE, 0x20B2, 0x20FC]),
                (0.203, 0.249, [0x1FD2, 0x20CC, 0x2110]),
            ]
        )
    elif name == "recurringloststats":
        script.fonts(1)
        script.panel_width(0x1464, [0x1488, 0x1493])
        script.stats_text_scale(3)
        script.floats([(0.175, 0.228, [0x169E, 0x1D46]), (0.203, 0.249, [0x16AE, 0x1D4C])])
    elif name == "golf":
        script.fonts(1)
    elif name == "webemail":
        old = native("GET_FIRST_N_CHARACTERS_OF_STRING", 2, 1) + native(
            "ADD_TO_HTML_SCRIPT_OBJECT", 2, 0
        )
        new = native("ADD_FIRST_N_CHARACTERS_OF_STRING_TO_HTML_SCRIPT_OBJECT", 3, 0)
        args = b"\x36\x31\x37\x31\x38\x31"
        if episode == "TLAD":
            script.replace_for_language([0x1145], old, 3, 0, args + new, args + old)
        if episode != "IV":
            fix_anchors(script, episode)
        fix_full_labels(script, episode)
        builder, named, site = REPLY_PREFIX_SITES[episode]
        # TLAD's Japanese prefix native is inside the conditional appended above.
        script.ins = dict(instructions(script.code))
        prefix = fix_prefixes(script, builder, named, site, 17 if episode == "IV" else 10)
        if episode == "IV":
            # Base IV calls its renderer for every language; both episodes already gate it.
            script.code[site : site + 5] = script.conditional(
                "IS_JAPANESE_VERSION", 3, 0, args + jump(46, prefix), args + new
            )
    elif name == "policetest":
        # Match the corresponding Japanese branches in the stock PC IV and TBoGT
        # terminal. Both accept five arguments and only scale the horizontal axis.
        op = native("SET_TEXT_SCALE", 2, 0)
        args = b"\x36\x31\x37\x31"
        script.replace_for_language(
            [0x5AAB], op, 2, 0, b"\x36\x31" + pushf(0.75) + b"\x10\x37\x31" + op, args + op
        )
        script.floats([(0.75, 0.56, [0x5AB9])])
    elif name == "puzzle":
        if episode == "TLAD":
            # The Japanese disc and TBoGT both omit the PC TLAD Japanese membership
            # in the English/Italian score-layout branch.
            extra = bytes.fromhex("2894003f31660820")
            expr = bytes.fromhex("2894003f3160082894003f31620820") + extra + bytes([35])
            at = script.code.find(expr)
            assert at != -1 and script.code.find(expr, at + 1) == -1
            at += len(expr) - len(extra) - 1
            assert (
                at in script.ins
                and at + len(extra) in script.ins
                and not script.destinations.intersection(range(at, at + len(extra)))
            )
            script.code[at : at + len(extra)] = pad_instructions(len(extra))
        # Balance the two gaps around the right-aligned HI SCORE column on PC.
        # The disc's .80 wrap leaves three pixels between HI SCORE and LEVEL at 720p.
        for slot, at in [
            (1257, 0x816B if episode == "TLAD" else 0x810D),
            (1263, 0x81A8 if episode == "TLAD" else 0x814A),
        ]:
            old = bytes([40]) + struct.pack("<H", slot) + bytes([63, 49])
            assert script.code[at + 5 : at + 12] == native("SET_TEXT_WRAP", 2, 0)
            script.replace_for_language([at], old, 0, 1, pushf(19 / 24), old)
    return script.seal(cipher)


def build(game, repo, output, cipher):
    script_root = repo / "data/update/GTAIV.EFLC.FusionFix"
    stock = dict(
        archive_entries(
            game / "TLAD/common/data/cdimages/script.img",
            cipher,
            {"ability_stats.sco", "recurringloststats.sco"},
        )
    )
    for episode, inputs in SCRIPT_BLOBS.items():
        folder = ("GTAIV" if episode == "IV" else episode.upper()) + ".FusionFix"
        rows = {}
        for name, digest in inputs.items():
            filename = name + ".sco"
            data = (
                stock[filename]
                if filename in stock
                else (script_root / folder / filename).read_bytes()
            )
            if git_blob(data) != digest:
                raise ValueError(f"Unsupported {episode} script revision: {filename}")
            rows[filename] = localize_script(episode, name, data, cipher)
        # The overloader mounts alphabetical IMG roots. Earlier members win duplicate script names.
        target = output / "Episodes.Japanese" / episode / "JapaneseUI.img"
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(archive(rows))
