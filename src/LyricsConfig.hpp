#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <pl/Config.hpp>

namespace showthelyrics {

struct LyricsConfig {
    int version = 1;
    std::string trackTitle;
    std::string artist;
    std::string album;
    bool showOverlay = true;
    bool showNextLine = true;
    int opacity = 82;
    double fontSize = 27.0;
    int bottomMargin = 150;
    int timingOffsetMs = 0;
};

inline constexpr int kMinOpacity = 20;
inline constexpr int kMaxOpacity = 100;
inline constexpr double kMinFontSize = 16.0;
inline constexpr double kMaxFontSize = 44.0;
inline constexpr int kMinBottomMargin = 40;
inline constexpr int kMaxBottomMargin = 420;
inline constexpr int kMinTimingOffset = -5000;
inline constexpr int kMaxTimingOffset = 5000;

} // namespace showthelyrics

namespace pl::config {

template <> struct Schema<showthelyrics::LyricsConfig> {
    static constexpr std::string_view title = "Show the Lyrics";
    static constexpr std::string_view description =
        "Settings for synchronized song lyrics in the LeviLauncher HUD.";

    static constexpr FieldSchema field(std::string_view name) {
        if (name == "version") {
            return {"Version", "Configuration schema version.", std::nullopt,
                    std::nullopt, true};
        }
        if (name == "trackTitle") {
            return {"Song Title", "Enter the exact song title.", std::nullopt,
                    std::nullopt, false};
        }
        if (name == "artist") {
            return {"Artist", "Enter the artist or performer.", std::nullopt,
                    std::nullopt, false};
        }
        if (name == "album") {
            return {"Album", "Optional album name to improve matching.",
                    std::nullopt, std::nullopt, false};
        }
        if (name == "showOverlay") {
            return {"Show Lyrics HUD", "Show or hide the lyric panel.",
                    std::nullopt, std::nullopt, false};
        }
        if (name == "showNextLine") {
            return {"Show Next Line", "Display the upcoming lyric line.",
                    std::nullopt, std::nullopt, false};
        }
        if (name == "opacity") {
            return {"Panel Opacity", "Background opacity percentage.",
                    showthelyrics::kMinOpacity,
                    showthelyrics::kMaxOpacity, false};
        }
        if (name == "fontSize") {
            return {"Font Size", "Lyric text size.", showthelyrics::kMinFontSize,
                    showthelyrics::kMaxFontSize, false};
        }
        if (name == "bottomMargin") {
            return {"Bottom Margin", "Distance from the bottom of the screen.",
                    showthelyrics::kMinBottomMargin,
                    showthelyrics::kMaxBottomMargin, false};
        }
        if (name == "timingOffsetMs") {
            return {"Timing Offset", "Move lyric timing earlier or later (ms).",
                    showthelyrics::kMinTimingOffset,
                    showthelyrics::kMaxTimingOffset, false};
        }
        return {};
    }
};

} // namespace pl::config
