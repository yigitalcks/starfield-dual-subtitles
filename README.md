# Dual Subtitles

An SFSE plugin for Starfield that shows dialogue subtitles in two languages at once: the official ones, and translations made by players.

Download and user guide: [Nexus Mods](https://www.nexusmods.com/starfield/mods/19312)

- **J** shows or hides the second subtitle, **U** freezes the game while the subtitles stay on screen.
- While a conversation is frozen, **H** shows what has been said so far, in both languages and with your own answers. The up and down arrow keys scroll. These keys can be changed too. This needs SFSE Menu Framework.
- Languages, keys and colours are changed in game through [SFSE Menu Framework](https://www.nexusmods.com/starfield/mods/18201) (F1 > Dual Subtitles), or in `Documents\My Games\Starfield\SFSE\DualSubtitles.ini`.
- The second subtitle is off until you turn it on and choose its language.

The text is read from your own game files and combined in memory. Neither the mod nor this repository contains game text or other game files.

## Adding a language the game does not have

Put the translation's dialogue files into one of these folders:

- `Data\strings` in the game's folder
- `Documents\My Games\Starfield\Data\strings` (used first if a file is in both)

The files need their own language code at the end of the name, for example for Turkish:

```
starfield_tr.ilstrings
shatteredspace_tr.ilstrings
```

The language then appears in the settings next to the official ones, and the game's own languages stay as they are. `starfield_<code>.ilstrings` is required, the files of other plugins are optional. Many translations are named `_en` because they replace English: rename those files to their own code, and do not install the original translation as well.

Both subtitles are drawn with the font the game loads for its own language, so that font must contain the letters of both. The normal one lacks some letters (for Turkish: ş Ş Ğ İ). They need a font mod that has the letters of both languages and is made for the language the game is set to (`fontconfig_<language>.txt`).

**Missing letters with a translation that has its own font?** The game only uses that font when the game itself is in that language. For example, to show Russian subtitles in an English game:

1. Open the `Data\Interface` folder where you installed the translation.
2. Make a copy of `fontconfig_ru.txt`.
3. Rename the copy to `fontconfig_en.txt`.
4. Restart the game.

This also changes the font in the menus. To go back, delete `fontconfig_en.txt`.

The conversation history uses the font of SFSE Menu Framework instead. If letters are missing there, press F1, click the small *Options* in the top left corner of the window, then *Open Settings* > *Fonts*, and turn them on under *Glyph coverage*, for example Cyrillic, Turkish, Polish or Japanese.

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
