# Dual Subtitles

An SFSE plugin for Starfield that shows dialogue subtitles in two languages at once: the official ones, and translations made by players.

Download and user guide: [Nexus Mods](https://www.nexusmods.com/starfield/mods/19312)

- **J** shows or hides the second subtitle, **U** freezes the game while the subtitles stay on screen.
- While a conversation is frozen, **H** shows what has been said so far, in both languages and with your own answers. The up and down arrow keys scroll. These keys can be changed too. This needs SFSE Menu Framework.
- Languages, keys and colours are changed in game through [SFSE Menu Framework](https://www.nexusmods.com/starfield/mods/18201) (F1 > Dual Subtitles), or in `Documents\My Games\Starfield\SFSE\DualSubtitles.ini`.
- The second subtitle is off until you turn it on and choose its language.

The text is read from your own game files and combined in memory. Neither the mod nor this repository contains game text or other game files.

## Adding a language the game does not have

Put the translation's dialogue files into the game's `Data\strings` folder, with their own language code at the end of the name, for example for Turkish:

```
Data\strings\starfield_tr.ilstrings
Data\strings\shatteredspace_tr.ilstrings
```

`Documents\My Games\Starfield\Data\strings` works too. If a file is in both folders, the one in Documents is used.

The language then appears in the settings next to the official ones, and the game's own languages stay as they are. `starfield_<code>.ilstrings` is required, the files of other plugins are optional. Many translations are named `_en` because they replace English: rename those files to their own code, and do not install the original translation as well.

Both subtitles are drawn with the font the game loads for its own language, so that font must contain the letters of both. The normal one lacks some letters (for Turkish: ş Ş Ğ İ). They need a font mod that has the letters of both languages and is made for the language the game is set to (`fontconfig_<language>.txt`).

The conversation history uses the font of SFSE Menu Framework instead. If letters are missing there, turn them on in its settings under *Glyph coverage*, for example Turkish, Polish or Japanese.

## Building

Needs clang, lld, zip and Wine (for its headers and import libraries). The paths in `build.sh` are those of Arch Linux.

```sh
./build.sh
```

This writes the plugin and the test programs to `build/` and the installable zip to `dist/`. `test/run.sh` then runs the tests. `src/main.c` starts with an overview of the code.

## Reporting a problem

Please attach `Documents\My Games\Starfield\SFSE\Logs\DualSubtitles.log` and say which game version you use.

## AI Disclosure

AI (Claude) was used to write the mod's code and mod page descriptions. The mod adds no AI-generated subtitles, translations, voices, images or other assets. All subtitles come from your own game files or from a translation you install yourself.

## License

[MIT](LICENSE).
