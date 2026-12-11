#include "LyricsConfig.hpp"

#include <pl/Mod.hpp>
#include <pl/ModMenu.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <mutex>
#include <optional>
#include <regex>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include <jni.h>
#include <nlohmann/json.hpp>

namespace {

using json = nlohmann::json;
using Clock = std::chrono::steady_clock;

constexpr std::string_view kModuleId = "show-the-lyrics";
constexpr std::string_view kFetchButtonId = "lyrics-fetch-button";
constexpr std::size_t kMaxHttpBytes = 4 * 1024 * 1024;

struct LyricLine {
    std::int64_t timeMs{};
    std::string text;
};

bool hasJniException(JNIEnv *env) {
    if (!env->ExceptionCheck()) return false;
    env->ExceptionClear();
    return true;
}

std::string httpGet(JavaVM *vm, const std::string &url, std::string &error) {
    if (vm == nullptr) {
        error = "Java VM is unavailable.";
        return {};
    }

    JNIEnv *env = nullptr;
    bool attachedHere = false;
    const jint status =
        vm->GetEnv(reinterpret_cast<void **>(&env), JNI_VERSION_1_6);
    if (status == JNI_EDETACHED) {
        if (vm->AttachCurrentThread(&env, nullptr) != JNI_OK) {
            error = "Could not attach the lyrics worker to Android.";
            return {};
        }
        attachedHere = true;
    } else if (status != JNI_OK || env == nullptr) {
        error = "Could not access the Android Java VM.";
        return {};
    }

    const std::string body = [&]() -> std::string {
        if (env->PushLocalFrame(64) != JNI_OK) {
            error = "Could not allocate a JNI local frame.";
            return {};
        }

        std::string result;
        do {
            jclass urlClass = env->FindClass("java/net/URL");
            if (urlClass == nullptr || hasJniException(env)) {
                error = "Android URL class could not be loaded.";
                break;
            }

            jmethodID urlCtor =
                env->GetMethodID(urlClass, "<init>", "(Ljava/lang/String;)V");
            jmethodID openConnection =
                env->GetMethodID(urlClass, "openConnection",
                                 "()Ljava/net/URLConnection;");
            if (urlCtor == nullptr || openConnection == nullptr ||
                hasJniException(env)) {
                error = "Android URL methods are unavailable.";
                break;
            }

            jstring javaUrl = env->NewStringUTF(url.c_str());
            jobject urlObject = env->NewObject(urlClass, urlCtor, javaUrl);
            if (urlObject == nullptr || hasJniException(env)) {
                error = "Could not create the lyrics request URL.";
                break;
            }

            jobject connection =
                env->CallObjectMethod(urlObject, openConnection);
            if (connection == nullptr || hasJniException(env)) {
                error = "Could not open a connection to LRCLIB.";
                break;
            }

            jclass connectionClass =
                env->FindClass("java/net/URLConnection");
            if (connectionClass == nullptr || hasJniException(env)) {
                error = "Android URL connection class is unavailable.";
                break;
            }

            jmethodID setConnectTimeout =
                env->GetMethodID(connectionClass, "setConnectTimeout", "(I)V");
            jmethodID setReadTimeout =
                env->GetMethodID(connectionClass, "setReadTimeout", "(I)V");
            jmethodID setRequestProperty =
                env->GetMethodID(connectionClass, "setRequestProperty",
                                 "(Ljava/lang/String;Ljava/lang/String;)V");
            jmethodID getInputStream =
                env->GetMethodID(connectionClass, "getInputStream",
                                 "()Ljava/io/InputStream;");
            if (setConnectTimeout == nullptr || setReadTimeout == nullptr ||
                setRequestProperty == nullptr || getInputStream == nullptr ||
                hasJniException(env)) {
                error = "Android HTTP connection methods are unavailable.";
                break;
            }

            env->CallVoidMethod(connection, setConnectTimeout, 8000);
            env->CallVoidMethod(connection, setReadTimeout, 8000);
            jstring userAgent = env->NewStringUTF(
                "ShowTheLyrics-LeviPack/0.1 (Android; LeviLauncher)");
            jstring headerName = env->NewStringUTF("User-Agent");
            env->CallVoidMethod(connection, setRequestProperty, headerName,
                                userAgent);
            if (hasJniException(env)) {
                error = "Could not configure the lyrics request.";
                break;
            }

            jobject input = env->CallObjectMethod(connection, getInputStream);
            if (input == nullptr || hasJniException(env)) {
                error = "LRCLIB did not return a successful response.";
                break;
            }

            jclass inputClass = env->FindClass("java/io/InputStream");
            if (inputClass == nullptr || hasJniException(env)) {
                error = "Android input stream class is unavailable.";
                break;
            }

            jmethodID readMethod =
                env->GetMethodID(inputClass, "read", "([B)I");
            jmethodID closeMethod =
                env->GetMethodID(inputClass, "close", "()V");
            if (readMethod == nullptr || closeMethod == nullptr ||
                hasJniException(env)) {
                error = "Android input stream methods are unavailable.";
                break;
            }

            jbyteArray buffer = env->NewByteArray(4096);
            if (buffer == nullptr || hasJniException(env)) {
                error = "Could not allocate the lyrics response buffer.";
                break;
            }

            while (true) {
                const jint count = env->CallIntMethod(input, readMethod, buffer);
                if (hasJniException(env)) {
                    error = "The LRCLIB response could not be read.";
                    result.clear();
                    break;
                }
                if (count <= 0) break;
                if (result.size() + static_cast<std::size_t>(count) >
                    kMaxHttpBytes) {
                    error = "LRCLIB response was unexpectedly large.";
                    result.clear();
                    break;
                }

                std::vector<jbyte> bytes(static_cast<std::size_t>(count));
                env->GetByteArrayRegion(buffer, 0, count, bytes.data());
                if (hasJniException(env)) {
                    error = "Could not copy the LRCLIB response.";
                    result.clear();
                    break;
                }
                result.append(reinterpret_cast<const char *>(bytes.data()),
                              static_cast<std::size_t>(count));
            }

            env->CallVoidMethod(input, closeMethod);
            hasJniException(env);
        } while (false);

        env->PopLocalFrame(nullptr);
        return result;
    }();

    if (attachedHere) vm->DetachCurrentThread();
    return body;
}

std::string urlEncode(std::string_view value) {
    constexpr char hex[] = "0123456789ABCDEF";
    std::string encoded;
    encoded.reserve(value.size() * 3);
    for (const unsigned char ch : value) {
        if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
            (ch >= '0' && ch <= '9') || ch == '-' || ch == '_' ||
            ch == '.' || ch == '~') {
            encoded.push_back(static_cast<char>(ch));
        } else {
            encoded.push_back('%');
            encoded.push_back(hex[(ch >> 4) & 0x0F]);
            encoded.push_back(hex[ch & 0x0F]);
        }
    }
    return encoded;
}

std::string trim(std::string value) {
    const auto first = std::find_if_not(
        value.begin(), value.end(),
        [](unsigned char ch) { return std::isspace(ch) != 0; });
    const auto last = std::find_if_not(
        value.rbegin(), value.rend(),
        [](unsigned char ch) { return std::isspace(ch) != 0; }).base();
    return first >= last ? std::string{} : std::string(first, last);
}

std::vector<LyricLine> parseLrc(const std::string &lrc, int offsetMs) {
    static const std::regex timestamp(
        R"(\[(\d{1,3}):(\d{2})(?:[.:](\d{1,3}))?\])");

    std::vector<LyricLine> lines;
    std::size_t lineStart = 0;
    while (lineStart <= lrc.size()) {
        const std::size_t lineEnd = lrc.find('\n', lineStart);
        std::string line = lrc.substr(
            lineStart, lineEnd == std::string::npos
                           ? std::string::npos : lineEnd - lineStart);
        if (!line.empty() && line.back() == '\r') line.pop_back();

        std::vector<std::int64_t> timestamps;
        std::size_t textStart = 0;
        for (std::sregex_iterator it(line.begin(), line.end(), timestamp), end;
             it != end; ++it) {
            const auto &match = *it;
            const int minutes = std::stoi(match[1].str());
            const int seconds = std::stoi(match[2].str());
            const std::string fraction =
                match[3].matched ? match[3].str() : std::string{"0"};
            int fractionMs = std::stoi(fraction);
            if (fraction.size() == 1) fractionMs *= 100;
            else if (fraction.size() == 2) fractionMs *= 10;

            timestamps.push_back(
                static_cast<std::int64_t>(minutes) * 60000 +
                static_cast<std::int64_t>(seconds) * 1000 + fractionMs +
                offsetMs);
            textStart =
                static_cast<std::size_t>(match.position() + match.length());
        }

        const std::string lyricText = trim(line.substr(textStart));
        if (!lyricText.empty()) {
            for (const auto timeMs : timestamps) {
                lines.push_back({timeMs, lyricText});
            }
        }

        if (lineEnd == std::string::npos) break;
        lineStart = lineEnd + 1;
    }

    std::stable_sort(lines.begin(), lines.end(),
        [](const LyricLine &a, const LyricLine &b) {
            return a.timeMs < b.timeMs;
        });
    return lines;
}

std::string extractSyncedLyrics(const std::string &response) {
    if (response.empty()) return {};
    try {
        const json parsed = json::parse(response);
        if (parsed.is_object()) {
            return parsed.value("syncedLyrics", std::string{});
        }
        if (parsed.is_array()) {
            for (const auto &item : parsed) {
                if (item.is_object()) {
                    const auto lyrics =
                        item.value("syncedLyrics", std::string{});
                    if (!lyrics.empty()) return lyrics;
                }
            }
        }
    } catch (const std::exception &) {
    }
    return {};
}

std::vector<LyricLine> fetchSyncedLyrics(
    JavaVM *vm, const showthelyrics::LyricsConfig &config,
    std::string &error) {
    const std::string title = urlEncode(config.trackTitle);
    const std::string artist = urlEncode(config.artist);
    const std::string album = urlEncode(config.album);

    std::string url = "https://lrclib.net/api/get?track_name=" + title +
                      "&artist_name=" + artist;
    if (!album.empty()) url += "&album_name=" + album;

    std::string response = httpGet(vm, url, error);
    std::string synced = extractSyncedLyrics(response);

    if (synced.empty()) {
        std::string searchError;
        const std::string searchUrl =
            "https://lrclib.net/api/search?track_name=" + title +
            "&artist_name=" + artist;
        response = httpGet(vm, searchUrl, searchError);
        synced = extractSyncedLyrics(response);
        if (synced.empty() && !searchError.empty()) error = searchError;
    }

    if (synced.empty()) {
        if (error.empty()) error = "No synchronized lyrics found for this song.";
        return {};
    }

    auto lines = parseLrc(synced, config.timingOffsetMs);
    if (lines.empty()) error = "LRCLIB returned no usable timestamped lines.";
    return lines;
}

std::string shorten(std::string value, std::size_t limit) {
    if (value.size() > limit) value.resize(limit);
    return value;
}

class ShowTheLyricsMod {
public:
    static ShowTheLyricsMod &instance() {
        static ShowTheLyricsMod mod;
        return mod;
    }

    ShowTheLyricsMod() : mSelf(*ll::mod::NativeMod::current()) {}

    bool load() {
        std::lock_guard lock(mConfigMutex);
        mConfigFile.emplace();
        if (!mConfigFile->load()) {
            mSelf.getLogger().error("Could not load lyrics config.");
            mConfigFile.reset();
            return false;
        }
        mSelf.getLogger().info("Show the Lyrics loaded.");
        return true;
    }

    bool enable() {
        const auto config = snapshotConfig();
        const bool moduleRegistered =
            pl::modmenu::ModuleBuilder(std::string(kModuleId), "Show the Lyrics")
                .modId(mSelf.getId())
                .description("Synchronized song lyrics in the HUD.")
                .defaultEnabled(false)
                .onToggle(onModuleToggle)
                .onConfigChanged(onConfigChanged)
                .config("trackTitle", "Song Title",
                        pl::modmenu::ConfigType::Text, config.trackTitle)
                .config("artist", "Artist",
                        pl::modmenu::ConfigType::Text, config.artist)
                .config("album", "Album (Optional)",
                        pl::modmenu::ConfigType::Text, config.album)
                .config("showOverlay", "Show Lyrics HUD",
                        pl::modmenu::ConfigType::Toggle,
                        config.showOverlay ? "true" : "false")
                .config("showNextLine", "Show Next Line",
                        pl::modmenu::ConfigType::Toggle,
                        config.showNextLine ? "true" : "false")
                .config("opacity", "Panel Opacity",
                        pl::modmenu::ConfigType::SliderInt,
                        std::to_string(config.opacity),
                        std::to_string(showthelyrics::kMinOpacity),
                        std::to_string(showthelyrics::kMaxOpacity))
                .config("fontSize", "Font Size",
                        pl::modmenu::ConfigType::SliderFloat,
                        std::to_string(config.fontSize),
                        std::to_string(showthelyrics::kMinFontSize),
                        std::to_string(showthelyrics::kMaxFontSize))
                .config("bottomMargin", "Bottom Margin",
                        pl::modmenu::ConfigType::SliderInt,
                        std::to_string(config.bottomMargin),
                        std::to_string(showthelyrics::kMinBottomMargin),
                        std::to_string(showthelyrics::kMaxBottomMargin))
                .config("timingOffsetMs", "Timing Offset",
                        pl::modmenu::ConfigType::SliderInt,
                        std::to_string(config.timingOffsetMs),
                        std::to_string(showthelyrics::kMinTimingOffset),
                        std::to_string(showthelyrics::kMaxTimingOffset))
                .registerModule();

        const bool buttonRegistered = moduleRegistered &&
            pl::modmenu::ButtonBuilder(std::string(kFetchButtonId),
                                       "Fetch Synchronized Lyrics")
                .moduleId(std::string(kModuleId))
                .modId(mSelf.getId())
                .label("Lyrics")
                .behavior(pl::modmenu::ButtonBehavior::Click)
                .stylePreset(pl::modmenu::ButtonStylePreset::Accent)
                .onEvent(onButtonEvent)
                .registerButton();

        if (!moduleRegistered || !buttonRegistered) {
            mSelf.getLogger().error("Could not register lyrics module/button.");
            pl::modmenu::unregisterButton(kFetchButtonId);
            pl::modmenu::unregisterModule(kModuleId);
            return false;
        }
        mSelf.getLogger().info("Show the Lyrics Mod Menu module registered.");
        return true;
    }

    bool disable() {
        stopRenderer();
        joinFetcher();
        pl::modmenu::unregisterButton(kFetchButtonId);
        pl::modmenu::unregisterModule(kModuleId);
        clearOverlay();
        return true;
    }

    bool unload() {
        stopRenderer();
        joinFetcher();
        pl::modmenu::unregisterButton(kFetchButtonId);
        pl::modmenu::unregisterModule(kModuleId);
        clearOverlay();
        std::lock_guard lock(mConfigMutex);
        mConfigFile.reset();
        return true;
    }

private:
    ll::mod::NativeMod &mSelf;
    std::mutex mConfigMutex;
    std::optional<pl::config::ConfigFile<showthelyrics::LyricsConfig>> mConfigFile;

    std::mutex mStateMutex;
    std::vector<LyricLine> mLyrics;
    std::string mStatus{"Enter a song title and artist in settings."};
    Clock::time_point mTrackStart{};

    std::thread mRenderThread;
    std::atomic_bool mRenderStop{false};
    std::mutex mFetchMutex;
    std::thread mFetchThread;
    std::atomic_bool mFetchDone{true};

    showthelyrics::LyricsConfig snapshotConfig() {
        std::lock_guard lock(mConfigMutex);
        return mConfigFile ? mConfigFile->value()
                           : showthelyrics::LyricsConfig{};
    }

    void setStatus(std::string value) {
        std::lock_guard lock(mStateMutex);
        mStatus = std::move(value);
    }

    static bool parseBool(std::string_view value, bool fallback) {
        if (value == "true" || value == "1" || value == "on") return true;
        if (value == "false" || value == "0" || value == "off") return false;
        return fallback;
    }

    static void onModuleToggle(std::string_view id, bool enabled) {
        if (id != kModuleId) return;
        if (enabled) instance().startRenderer();
        else instance().stopRenderer();
    }

    static void onConfigChanged(std::string_view id, std::string_view key,
                                std::string_view value) {
        if (id == kModuleId) instance().handleConfigChanged(key, value);
    }

    static void onButtonEvent(std::string_view id,
                              pl::modmenu::ButtonEvent event, float) {
        if (id == kFetchButtonId &&
            event == pl::modmenu::ButtonEvent::Click) {
            instance().startFetch();
        }
    }

    void handleConfigChanged(std::string_view key, std::string_view value) {
        std::lock_guard lock(mConfigMutex);
        if (!mConfigFile) return;

        auto &config = mConfigFile->value();
        if (key == "trackTitle") {
            config.trackTitle = shorten(std::string(value), 160);
        } else if (key == "artist") {
            config.artist = shorten(std::string(value), 120);
        } else if (key == "album") {
            config.album = shorten(std::string(value), 160);
        } else if (key == "showOverlay") {
            config.showOverlay = parseBool(value, config.showOverlay);
        } else if (key == "showNextLine") {
            config.showNextLine = parseBool(value, config.showNextLine);
        } else if (key == "opacity") {
            config.opacity = std::clamp(std::atoi(std::string(value).c_str()),
                showthelyrics::kMinOpacity, showthelyrics::kMaxOpacity);
        } else if (key == "fontSize") {
            config.fontSize = std::clamp(std::atof(std::string(value).c_str()),
                showthelyrics::kMinFontSize, showthelyrics::kMaxFontSize);
        } else if (key == "bottomMargin") {
            config.bottomMargin = std::clamp(std::atoi(std::string(value).c_str()),
                showthelyrics::kMinBottomMargin, showthelyrics::kMaxBottomMargin);
        } else if (key == "timingOffsetMs") {
            config.timingOffsetMs = std::clamp(std::atoi(std::string(value).c_str()),
                showthelyrics::kMinTimingOffset, showthelyrics::kMaxTimingOffset);
        } else {
            return;
        }

        if (!mConfigFile->save()) {
            mSelf.getLogger().warn("Could not save lyrics settings.");
        }
    }

    void startFetch() {
        const auto config = snapshotConfig();
        if (trim(config.trackTitle).empty() || trim(config.artist).empty()) {
            setStatus("Enter Song Title and Artist in the mod settings first.");
            return;
        }

        std::lock_guard fetchLock(mFetchMutex);
        if (mFetchThread.joinable()) {
            if (!mFetchDone.load()) {
                setStatus("Lyrics lookup is already running.");
                return;
            }
            mFetchThread.join();
        }

        {
            std::lock_guard stateLock(mStateMutex);
            mLyrics.clear();
            mStatus = "Finding synchronized lyrics...";
            // Start the timer before the network lookup to avoid network delay.
            mTrackStart = Clock::now();
        }

        mFetchDone = false;
        mFetchThread = std::thread([this, config]() {
            std::string error;
            auto lines = fetchSyncedLyrics(mSelf.getJavaVM(), config, error);
            {
                std::lock_guard stateLock(mStateMutex);
                if (!lines.empty()) {
                    mLyrics = std::move(lines);
                    mStatus = "Synchronized lyrics loaded.";
                } else {
                    mLyrics.clear();
                    mStatus = error.empty() ? "No synchronized lyrics found."
                                            : std::move(error);
                }
            }
            mFetchDone = true;
        });
    }

    void joinFetcher() {
        std::lock_guard lock(mFetchMutex);
        if (mFetchThread.joinable()) mFetchThread.join();
        mFetchDone = true;
    }

    void startRenderer() {
        if (mRenderThread.joinable()) return;
        mRenderStop.store(false);
        mRenderThread = std::thread([this]() {
            while (!mRenderStop.load()) {
                renderFrame();
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
            }
            clearOverlay();
        });
    }

    void stopRenderer() {
        if (mRenderThread.joinable()) {
            mRenderStop.store(true);
            mRenderThread.join();
        }
        clearOverlay();
    }

    void clearOverlay() {
        pl::modmenu::submitDrawCommands(kModuleId, {});
    }

    void renderFrame() {
        const auto config = snapshotConfig();
        if (!config.showOverlay) {
            clearOverlay();
            return;
        }

        std::vector<LyricLine> lyrics;
        std::string status;
        Clock::time_point start;
        {
            std::lock_guard lock(mStateMutex);
            lyrics = mLyrics;
            status = mStatus;
            start = mTrackStart;
        }

        const auto surface = pl::modmenu::getHudSurfaceSize();
        const float screenWidth = surface.width > 1.0f ? surface.width : 1080.0f;
        const float screenHeight = surface.height > 1.0f ? surface.height : 1920.0f;
        const float fontSize = static_cast<float>(config.fontSize);
        const float boxWidth = std::max(220.0f, std::min(screenWidth - 24.0f, 720.0f));
        const float boxHeight = config.showNextLine ? 116.0f + fontSize
                                                    : 92.0f + fontSize;
        const float left = (screenWidth - boxWidth) * 0.5f;
        const float top = std::max(8.0f, screenHeight -
            static_cast<float>(config.bottomMargin) - boxHeight);
        const auto alpha = static_cast<std::uint32_t>(
            std::clamp(config.opacity, 0, 100) * 255 / 100);
        const std::uint32_t backgroundColor = (alpha << 24) | 0x00101822U;

        std::string header = "SHOW THE LYRICS";
        if (!config.trackTitle.empty()) {
            header = config.trackTitle;
            if (!config.artist.empty()) header += "  -  " + config.artist;
        }

        std::string currentLine;
        std::string nextLine;
        if (lyrics.empty()) {
            currentLine = status.empty()
                ? "Enter a song title and artist in settings." : status;
            nextLine = "Start the song, then tap the Lyrics button.";
        } else {
            const auto elapsed = std::chrono::duration_cast<
                std::chrono::milliseconds>(Clock::now() - start).count();
            int currentIndex = -1;
            for (std::size_t i = 0; i < lyrics.size(); ++i) {
                if (lyrics[i].timeMs <= elapsed) currentIndex = static_cast<int>(i);
                else break;
            }

            if (currentIndex < 0) {
                currentLine = lyrics.front().text;
                if (lyrics.size() > 1) nextLine = lyrics[1].text;
            } else {
                currentLine = lyrics[static_cast<std::size_t>(currentIndex)].text;
                const auto nextIndex = static_cast<std::size_t>(currentIndex + 1);
                if (nextIndex < lyrics.size()) nextLine = lyrics[nextIndex].text;
            }
        }

        std::vector<pl::modmenu::DrawCommand> commands;
        commands.reserve(4);

        pl::modmenu::DrawCommand panel{};
        panel.type = pl::modmenu::DrawCommandType::RectFilled;
        panel.x = left;
        panel.y = top;
        panel.w = boxWidth;
        panel.h = boxHeight;
        panel.color = backgroundColor;
        commands.push_back(std::move(panel));

        pl::modmenu::DrawCommand titleCommand{};
        titleCommand.type = pl::modmenu::DrawCommandType::Text;
        titleCommand.x = left + 18.0f;
        titleCommand.y = top + 12.0f;
        titleCommand.w = boxWidth - 36.0f;
        titleCommand.h = 22.0f;
        titleCommand.color = 0xFFE0E7F0U;
        titleCommand.size = 15.0f;
        titleCommand.text = header;
        commands.push_back(std::move(titleCommand));

        pl::modmenu::DrawCommand currentCommand{};
        currentCommand.type = pl::modmenu::DrawCommandType::Text;
        currentCommand.x = left + 18.0f;
        currentCommand.y = top + 42.0f;
        currentCommand.w = boxWidth - 36.0f;
        currentCommand.h = fontSize + 14.0f;
        currentCommand.color = 0xFFFFFFFFU;
        currentCommand.size = fontSize;
        currentCommand.text = currentLine;
        commands.push_back(std::move(currentCommand));

        if (config.showNextLine && !nextLine.empty()) {
            pl::modmenu::DrawCommand nextCommand{};
            nextCommand.type = pl::modmenu::DrawCommandType::Text;
            nextCommand.x = left + 18.0f;
            nextCommand.y = top + 48.0f + fontSize;
            nextCommand.w = boxWidth - 36.0f;
            nextCommand.h = fontSize * 0.78f + 10.0f;
            nextCommand.color = 0xBFC8D5FFU;
            nextCommand.size = fontSize * 0.78f;
            nextCommand.text = nextLine;
            commands.push_back(std::move(nextCommand));
        }

        pl::modmenu::submitDrawCommands(kModuleId, commands);
    }
};

} // namespace

PL_REGISTER_MOD(ShowTheLyricsMod, ShowTheLyricsMod::instance())
