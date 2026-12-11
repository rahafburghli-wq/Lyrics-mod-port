# Show the Lyrics — LeviPack

An independent Android-native LeviLauncher port inspired by the user-supplied Show the Lyrics NeoForge mod.

## First Android port

- Native LeviLauncher Android mod, built for ARM64 and Minecraft 1.26.70.
- Enter a song title, artist, and optional album in the mod settings.
- Tap the floating **Lyrics** button to fetch synchronized LRC lyrics from LRCLIB.
- Display the current lyric line and optionally the next line in a HUD panel.
- Adjustable font size, panel opacity, vertical position, and timing offset.
- Asynchronous network lookup; the game thread is not blocked by the lyrics request.
- Settings saved in `config/config.json`.

## Install and use

1. Import `show-the-lyrics.levipack` into LeviLauncher (Android).
2. Enable **Show the Lyrics** in the Mod Menu.
3. Open the mod settings and fill in **Song Title** and **Artist**. Album is optional.
4. Start the song, then tap the floating **Lyrics** button to start synchronization.
5. Adjust **Timing Offset** if the lyric timing needs a small correction.

This repository also contains a `lip.toml` client entry for `android-arm64`. Tagged releases publish an installable package asset for the LeviLauncher package manager.

## Porting notes and current limitations

This is a clean-room native implementation. It does not package, copy, or decompile the supplied Java/NeoForge JAR, and it does not reuse its fonts, textures, or other assets.

The Android LeviLauncher native-mod SDK exposes a HUD draw-command API, so this first pass displays lyrics in a 2D HUD panel. It does not yet reproduce the original mod's world-space 3D lyric placement, glow/particle effects, album-art widget, replay integration, or presets/community system.

Automatic Android media-session detection is not included in this first pass. Android restricts access to other apps' active media sessions unless the host app has the required notification-listener integration and user-granted access; a standalone native mod cannot add that host-app service. For now, enter the track metadata manually and press **Lyrics** while the song is playing. The timer starts when the button is pressed, before the network request completes.

Lyrics lookup sends only the title, artist, and optional album to LRCLIB over HTTPS. No audio is recorded or uploaded.

## Build

The GitHub Actions workflow builds an ARM64 `.levipack` and a ZIP release asset. Push a `v<version>` tag to build and publish both files as a GitHub Release.

To build locally on a PC with CMake, Ninja, Git, and Android NDK installed:

    export ANDROID_NDK_HOME="$ANDROID_SDK_ROOT/ndk/28.2.13676358"
    bash scripts/build.sh

The build script checks out the Preloader Android SDK revision used by LeviLauncher Android's native-mod example.

## Credits

- Original concept and Java mod: FireStund, **Show the Lyrics**. This repository is an unofficial independent port and is not affiliated with or endorsed by the original author.
- Synchronized lyrics service: https://lrclib.net/
- LeviLauncher Android native-mod API: https://github.com/LiteLDev/LeviLauncher-Android
- Preloader Android SDK: https://github.com/LiteLDev/preloader-android

## License

The new code in this repository is MIT-licensed. The original Java mod and its assets are not included and remain under their own terms.
