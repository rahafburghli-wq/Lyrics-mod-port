# Show the Lyrics — LeviPack + Windows Client

An independent native port inspired by the user-supplied Show the Lyrics NeoForge mod. This repository now ships separate Android LeviLauncher and Windows LeviLamina client builds.

## Android ARM64

- Native LeviLauncher mod for ARM64 and Minecraft 1.26.70.
- Enter a song title, artist, and optional album in the mod settings.
- Tap the **Lyrics** button to fetch synchronized LRC lyrics from LRCLIB.
- Displays the current line and optionally the next line in a HUD panel.
- Adjustable font size, panel opacity, vertical position, and timing offset.

Install show-the-lyrics.levipack in LeviLauncher, enable **Show the Lyrics**, enter the song metadata, then press **Lyrics** while the song is playing.

## Windows x64 — LeviLamina client

- Separate native LeviLamina **client** DLL for Windows x64.
- Targets the currently published LeviLamina Windows client SDK line **26.60.14**.
- Press **F8** in-game to open or close the lyrics settings window.
- Enter song title, artist, and optional album, then choose **Fetch synced lyrics**.
- Renders a synchronized lyric HUD near the bottom of the game window.
- Includes font size, vertical position, next-line visibility, and timing-offset settings.

Download show-the-lyrics-client-windows-x64.zip, extract it, and copy the included ShowTheLyrics folder into the Windows LeviLamina client's mods folder. Start the game with the LeviLamina client loader. The Windows package is a DLL mod and is not an Android .levipack.

## Shared behavior and current limitations

Both builds use manual song/artist metadata and fetch timestamped lyrics from LRCLIB over HTTPS. They do not automatically read the active media session in this first release. The current port renders a 2D HUD; it does not reproduce the original mod's world-space 3D lyric placement, glow/particle effects, album-art widget, replay integration, or presets/community system.

Lyrics lookup sends the entered title, artist, and optional album to LRCLIB. No audio is recorded or uploaded.

This is a clean-room native implementation. It does not package, copy, or decompile the supplied Java/NeoForge JAR, and it does not reuse its fonts, textures, or other assets.

## Build

### Android
On a machine with CMake, Ninja, Git, and Android NDK 28.2.13676358:

    export ANDROID_NDK_HOME="$ANDROID_SDK_ROOT/ndk/28.2.13676358"
    bash scripts/build.sh

### Windows LeviLamina client
On Windows with xmake, Visual Studio/Windows SDK, and LLVM clang-cl installed:

    Copy-Item manifest.windows.json manifest.json
    xmake repo -u
    xmake f -a x64 -m release -p windows --target_type=client -y
    xmake -y

The packaged client mod is produced under bin/ShowTheLyrics/.

Tagged/maintained releases publish the Android .levipack, Android ZIP, and Windows client ZIP together. The lip.toml file declares both client variants.

## Credits

- Original concept and Java mod: FireStund, **Show the Lyrics**. This is an unofficial independent port and is not affiliated with or endorsed by the original author.
- Synchronized lyrics service: https://lrclib.net/
- LeviLauncher Android native-mod API: https://github.com/LiteLDev/LeviLauncher-Android
- LeviLamina: https://github.com/LiteLDev/LeviLamina
- Preloader Android SDK: https://github.com/LiteLDev/preloader-android

## License

The new code in this repository is MIT-licensed. The original Java mod and its assets are not included and remain under their own terms.
