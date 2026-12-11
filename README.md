# Show the Lyrics — LeviPack

An independent Android-native LeviLauncher port inspired by the user-supplied Show the Lyrics NeoForge mod.

## Current first-pass features

- Native LeviLauncher Android mod, packaged as an ARM64 LeviPack.
- Enter a song title, artist, and optional album in the mod settings.
- Tap the floating Lyrics HUD button to fetch synchronized LRC lyrics from LRCLIB.
- Display the current lyric line and optionally the next line in a configurable HUD panel.
- Adjustable font size, opacity, vertical position, and timing offset.
- Asynchronous network lookup; the game thread is not blocked by the lyrics request.
- Settings saved in the mod config/config.json file.

## Install and use

1. Import show-the-lyrics.levipack into LeviLauncher (Android).
2. Enable Show the Lyrics in the Mod Menu.
3. Open the mod settings and fill in Song Title and Artist. Album is optional.
4. Start the song, then tap the floating Lyrics button.
5. Adjust Timing Offset if the lyric timing needs a small correction.

The first build targets Minecraft Bedrock 26.70 and Android ARM64.

## Porting notes and current limitations

This is a clean-room native implementation. It does not package, copy, or decompile the supplied Java/NeoForge JAR, and it does not reuse its fonts, textures, or other assets.

The Android LeviLauncher native-mod SDK gives this project a public HUD draw-command API, so this first pass displays lyrics in a 2D HUD panel. It does not yet reproduce the original mod's world-space 3D lyric placement, glow/particle effects, album-art widget, replay integration, or presets/community system.

Automatic Android media-session detection is not included in this first pass. Android restricts access to other apps' active media sessions unless the host app has the required notification-listener integration and user-granted access; a standalone native mod cannot add that host-app service. For now, enter the track metadata manually and press Lyrics while the song is playing. The timer starts when the button is pressed, before the network request completes.

Lyrics lookup sends only the title, artist, and optional album to LRCLIB over HTTPS. No audio is recorded or uploaded.

## Build

A GitHub Actions workflow builds the ARM64 LeviPack on every push to main. The output is published as the workflow artifact show-the-lyrics-android-arm64.

To build locally on a PC with CMake, Ninja, Git, and Android NDK installed:

    export ANDROID_NDK_HOME="$ANDROID_SDK_ROOT/ndk/28.2.13676358"
    bash scripts/build.sh

The build script checks out the Preloader Android SDK revision used by the current LeviLauncher Android example.

## Credits

- Original concept and Java mod: FireStund, Show the Lyrics. This repository is an unofficial independent port and is not affiliated with or endorsed by the original author.
- Synchronized lyrics service: https://lrclib.net/
- LeviLauncher Android native-mod API: https://github.com/LiteLDev/LeviLauncher-Android and https://github.com/LiteLDev/preloader-android.

## License

The new code in this repository is MIT-licensed. The original Java mod and its assets are not included and remain under their own terms.
