from pathlib import Path
import hashlib
import json
import struct
import re
import unicodedata


def read(p):
    b = p.read_bytes()
    assert b[:4] in (b"\x04\x00\x10\x00", b"\x04\x00\x08\x00"), (p, b[:4])
    width = b[2] // 8
    terminator = b"\0" * width
    if b[4:8] == b"TABL":
        size = struct.unpack_from("<I", b, 8)[0]
        assert size % 12 == 0 and 12 + size <= len(b)
        table_rows = [
            (b[i : i + 8].split(b"\0")[0].decode("ascii"), struct.unpack_from("<I", b, i + 8)[0])
            for i in range(12, 12 + size, 12)
        ]
    else:
        assert b[4:8] == b"TKEY"
        table_rows = [("MAIN", 4)]
    tables = {}
    for name, off in table_rows:
        if b[off : off + 4] != b"TKEY":
            assert b[off : off + 8].rstrip(b"\0").decode("ascii") == name
            off += 8
        assert b[off : off + 4] == b"TKEY"
        ksize = struct.unpack_from("<I", b, off + 4)[0]
        assert ksize % 8 == 0
        keys = [struct.unpack_from("<II", b, j) for j in range(off + 8, off + 8 + ksize, 8)]
        doff = off + 8 + ksize
        assert b[doff : doff + 4] == b"TDAT"
        dsize = struct.unpack_from("<I", b, doff + 4)[0]
        data = b[doff + 8 : doff + 8 + dsize]
        assert len(data) == dsize
        entries = {}
        for stringoff, key in keys:
            assert stringoff < len(data)
            end = stringoff
            while end + width <= len(data) and data[end : end + width] != terminator:
                end += width
            assert end + width <= len(data), "Unterminated GXT string"
            entries[key] = data[stringoff:end]
        tables[name] = entries
    return tables


def jenkins(s):
    h = 0
    for b in s.lower().encode("ascii"):
        h = ((h + b) * 1025) & 0xFFFFFFFF
        h ^= h >> 6
    h = (h * 9) & 0xFFFFFFFF
    return ((h ^ (h >> 11)) * 32769) & 0xFFFFFFFF


def write_gxt(tables):
    table_entries = bytearray()
    payload = bytearray()
    for name, rows in tables.items():
        if len(payload) % 4:
            payload.extend(bytes((-len(payload)) % 4))
        named = name.encode().ljust(8, b"\0")
        table_entries += struct.pack("<8sI", named, 12 + len(tables) * 12 + len(payload))
        if name != "MAIN":
            payload += named
        keys = bytearray()
        data = bytearray()
        locations = {}
        for key, line in rows.items():
            if line not in locations:
                locations[line] = len(data)
                data += line + b"\0\0"
            keys += struct.pack("<II", locations[line], key)
        payload += b"TKEY" + struct.pack("<I", len(keys)) + keys
        payload += b"TDAT" + struct.pack("<I", len(data)) + data
    return b"\x04\0\x10\0TABL" + struct.pack("<I", len(table_entries)) + table_entries + payload


def words(raw):
    return struct.unpack(f"<{len(raw) // 2}H", raw)


def native_extend(original, new_rows):
    # Add entries to the original key/data blocks while copying each untouched table byte-for-byte.
    # Existing indices, offsets in TDAT, unusual MAIN ordering and per-table padding are preserved.
    header_size = struct.unpack_from("<I", original, 8)[0]
    toc_end = 12 + header_size
    positions = [struct.unpack_from("<8sI", original, i) for i in range(12, toc_end, 12)]
    out = bytearray(original[:toc_end])
    for pos, (field, start) in enumerate(positions):
        table = field.rstrip(b"\0").decode()
        end = positions[pos + 1][1] if pos + 1 < len(positions) else len(original)
        while len(out) % 4:
            out += b"\0"
        struct.pack_into("<I", out, 20 + 12 * pos, len(out))
        block = original[start:end]
        extra = new_rows.get(table, {})
        if not extra:
            out += block
            continue
        begin = 0 if table == "MAIN" else 8
        assert block[begin : begin + 4] == b"TKEY"
        sz = struct.unpack_from("<I", block, begin + 4)[0]
        oldkeys = block[begin + 8 : begin + 8 + sz]
        dk = begin + 8 + sz
        assert block[dk : dk + 4] == b"TDAT"
        dsize = struct.unpack_from("<I", block, dk + 4)[0]
        data = bytearray(block[dk + 8 : dk + 8 + dsize])
        keys = list(struct.iter_unpack("<II", oldkeys))
        assert not {k for _, k in keys} & extra.keys()
        for k, raw in extra.items():
            keys.append((len(data), k))
            data += raw + b"\0\0"
        if table != "MAIN":
            keys.sort(key=lambda r: r[1])
        newkeys = b"".join(struct.pack("<II", *v) for v in keys)
        out += (
            block[:begin]
            + b"TKEY"
            + struct.pack("<I", len(newkeys))
            + newkeys
            + b"TDAT"
            + struct.pack("<I", len(data))
            + data
        )
    return bytes(out)


LINKS = {
    "TLAD": [
        ("EML13", "E1M_3_0", "JEM_3_0", "www.angelsofdeathonline.com"),
        ("EML18", "E1M_8_2", "JEM_8_2", "www.killdebtdead.com"),
    ],
    "TBoGT": [("EML14", "E1M_4_0", "JEM_4_0", "www.youvebeencelebinated.com")],
}


def anchor(url):
    return f'<a href="{url}">{url}</a>'


def add_link_text(episode, tables):
    keys = {key for table in tables.values() for key in table}
    for name, original, suffix, url in LINKS[episode]:
        prefix = anchor(url).encode("utf-16-le")
        raw = tables[name][jenkins(original)]
        key = jenkins(suffix)
        assert key not in keys and raw.startswith(prefix + b" \x00")
        tables[name][key] = raw[len(prefix) :]
        tables[name] = dict(sorted(tables[name].items()))
        keys.add(key)


def add_aliases(episode, tables, expected):
    before = {key for rows in tables.values() for key in rows}
    added = 0
    base_game = episode == "IV"
    table_prefix, reply_prefix, limit = ("EBK", "ER", 17) if base_game else ("EML1", "E1R", 10)
    for table, rows in list(tables.items()):
        if not table.startswith(table_prefix) or not table[len(table_prefix) :].isdigit():
            continue
        sender = int(table[len(table_prefix) :])
        # The saved message ID occupies 14 bits; the bottom reply suffix is the choice.
        existing = set(rows)
        for message in range(1 << 14):
            for choice in (0, 1):
                name = f"{reply_prefix}_{sender}_{message}_{choice}"
                key = jenkins(name)
                if key not in existing:
                    continue
                raw = rows[key]
                for length in range(1, len(raw) // 2 + 1):
                    prefix = raw[: length * 2]
                    if not misread(prefix):
                        continue
                    alias = f"{name}_{length}"
                    assert length < limit and len(alias) < 16 and jenkins(alias) not in before
                    rows[jenkins(alias)] = prefix
                    added += 1
                    before.add(jenkins(alias))
        tables[table] = dict(sorted(rows.items()))
    assert added == expected


def misread(raw):
    # CHtmlDataNode's PC constructor probes particular raw bytes before choosing a copier.
    probes = (
        (4, 1),
        (8, 5),
        (12, 9),
        (20, 17),
        (26, 23),
        (34, 31),
        (46, 43),
        (58, 55),
        (64, 61),
        (76, 73),
    )
    narrow = (
        not raw or raw[0] != 0 and all(len(raw) < length or raw[index] for length, index in probes)
    )
    if not narrow:
        return False
    return b"".join(bytes((c, 0)) for c in raw.split(b"\0", 1)[0]) != raw


def encode_authored(s, layout, pc_codec, xbox_codec):
    char_to_pc = {chr(v): k for k, v in reversed(list(pc_codec.items()))}
    for raw, pc in layout.items():
        char_to_pc.setdefault(chr(xbox_codec[raw]), pc)
    vals = []
    for chunk in re.split(r"(~[^~]+~)", s):
        if re.fullmatch(r"~[^~]+~", chunk):
            vals.extend(ord(c) | 0x8000 for c in chunk)
        else:
            for c in chunk:
                if c not in char_to_pc and "！" <= c <= "～":
                    c = unicodedata.normalize("NFKC", c)
                vals.append(ord(c) if ord(c) < 128 else char_to_pc[c])
    return struct.pack(f"<{len(vals)}H", *vals)


EPISODES = {"iv": ("", ""), "tlad": ("TLAD", "DLC1"), "tbogt": ("TBoGT", "DLC2")}
HERE = Path(__file__).resolve().parent


def glyph_maps():
    unicode_map = {}
    layouts = {"TLAD": {}, "TBoGT": {}}
    for line in (HERE / "glyphs.txt").read_text().splitlines():
        if line.startswith("#"):
            continue
        code, character, *slots = line.split()
        code = int(code, 16)
        unicode_map[code] = int(character, 16)
        for layout, slot in zip(layouts.values(), slots):
            if slot != "-":
                layout[code] = int(slot, 16)
    return unicode_map, layouts


def entry(rule, sources, layout, pc_codec, xbox_codec, english):
    if "text" in rule or "english" in rule:
        if "text" in rule:
            value = rule["text"]
        else:
            value = "".join(chr(word & 0x7FFF) for word in words(english))
        return encode_authored(value, layout, pc_codec, xbox_codec)
    tag, table, key = rule["from"]
    raw = sources[tag][table][int(key, 16)]
    if "edits" in rule:
        value = "".join(chr(v & 0x7FFF if v & 0x8000 else xbox_codec.get(v, v)) for v in words(raw))
        for start, end, replacement in reversed(rule["edits"]):
            value = value[:start] + replacement + value[end:]
        return encode_authored(value, layout, pc_codec, xbox_codec)
    if tag != "pc_iv":
        units = [v if v < 128 or v & 0x8000 else layout[v] for v in words(raw)]
        raw = struct.pack(f"<{len(units)}H", *units)
    controls = rule.get("controls", {})
    if controls:

        def replace(match):
            token = match.group()
            plain = "".join(chr(ord(c) & 0x7FFF) for c in token)
            high = ord(token[0]) & 0x8000
            return "".join(chr(ord(c) | high) for c in controls.get(plain, plain))

        raw = re.sub(r"[~\u807e][^~\u807e]+[~\u807e]", replace, raw.decode("utf-16-le")).encode(
            "utf-16-le"
        )
    return raw


# The recipes address the stock tables and preserve the base game's original layout.
STOCK_TEXT = {
    "common/text/japanese.gxt": "af427d0a41257be5a06e03d3313a17b9b236fbc53bcb56ca31af51b8a7d8c1ff",
    "TLAD/common/text/american.gxt": "3764f312fc3810ea18dd1a16acf9091443b4afb0d0bcbc0096aafbfed806fbec",
    "TBoGT/common/text/american.gxt": "c2ac29c1d0bfc623a60cd5e4eed17de7c73ed3fc6003e2c1680e7a6bce8e1994",
}


def build(game, donor, output, repo):
    for relative, digest in STOCK_TEXT.items():
        if hashlib.sha256((game / relative).read_bytes()).hexdigest() != digest:
            raise ValueError(f"Expected the original Complete Edition text file: {relative}")
    xbox_codec, layouts = glyph_maps()
    codec_file = repo / "tools/GXTCompiler/tables/iv_table_jpn_pc.txt"
    pc_codec = {}
    for row in codec_file.read_text(encoding="utf-8-sig").splitlines():
        if "=" in row:
            char, slot = row.split("=")
            pc_codec[int(slot, 16)] = int(char, 16)
    original = game / "common/text/japanese.gxt"
    sources = {"pc_iv": read(original)}
    for ep, (_, folder) in EPISODES.items():
        sources["xbox_" + ep] = read(donor / folder / "common/text/japanese.gxt")
    for ep, (folder, _) in EPISODES.items():
        rules = json.loads((HERE / (ep + ".json")).read_text(encoding="utf-8"))
        if ep == "iv":
            layout = {k: v for k, v in layouts["TLAD"].items() if v <= max(pc_codec)}
            base = sources["pc_iv"]
            physical = {name.upper(): name for name in base}
            additions = {
                physical[table.upper()]: {
                    int(key, 16): entry(rule, sources, layout, pc_codec, xbox_codec, None)
                    for key, rule in rows.items()
                }
                for table, rows in rules.items()
            }
            mail = {name: dict(rows) for name, rows in base.items()}
            add_aliases("IV", mail, 226)
            for name, rows in mail.items():
                additions.setdefault(name, {}).update(
                    (k, v) for k, v in rows.items() if k not in base[name]
                )
            data = native_extend(original.read_bytes(), additions)
        else:
            layout = layouts[folder]
            tables = read(game / folder / "common/text/american.gxt")
            for table, rows in tables.items():
                overrides = rules.get(table, {})
                for key, en in rows.items():
                    label = f"{key:08X}"
                    rule = overrides.get(label, {"from": ["xbox_" + ep, table, label]})
                    rows[key] = entry(rule, sources, layout, pc_codec, xbox_codec, en)
            add_link_text(folder, tables)
            add_aliases(folder, tables, 52 if ep == "tlad" else 53)
            data = write_gxt(tables)
        target = output / folder / "common/text/japanese.gxt"
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(data)
