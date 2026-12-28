# Dual Subtitles

An SFSE plugin for Starfield that shows dialogue subtitles in two official languages at once.

Download and user guide: [Nexus Mods](https://www.nexusmods.com/starfield/mods/19312)

- **J** shows or hides the second subtitle, **U** freezes the game while the subtitles stay on screen.
- Languages, keys and colours are changed in game through [SFSE Menu Framework](https://www.nexusmods.com/starfield/mods/18201) (F1 > Dual Subtitles), or in `Documents\My Games\Starfield\SFSE\DualSubtitles.ini`.
- The second subtitle is off until you turn it on and choose its language.

The text is read from your own game archives and combined in memory. Neither the mod nor this repository contains game text or other game files.

## How it works

Everything is in [`src/dualsubs.c`](src/dualsubs.c).

- When the game loads a dialogue table (`.ilstrings`), the same table in the other language is read from the installed `.ba2` archives.
- Each line is stored with its counterpart, then split, ordered and coloured when it is sent to the user interface.
- The freeze key uses the game's own menu pause and holds back the update that would remove the subtitles.
- Game functions are found by byte patterns. If one of the subtitle functions is not found, the plugin leaves the game unchanged; if only the freeze functions are missing, the freeze key is turned off.

## Building

Needs clang, lld, zip and Wine (for its headers and import libraries). The paths in `build.sh` are those of Arch Linux.

```sh
./build.sh
```

This writes the plugin and the test programs to `build/` and the installable zip to `dist/`.

## Testing

The tests need an installed copy of Starfield, version 1.16.244.

```sh
cd build
wine test.exe 'Z:\path\to\Starfield\' out.bin            # unit checks, writes every line it would show
python3 ../test/verify.py /path/to/Starfield out.bin     # compares those lines with the game files
wine test.exe 'Z:\path\to\Starfield\' out.bin stress     # threads, memory leaks
wine bench.exe 'Z:\path\to\Starfield\'                   # what the mod costs
```

## Reporting a problem

Please attach `Documents\My Games\Starfield\SFSE\Logs\DualSubtitles.log` and say which game version you use.

## About AI

The code was written with AI (Claude). The mod adds no AI-generated subtitles, translations, voices or images.

## License

[MIT](LICENSE). Starfield belongs to Bethesda Softworks; this project is not affiliated with them.
