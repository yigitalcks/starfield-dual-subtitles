"""A small reader for the game's .ba2 archives (general kind) and string tables, used by verify.py."""
import struct
import zlib


def index(path):
    """Returns (version, kind, {name: (position, packed size, size)}). Names are lower case with "/"."""
    with open(path, "rb") as file:
        magic, version, kind, count, names_at = struct.unpack("<4sI4sIQ", file.read(24))
        if magic != b"BTDX" or kind != b"GNRL":
            return version, kind, {}
        file.read({2: 8, 3: 12}.get(version, 0))
        records = [struct.unpack("<I4sIIQIII", file.read(36)) for _ in range(count)]
        file.seek(names_at)
        files = {}
        for record in records:
            (length,) = struct.unpack("<H", file.read(2))
            name = file.read(length).decode("utf8", "replace").replace("\\", "/").lower()
            files[name] = record[4:7]
        return version, kind, files


def read(path, entry):
    position, packed, size = entry
    with open(path, "rb") as file:
        file.seek(position)
        data = file.read(packed or size)
    return zlib.decompress(data) if packed else data


def strings(data):
    """Returns {id: text} of an .ilstrings file."""
    (count,) = struct.unpack_from("<I", data)
    texts_at = 8 + 8 * count
    result = {}
    for i in range(count):
        line, offset = struct.unpack_from("<II", data, 8 + 8 * i)
        start = texts_at + offset
        (length,) = struct.unpack_from("<I", data, start)
        result[line] = data[start + 4:start + 4 + length].rstrip(b"\0")
    return result
