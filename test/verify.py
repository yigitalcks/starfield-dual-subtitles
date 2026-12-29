"""Checks the output of game.exe with an implementation that shares no code with the mod.

Usage: verify.py <Starfield folder> <output file>
"""
import glob
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ba2

SCENARIO = 0xFFFFFFFF  # as SCENARIO_RECORD in game.c
FIRST, SECOND = b"#E0A040", b"#5AA9FF"  # default colours


def font(color, text):
    return b"<font color='" + color + b"'>" + text + b"</font>"


def tag(color, language):
    return font(color, b"[" + language.upper().encode() + b"]") + b" "


# How a line with two texts looks: (first language, second language, first text, second text)
LOOKS = {
    "dual": lambda l1, l2, a, b: tag(FIRST, l1) + a + b"<br>" + tag(SECOND, l2) + font(SECOND, b),
    "plain": lambda l1, l2, a, b: font(b"#112233", a) + b"<br>" + font(SECOND, b),
    "off": lambda l1, l2, a, b: a,
}
HINT = b"<br>" + font(SECOND, b"Choose the second subtitle's language: F1, Dual Subtitles")


def read_tables(game):
    tables = {}  # "starfield_en" -> {id: text}
    for path in sorted(glob.glob(os.path.join(game, "Data", "*.ba2"))):
        files = ba2.index(path)[2]
        for name, entry in files.items():
            if name.startswith("strings/") and name.endswith(".ilstrings"):
                tables[name[len("strings/"):-len(".ilstrings")]] = (path, entry)
    return tables


class Scenario:
    def __init__(self, title):
        self.title = title
        self.look, self.game, stored, shown = title.split()
        # the languages that were packed into the lines next to the game's own
        self.stored = [l for l in stored.split(",") if l not in ("-", self.game)]
        self.first, self.second = shown.split(",")

    def expected(self, text_in):
        """text_in(language) -> the official text of the line, b"" when there is none"""
        own = text_in(self.game)
        stored = {l: text_in(l) for l in self.stored if text_in(l)}
        if not own or (self.stored and all(t == own for t in stored.values())):
            return own  # the line was left as it is
        if self.look == "hint":
            return own + HINT
        packed = {self.game: own, **stored}

        def available(language):  # <Alias=...> is only replaced while the game loads a line
            late = text_in(language) if language != "-" else b""
            return packed.get(language) or (late if b"<" not in late else b"")

        def instead(*others):  # another text of the packed line
            return next(((l, t) for l, t in packed.items() if l not in others), (None, b""))

        one, two = (self.first, available(self.first)), (self.second, available(self.second))
        if not one[1]:
            one = instead(self.second)
        if not two[1] and self.second != "-":
            two = instead(self.first, one[0])
        if not one[1]:
            one, two = two, (None, b"")
        if not two[1] or one[1] == two[1]:
            return one[1]
        return LOOKS[self.look](one[0], two[0], one[1], two[1])


def main(game, output):
    data = open(output, "rb").read()
    files, loaded = read_tables(game), {}

    def table(name):
        if name not in loaded:
            loaded[name] = ba2.strings(ba2.read(*files[name])) if name in files else {}
        return loaded[name]

    plugins, scenario, position = [], None, 0
    checked = wrong = lines = 0

    def finish():
        if scenario:
            wanted = sum(len(table(f"{p}_{scenario.game}")) for p in plugins)
            print(f"{scenario.title:28} {lines} lines")
            assert lines == wanted, f"{wanted} lines expected"

    while position < len(data):
        index, line, length = struct.unpack_from("<III", data, position)
        text = data[position + 12:position + 12 + length]
        position += 12 + length
        if index == SCENARIO and line == 1:
            plugins = text.decode().lower().split()
            continue
        if index == SCENARIO:
            finish()
            scenario, lines = Scenario(text.decode()), 0
            continue
        plugin = plugins[index]
        wanted = scenario.expected(lambda language: table(f"{plugin}_{language}").get(line, b""))
        lines += 1
        checked += 1
        if text != wanted:
            wrong += 1
            if wrong <= 5:
                print("WRONG", scenario.title, plugin, hex(line), text, wanted, sep="\n  ")
    finish()
    print(f"{checked} lines checked, {wrong} wrong")
    return checked == 0 or wrong > 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1], sys.argv[2]))
