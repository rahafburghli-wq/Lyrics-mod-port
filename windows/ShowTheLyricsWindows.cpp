#define WIN32_LEAN_AND_MEAN

#include <windows.h>
#include <winhttp.h>

#define D3D12_FEATURE_DATA_D3D12_OPTIONS D3D12_FEATURE_DATA_D3D12_OPTIONS_LEGACY
#define D3D12_FEATURE_DATA_ARCHITECTURE D3D12_FEATURE_DATA_ARCHITECTURE_LEGACY
#define D3D12_RAYTRACING_GEOMETRY_DESC D3D12_RAYTRACING_GEOMETRY_DESC_LEGACY
#include <d3d11.h>
#include <d3d12.h>
#include <d3d11on12.h>
#include <dxgi1_4.h>
#undef D3D12_FEATURE_DATA_D3D12_OPTIONS
#undef D3D12_FEATURE_DATA_ARCHITECTURE
#undef D3D12_RAYTRACING_GEOMETRY_DESC

#include <backends/imgui_impl_dx11.h>
#include <backends/imgui_impl_win32.h>
#include <imgui.h>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(
    HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);

#include <ll/api/memory/Hook.h>
#include <ll/api/mod/NativeMod.h>
#include <ll/api/mod/RegisterHelper.h>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <regex>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace show_the_lyrics::windows {

namespace {

using json = nlohmann::json;
using Clock = std::chrono::steady_clock;

struct LyricsConfig {
    std::string title;
    std::string artist;
    std::string album;
    bool showHud = true;
    bool showNextLine = true;
    float fontSize = 30.0f;
    int bottomMargin = 95;
    int timingOffsetMs = 0;
};

struct LyricLine {
    std::int64_t timeMs = 0;
    std::string text;
};

std::wstring widenUtf8(std::string_view value) {
    if (value.empty()) return {};
    const int count = MultiByteToWideChar(
        CP_UTF8, MB_ERR_INVALID_CHARS, value.data(),
        static_cast<int>(value.size()), nullptr, 0);
    if (count <= 0) return {};
    std::wstring result(static_cast<std::size_t>(count), L'\0');
    MultiByteToWideChar(
        CP_UTF8, MB_ERR_INVALID_CHARS, value.data(),
        static_cast<int>(value.size()), result.data(), count);
    return result;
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

std::string httpGet(const std::string& path, std::string& error) {
    HINTERNET session = WinHttpOpen(
        L"ShowTheLyrics-LeviLamina/0.1.1",
        WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
        WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session) {
        error = "Could not initialize Windows HTTP.";
        return {};
    }

    WinHttpSetTimeouts(session, 8000, 8000, 8000, 8000);
    HINTERNET connection = WinHttpConnect(
        session, L"lrclib.net", INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (!connection) {
        error = "Could not connect to LRCLIB.";
        WinHttpCloseHandle(session);
        return {};
    }

    const std::wstring widePath = widenUtf8(path);
    HINTERNET request = WinHttpOpenRequest(
        connection, L"GET", widePath.c_str(), nullptr,
        WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
        WINHTTP_FLAG_SECURE);
    if (!request) {
        error = "Could not create the lyrics request.";
        WinHttpCloseHandle(connection);
        WinHttpCloseHandle(session);
        return {};
    }

    std::string body;
    if (WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                           WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
        WinHttpReceiveResponse(request, nullptr)) {
        constexpr DWORD maxBytes = 4 * 1024 * 1024;
        DWORD available = 0;
        while (WinHttpQueryDataAvailable(request, &available) && available > 0) {
            if (body.size() + available > maxBytes) {
                error = "LRCLIB response was unexpectedly large.";
                body.clear();
                break;
            }
            std::vector<char> buffer(available);
            DWORD read = 0;
            if (!WinHttpReadData(request, buffer.data(), available, &read)) {
                error = "Could not read the LRCLIB response.";
                body.clear();
                break;
            }
            body.append(buffer.data(), read);
            if (read == 0) break;
        }
    } else {
        error = "The LRCLIB request failed.";
    }

    WinHttpCloseHandle(request);
    WinHttpCloseHandle(connection);
    WinHttpCloseHandle(session);
    return body;
}

std::string extractSyncedLyrics(const std::string& response) {
    if (response.empty()) return {};
    try {
        const auto parsed = json::parse(response);
        auto extract = [](const json& item) -> std::string {
            if (!item.is_object()) return {};
            const auto it = item.find("syncedLyrics");
            return it != item.end() && it->is_string()
                ? it->get<std::string>() : std::string{};
        };
        if (parsed.is_object()) return extract(parsed);
        if (parsed.is_array()) {
            for (const auto& item : parsed) {
                auto lyrics = extract(item);
                if (!lyrics.empty()) return lyrics;
            }
        }
    } catch (const std::exception&) {
    }
    return {};
}

std::string trim(std::string value) {
    const auto first = std::find_if_not(
        value.begin(), value.end(),
        [](unsigned char c) { return std::isspace(c) != 0; });
    const auto last = std::find_if_not(
        value.rbegin(), value.rend(),
        [](unsigned char c) { return std::isspace(c) != 0; }).base();
    return first >= last ? std::string{} : std::string(first, last);
}

std::vector<LyricLine> parseLrc(const std::string& lrc, int offsetMs) {
    static const std::regex timestamp(
        R"(\[(\d{1,3}):(\d{2})(?:[.:](\d{1,3}))?\])");

    std::vector<LyricLine> lines;
    std::size_t start = 0;
    while (start <= lrc.size()) {
        const auto end = lrc.find('\n', start);
        std::string line = lrc.substr(
            start, end == std::string::npos ? std::string::npos : end - start);
        if (!line.empty() && line.back() == '\r') line.pop_back();

        std::vector<std::int64_t> times;
        std::size_t textStart = 0;
        for (std::sregex_iterator it(line.begin(), line.end(), timestamp), last;
             it != last; ++it) {
            const auto& match = *it;
            const int minutes = std::stoi(match[1].str());
            const int seconds = std::stoi(match[2].str());
            const std::string fraction =
                match[3].matched ? match[3].str() : std::string{"0"};
            int fractionMs = std::stoi(fraction);
            if (fraction.size() == 1) fractionMs *= 100;
            else if (fraction.size() == 2) fractionMs *= 10;
            times.push_back(
                static_cast<std::int64_t>(minutes) * 60000 +
                static_cast<std::int64_t>(seconds) * 1000 +
                fractionMs + offsetMs);
            textStart = static_cast<std::size_t>(
                match.position() + match.length());
        }

        const std::string lyricText = trim(line.substr(textStart));
        if (!lyricText.empty()) {
            for (const auto time : times) lines.push_back({time, lyricText});
        }
        if (end == std::string::npos) break;
        start = end + 1;
    }

    std::stable_sort(lines.begin(), lines.end(),
        [](const LyricLine& a, const LyricLine& b) {
            return a.timeMs < b.timeMs;
        });
    return lines;
}

std::vector<LyricLine> fetchSyncedLyrics(
    const LyricsConfig& config, std::string& error) {
    const std::string title = urlEncode(config.title);
    const std::string artist = urlEncode(config.artist);
    const std::string album = urlEncode(config.album);

    std::string path = "/api/get?track_name=" + title +
                       "&artist_name=" + artist;
    if (!album.empty()) path += "&album_name=" + album;

    auto response = httpGet(path, error);
    auto synced = extractSyncedLyrics(response);
    if (synced.empty()) {
        std::string searchError;
        response = httpGet(
            "/api/search?track_name=" + title + "&artist_name=" + artist,
            searchError);
        synced = extractSyncedLyrics(response);
        if (synced.empty() && !searchError.empty()) error = searchError;
    }

    if (synced.empty()) {
        if (error.empty()) error = "No synchronized lyrics found for this song.";
        return {};
    }

    auto result = parseLrc(synced, config.timingOffsetMs);
    if (result.empty()) error = "LRCLIB returned no timestamped lyric lines.";
    return result;
}

} // namespace

namespace graphics {
bool installGraphicsHooks();
void uninstallGraphicsHooks();
}

class ShowTheLyricsMod {
public:
    static ShowTheLyricsMod& getInstance() {
        static ShowTheLyricsMod instance;
        return instance;
    }

    ShowTheLyricsMod() : mSelf(*ll::mod::NativeMod::current()) {}

    [[nodiscard]] ll::mod::NativeMod& getSelf() const { return mSelf; }
    [[nodiscard]] bool settingsOpen() const {
        return mShowSettings.load(std::memory_order_relaxed);
    }

    bool load() {
        loadConfig();
        mSelf.getLogger().info("Show the Lyrics Windows client mod loaded.");
        return true;
    }

    bool enable() {
        if (!graphics::installGraphicsHooks()) {
            mSelf.getLogger().error("Could not install the DirectX HUD hooks.");
            return false;
        }
        mSelf.getLogger().info("Show the Lyrics enabled. Press F8 for settings.");
        return true;
    }

    bool disable() {
        stopFetcher();
        graphics::uninstallGraphicsHooks();
        mSelf.getLogger().info("Show the Lyrics disabled.");
        return true;
    }

    void toggleSettings() {
        mShowSettings.store(!mShowSettings.load(std::memory_order_relaxed),
                            std::memory_order_relaxed);
    }

    void drawOverlay() {
        drawLyricsHud();
        if (settingsOpen()) drawSettings();
    }

    void drawLyricsHud() {
        const auto config = configSnapshot();
        if (!config.showHud) return;

        std::vector<LyricLine> lyrics;
        Clock::time_point started;
        {
            std::lock_guard lock(mStateMutex);
            lyrics = mLyrics;
            started = mTrackStart;
        }
        if (lyrics.empty()) return;

        const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
            Clock::now() - started).count();
        int current = -1;
        for (std::size_t i = 0; i < lyrics.size(); ++i) {
            if (lyrics[i].timeMs <= elapsed) current = static_cast<int>(i);
            else break;
        }
        const std::size_t index = current < 0 ? 0U : static_cast<std::size_t>(current);

        ImGuiIO& io = ImGui::GetIO();
        const float bottom = std::max(25.0f, static_cast<float>(config.bottomMargin));
        ImGui::SetNextWindowPos(
            ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y - bottom),
            ImGuiCond_Always, ImVec2(0.5f, 1.0f));
        ImGui::SetNextWindowBgAlpha(0.78f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 9.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(18.0f, 12.0f));
        ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.035f, 0.055f, 0.09f, 0.94f));
        const auto flags = ImGuiWindowFlags_NoDecoration |
                           ImGuiWindowFlags_AlwaysAutoResize |
                           ImGuiWindowFlags_NoSavedSettings |
                           ImGuiWindowFlags_NoFocusOnAppearing |
                           ImGuiWindowFlags_NoNav |
                           ImGuiWindowFlags_NoInputs;
        if (ImGui::Begin("##ShowTheLyricsHUD", nullptr, flags)) {
            ImGui::TextColored(ImVec4(0.48f, 0.82f, 1.0f, 1.0f),
                               "%s  |  %s", config.title.c_str(),
                               config.artist.c_str());
            ImGui::SetWindowFontScale(config.fontSize / 16.0f);
            ImGui::TextWrapped("%s", lyrics[index].text.c_str());
            ImGui::SetWindowFontScale(1.0f);
            if (config.showNextLine && index + 1 < lyrics.size()) {
                ImGui::TextColored(ImVec4(0.72f, 0.78f, 0.87f, 0.82f),
                                   "%s", lyrics[index + 1].text.c_str());
            }
        }
        ImGui::End();
        ImGui::PopStyleColor();
        ImGui::PopStyleVar(2);
    }

    void drawSettings() {
        ImGui::SetNextWindowSize(ImVec2(430.0f, 400.0f), ImGuiCond_FirstUseEver);
        if (!ImGui::Begin("Show the Lyrics | Windows", nullptr,
                          ImGuiWindowFlags_NoCollapse)) {
            ImGui::End();
            return;
        }

        ImGui::TextDisabled("Press F8 to close this panel.");
        ImGui::Separator();
        ImGui::InputText("Song title", mTitleBuffer.data(), mTitleBuffer.size());
        ImGui::InputText("Artist", mArtistBuffer.data(), mArtistBuffer.size());
        ImGui::InputText("Album (optional)", mAlbumBuffer.data(), mAlbumBuffer.size());
        ImGui::Checkbox("Show lyrics HUD", &mUiShowHud);
        ImGui::SameLine();
        ImGui::Checkbox("Show next line", &mUiShowNextLine);
        ImGui::SliderFloat("Font size", &mUiFontSize, 18.0f, 42.0f, "%.0f");
        ImGui::SliderInt("Bottom margin", &mUiBottomMargin, 30, 300);
        ImGui::SliderInt("Timing offset (ms)", &mUiOffset, -5000, 5000);

        if (ImGui::Button("Save settings", ImVec2(145.0f, 0.0f))) {
            applyUiConfig();
            saveConfig();
            setStatus("Settings saved.");
        }
        ImGui::SameLine();
        if (ImGui::Button("Fetch synced lyrics", ImVec2(210.0f, 0.0f))) {
            applyUiConfig();
            saveConfig();
            startFetch();
        }

        ImGui::Separator();
        const auto status = statusSnapshot();
        ImGui::TextWrapped("%s", status.c_str());
        ImGui::TextDisabled("Lyrics are requested from LRCLIB over HTTPS.");
        ImGui::End();
    }

private:
    ll::mod::NativeMod& mSelf;
    std::filesystem::path mConfigPath;
    mutable std::mutex mConfigMutex;
    LyricsConfig mConfig;

    std::array<char, 256> mTitleBuffer{};
    std::array<char, 192> mArtistBuffer{};
    std::array<char, 256> mAlbumBuffer{};
    bool mUiShowHud = true;
    bool mUiShowNextLine = true;
    float mUiFontSize = 30.0f;
    int mUiBottomMargin = 95;
    int mUiOffset = 0;

    mutable std::mutex mStateMutex;
    std::vector<LyricLine> mLyrics;
    std::string mStatus{"Enter a song title and artist, then fetch lyrics."};
    Clock::time_point mTrackStart{};

    std::mutex mFetcherMutex;
    std::thread mFetcher;
    std::atomic_bool mFetcherDone{true};
    std::atomic_bool mShowSettings{false};

    template <std::size_t N>
    static void copyToBuffer(std::array<char, N>& destination,
                             const std::string& value) {
        destination.fill('\0');
        const auto count = std::min(value.size(), N - 1);
        std::copy_n(value.data(), count, destination.data());
    }

    void loadConfig() {
        mConfigPath = mSelf.getConfigDir() / "config.json";
        std::error_code ec;
        std::filesystem::create_directories(mConfigPath.parent_path(), ec);
        try {
            std::ifstream file(mConfigPath);
            if (file) {
                json parsed;
                file >> parsed;
                if (parsed.is_object()) {
                    mConfig.title = parsed.value("title", std::string{});
                    mConfig.artist = parsed.value("artist", std::string{});
                    mConfig.album = parsed.value("album", std::string{});
                    mConfig.showHud = parsed.value("showHud", true);
                    mConfig.showNextLine = parsed.value("showNextLine", true);
                    mConfig.fontSize = std::clamp(
                        parsed.value("fontSize", 30.0f), 18.0f, 42.0f);
                    mConfig.bottomMargin = std::clamp(
                        parsed.value("bottomMargin", 95), 30, 300);
                    mConfig.timingOffsetMs = std::clamp(
                        parsed.value("timingOffsetMs", 0), -5000, 5000);
                }
            }
        } catch (const std::exception& e) {
            mSelf.getLogger().warn("Could not parse config.json: {}", e.what());
        }

        copyToBuffer(mTitleBuffer, mConfig.title);
        copyToBuffer(mArtistBuffer, mConfig.artist);
        copyToBuffer(mAlbumBuffer, mConfig.album);
        mUiShowHud = mConfig.showHud;
        mUiShowNextLine = mConfig.showNextLine;
        mUiFontSize = mConfig.fontSize;
        mUiBottomMargin = mConfig.bottomMargin;
        mUiOffset = mConfig.timingOffsetMs;
        saveConfig();
    }

    void applyUiConfig() {
        std::lock_guard lock(mConfigMutex);
        mConfig.title = mTitleBuffer.data();
        mConfig.artist = mArtistBuffer.data();
        mConfig.album = mAlbumBuffer.data();
        mConfig.showHud = mUiShowHud;
        mConfig.showNextLine = mUiShowNextLine;
        mConfig.fontSize = std::clamp(mUiFontSize, 18.0f, 42.0f);
        mConfig.bottomMargin = std::clamp(mUiBottomMargin, 30, 300);
        mConfig.timingOffsetMs = std::clamp(mUiOffset, -5000, 5000);
    }

    LyricsConfig configSnapshot() const {
        std::lock_guard lock(mConfigMutex);
        return mConfig;
    }

    void saveConfig() {
        const auto config = configSnapshot();
        try {
            std::error_code ec;
            std::filesystem::create_directories(mConfigPath.parent_path(), ec);
            json output{
                {"title", config.title},
                {"artist", config.artist},
                {"album", config.album},
                {"showHud", config.showHud},
                {"showNextLine", config.showNextLine},
                {"fontSize", config.fontSize},
                {"bottomMargin", config.bottomMargin},
                {"timingOffsetMs", config.timingOffsetMs}
            };
            std::ofstream file(mConfigPath, std::ios::binary | std::ios::trunc);
            file << output.dump(2);
        } catch (const std::exception& e) {
            mSelf.getLogger().warn("Could not save config.json: {}", e.what());
        }
    }

    void setStatus(std::string value) {
        std::lock_guard lock(mStateMutex);
        mStatus = std::move(value);
    }

    std::string statusSnapshot() const {
        std::lock_guard lock(mStateMutex);
        return mStatus;
    }

    void startFetch() {
        const auto config = configSnapshot();
        if (trim(config.title).empty() || trim(config.artist).empty()) {
            setStatus("Enter both a song title and artist first.");
            return;
        }

        std::lock_guard fetchLock(mFetcherMutex);
        if (mFetcher.joinable()) {
            if (!mFetcherDone.load(std::memory_order_acquire)) {
                setStatus("A lyrics lookup is already running.");
                return;
            }
            mFetcher.join();
        }

        {
            std::lock_guard stateLock(mStateMutex);
            mLyrics.clear();
            mStatus = "Searching LRCLIB for synchronized lyrics...";
            mTrackStart = Clock::now();
        }

        mFetcherDone.store(false, std::memory_order_release);
        mFetcher = std::thread([this, config]() {
            std::string error;
            auto lines = fetchSyncedLyrics(config, error);
            {
                std::lock_guard stateLock(mStateMutex);
                if (!lines.empty()) {
                    mLyrics = std::move(lines);
                    mStatus = "Synchronized lyrics loaded.";
                } else {
                    mLyrics.clear();
                    mStatus = error.empty()
                        ? "No synchronized lyrics found." : std::move(error);
                }
            }
            mFetcherDone.store(true, std::memory_order_release);
        });
    }

    void stopFetcher() {
        std::lock_guard lock(mFetcherMutex);
        if (mFetcher.joinable()) mFetcher.join();
        mFetcherDone.store(true, std::memory_order_release);
    }

};

namespace graphics {

using PresentFn = HRESULT(__stdcall*)(IDXGISwapChain*, UINT, UINT);
using Present1Fn = HRESULT(__stdcall*)(IDXGISwapChain1*, UINT, UINT,
                                       const DXGI_PRESENT_PARAMETERS*);
using ResizeBuffersFn = HRESULT(__stdcall*)(IDXGISwapChain*, UINT, UINT, UINT,
                                            DXGI_FORMAT, UINT);
using ExecuteCommandListsFn = void(__stdcall*)(ID3D12CommandQueue*, UINT,
                                                ID3D12CommandList* const*);

PresentFn gOriginalPresent = nullptr;
Present1Fn gOriginalPresent1 = nullptr;
ResizeBuffersFn gOriginalResizeBuffers = nullptr;
ExecuteCommandListsFn gOriginalExecuteCommandLists = nullptr;

ll::memory::FuncPtr gTargetPresent = nullptr;
ll::memory::FuncPtr gDetourPresent = nullptr;
ll::memory::FuncPtr gTargetPresent1 = nullptr;
ll::memory::FuncPtr gDetourPresent1 = nullptr;
ll::memory::FuncPtr gTargetResizeBuffers = nullptr;
ll::memory::FuncPtr gDetourResizeBuffers = nullptr;
ll::memory::FuncPtr gTargetExecuteCommandLists = nullptr;
ll::memory::FuncPtr gDetourExecuteCommandLists = nullptr;

ID3D11Device* gDevice = nullptr;
ID3D11DeviceContext* gContext = nullptr;
ID3D11On12Device* gOn12 = nullptr;
ID3D12CommandQueue* gGameQueue = nullptr;

HWND gWindow = nullptr;
WNDPROC gOriginalWndProc = nullptr;
std::atomic_bool gInitialized{false};
std::atomic_bool gShuttingDown{false};
std::atomic_int gRenderInFlight{0};
std::atomic_bool gHooksInstalled{false};
bool gImGuiContextCreated = false;
bool gImGuiDx11Ready = false;
bool gImGuiWin32Ready = false;

LRESULT CALLBACK windowProc(HWND hwnd, UINT message, WPARAM wParam,
                            LPARAM lParam) {
    if (message == WM_KEYDOWN && wParam == VK_F8 &&
        (lParam & (1LL << 30)) == 0) {
        ShowTheLyricsMod::getInstance().toggleSettings();
        return 0;
    }
    if (!gShuttingDown.load(std::memory_order_acquire) &&
        gInitialized.load(std::memory_order_acquire) &&
        ShowTheLyricsMod::getInstance().settingsOpen()) {
        if (ImGui_ImplWin32_WndProcHandler(hwnd, message, wParam, lParam)) {
            return 1;
        }
    }
    if (gOriginalWndProc) {
        return CallWindowProcW(gOriginalWndProc, hwnd, message, wParam, lParam);
    }
    return DefWindowProcW(hwnd, message, wParam, lParam);
}

void removeWindowProc() {
    if (gWindow && gOriginalWndProc) {
        if (GetWindowLongPtrW(gWindow, GWLP_WNDPROC) ==
            reinterpret_cast<LONG_PTR>(&windowProc)) {
            SetWindowLongPtrW(gWindow, GWLP_WNDPROC,
                              reinterpret_cast<LONG_PTR>(gOriginalWndProc));
        }
        gOriginalWndProc = nullptr;
    }
}

void resetGraphics() {
    gInitialized.store(false, std::memory_order_release);
    if (gImGuiDx11Ready) {
        ImGui_ImplDX11_Shutdown();
        gImGuiDx11Ready = false;
    }
    if (gImGuiWin32Ready) {
        ImGui_ImplWin32_Shutdown();
        gImGuiWin32Ready = false;
    }
    if (gImGuiContextCreated) {
        ImGui::DestroyContext();
        gImGuiContextCreated = false;
    }
    if (gOn12) {
        gOn12->Release();
        gOn12 = nullptr;
    }
    if (gContext) {
        gContext->Release();
        gContext = nullptr;
    }
    if (gDevice) {
        gDevice->Release();
        gDevice = nullptr;
    }
}

bool initializeGraphics(IDXGISwapChain* swapChain) {
    if (gInitialized.load(std::memory_order_acquire)) return true;

    HRESULT hr = swapChain->GetDevice(
        __uuidof(ID3D11Device), reinterpret_cast<void**>(&gDevice));
    if (SUCCEEDED(hr) && gDevice) {
        gDevice->GetImmediateContext(&gContext);
    } else {
        if (!gGameQueue) return false;

        ID3D12Device* device12 = nullptr;
        if (FAILED(swapChain->GetDevice(
                __uuidof(ID3D12Device),
                reinterpret_cast<void**>(&device12)))) return false;

        IUnknown* queues[] = {gGameQueue};
        hr = D3D11On12CreateDevice(
            device12, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
            nullptr, 0, queues, 1, 0, &gDevice, &gContext, nullptr);
        device12->Release();
        if (FAILED(hr) || !gDevice || !gContext) {
            resetGraphics();
            return false;
        }
        if (FAILED(gDevice->QueryInterface(
                __uuidof(ID3D11On12Device),
                reinterpret_cast<void**>(&gOn12)))) {
            resetGraphics();
            return false;
        }
    }

    DXGI_SWAP_CHAIN_DESC description{};
    if (FAILED(swapChain->GetDesc(&description))) {
        resetGraphics();
        return false;
    }
    gWindow = description.OutputWindow;
    if (!gWindow) gWindow = FindWindowW(L"Minecraft", nullptr);
    if (gWindow && !gOriginalWndProc) {
        gOriginalWndProc = reinterpret_cast<WNDPROC>(
            SetWindowLongPtrW(gWindow, GWLP_WNDPROC,
                              reinterpret_cast<LONG_PTR>(&windowProc)));
    }

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    gImGuiContextCreated = true;
    ImGui::StyleColorsDark();
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowRounding = 8.0f;
    style.FrameRounding = 5.0f;
    style.GrabRounding = 5.0f;
    style.WindowBorderSize = 0.0f;

    if (gWindow) {
        gImGuiWin32Ready = ImGui_ImplWin32_Init(gWindow);
    }
    gImGuiDx11Ready = ImGui_ImplDX11_Init(gDevice, gContext);
    if (!gImGuiWin32Ready || !gImGuiDx11Ready) {
        resetGraphics();
        return false;
    }
    gInitialized.store(true, std::memory_order_release);
    return true;
}

void drawFrame(ID3D11RenderTargetView* target) {
    if (!target || !gContext) return;
    gContext->OMSetRenderTargets(1, &target, nullptr);
    ImGui_ImplDX11_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();
    ShowTheLyricsMod::getInstance().drawOverlay();
    ImGui::Render();
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
    ID3D11RenderTargetView* nullTarget = nullptr;
    gContext->OMSetRenderTargets(1, &nullTarget, nullptr);
}

void renderImGui(IDXGISwapChain* swapChain) {
    if (gShuttingDown.load(std::memory_order_acquire)) return;
    gRenderInFlight.fetch_add(1, std::memory_order_acq_rel);
    struct Guard {
        ~Guard() { gRenderInFlight.fetch_sub(1, std::memory_order_acq_rel); }
    } guard;

    if (gShuttingDown.load(std::memory_order_acquire)) return;
    if (!gInitialized.load(std::memory_order_acquire) &&
        !initializeGraphics(swapChain)) return;

    if (gOn12) {
        UINT index = 0;
        IDXGISwapChain3* swapChain3 = nullptr;
        if (SUCCEEDED(swapChain->QueryInterface(
                __uuidof(IDXGISwapChain3),
                reinterpret_cast<void**>(&swapChain3)))) {
            index = swapChain3->GetCurrentBackBufferIndex();
            swapChain3->Release();
        }

        ID3D12Resource* backBuffer = nullptr;
        if (FAILED(swapChain->GetBuffer(
                index, __uuidof(ID3D12Resource),
                reinterpret_cast<void**>(&backBuffer)))) return;

        ID3D11Resource* wrapped = nullptr;
        D3D11_RESOURCE_FLAGS flags{};
        flags.BindFlags = D3D11_BIND_RENDER_TARGET;
        const HRESULT wrapResult = gOn12->CreateWrappedResource(
            backBuffer, &flags, D3D12_RESOURCE_STATE_PRESENT,
            D3D12_RESOURCE_STATE_PRESENT, __uuidof(ID3D11Resource),
            reinterpret_cast<void**>(&wrapped));

        if (SUCCEEDED(wrapResult) && wrapped) {
            ID3D11RenderTargetView* target = nullptr;
            gDevice->CreateRenderTargetView(wrapped, nullptr, &target);
            gOn12->AcquireWrappedResources(&wrapped, 1);
            if (target) {
                drawFrame(target);
                target->Release();
            }
            gOn12->ReleaseWrappedResources(&wrapped, 1);
            wrapped->Release();
            gContext->Flush();
        }
        backBuffer->Release();
    } else {
        ID3D11Texture2D* backBuffer = nullptr;
        if (FAILED(swapChain->GetBuffer(
                0, __uuidof(ID3D11Texture2D),
                reinterpret_cast<void**>(&backBuffer)))) return;
        ID3D11RenderTargetView* target = nullptr;
        gDevice->CreateRenderTargetView(backBuffer, nullptr, &target);
        backBuffer->Release();
        if (target) {
            drawFrame(target);
            target->Release();
        }
    }
}

HRESULT __stdcall presentHook(IDXGISwapChain* swapChain,
                              UINT syncInterval, UINT flags) {
    if ((flags & DXGI_PRESENT_TEST) == 0) renderImGui(swapChain);
    return gOriginalPresent(swapChain, syncInterval, flags);
}

HRESULT __stdcall present1Hook(IDXGISwapChain1* swapChain,
                               UINT syncInterval, UINT flags,
                               const DXGI_PRESENT_PARAMETERS* parameters) {
    if ((flags & DXGI_PRESENT_TEST) == 0) renderImGui(swapChain);
    return gOriginalPresent1(swapChain, syncInterval, flags, parameters);
}

HRESULT __stdcall resizeBuffersHook(IDXGISwapChain* swapChain,
                                    UINT count, UINT width, UINT height,
                                    DXGI_FORMAT format, UINT flags) {
    resetGraphics();
    return gOriginalResizeBuffers(swapChain, count, width, height, format, flags);
}

void __stdcall executeCommandListsHook(
    ID3D12CommandQueue* queue, UINT count,
    ID3D12CommandList* const* lists) {
    if (!gGameQueue && queue &&
        queue->GetDesc().Type == D3D12_COMMAND_LIST_TYPE_DIRECT) {
        gGameQueue = queue;
        gGameQueue->AddRef();
    }
    gOriginalExecuteCommandLists(queue, count, lists);
}

bool installGraphicsHooks() {
    if (gHooksInstalled.load(std::memory_order_acquire)) return true;
    gShuttingDown.store(false, std::memory_order_release);

    HWND hwnd = FindWindowW(L"Minecraft", nullptr);
    if (!hwnd) hwnd = GetForegroundWindow();
    if (!hwnd) hwnd = GetDesktopWindow();

    DXGI_SWAP_CHAIN_DESC description{};
    description.BufferCount = 1;
    description.BufferDesc.Width = 64;
    description.BufferDesc.Height = 64;
    description.BufferDesc.RefreshRate.Numerator = 60;
    description.BufferDesc.RefreshRate.Denominator = 1;
    description.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    description.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    description.OutputWindow = hwnd;
    description.SampleDesc.Count = 1;
    description.Windowed = TRUE;
    description.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;

    D3D_FEATURE_LEVEL featureLevel = D3D_FEATURE_LEVEL_11_0;
    ID3D11Device* dummyDevice = nullptr;
    ID3D11DeviceContext* dummyContext = nullptr;
    IDXGISwapChain* dummySwapChain = nullptr;

    HRESULT result = D3D11CreateDeviceAndSwapChain(
        nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0,
        &featureLevel, 1, D3D11_SDK_VERSION, &description,
        &dummySwapChain, &dummyDevice, nullptr, &dummyContext);
    if (FAILED(result)) {
        result = D3D11CreateDeviceAndSwapChain(
            nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0,
            &featureLevel, 1, D3D11_SDK_VERSION, &description,
            &dummySwapChain, &dummyDevice, nullptr, &dummyContext);
    }
    if (FAILED(result)) return false;

    void** table = *reinterpret_cast<void***>(dummySwapChain);
    gTargetPresent = ll::memory::toFuncPtr(table[8]);
    gDetourPresent = ll::memory::toFuncPtr(&presentHook);
    ll::memory::hook(
        gTargetPresent, gDetourPresent,
        reinterpret_cast<ll::memory::FuncPtr*>(&gOriginalPresent),
        ll::memory::HookPriority::Normal);

    gTargetResizeBuffers = ll::memory::toFuncPtr(table[13]);
    gDetourResizeBuffers = ll::memory::toFuncPtr(&resizeBuffersHook);
    ll::memory::hook(
        gTargetResizeBuffers, gDetourResizeBuffers,
        reinterpret_cast<ll::memory::FuncPtr*>(&gOriginalResizeBuffers),
        ll::memory::HookPriority::Normal);

    IDXGISwapChain1* dummySwapChain1 = nullptr;
    if (SUCCEEDED(dummySwapChain->QueryInterface(
            __uuidof(IDXGISwapChain1),
            reinterpret_cast<void**>(&dummySwapChain1)))) {
        void** table1 = *reinterpret_cast<void***>(dummySwapChain1);
        gTargetPresent1 = ll::memory::toFuncPtr(table1[22]);
        gDetourPresent1 = ll::memory::toFuncPtr(&present1Hook);
        ll::memory::hook(
            gTargetPresent1, gDetourPresent1,
            reinterpret_cast<ll::memory::FuncPtr*>(&gOriginalPresent1),
            ll::memory::HookPriority::Normal);
        dummySwapChain1->Release();
    }

    dummySwapChain->Release();
    dummyDevice->Release();
    dummyContext->Release();

    ID3D12Device* dummyDevice12 = nullptr;
    if (SUCCEEDED(D3D12CreateDevice(
            nullptr, D3D_FEATURE_LEVEL_11_0, __uuidof(ID3D12Device),
            reinterpret_cast<void**>(&dummyDevice12)))) {
        D3D12_COMMAND_QUEUE_DESC queueDescription{};
        queueDescription.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
        ID3D12CommandQueue* dummyQueue = nullptr;
        if (SUCCEEDED(dummyDevice12->CreateCommandQueue(
                &queueDescription, __uuidof(ID3D12CommandQueue),
                reinterpret_cast<void**>(&dummyQueue)))) {
            void** queueTable = *reinterpret_cast<void***>(dummyQueue);
            gTargetExecuteCommandLists = ll::memory::toFuncPtr(queueTable[10]);
            gDetourExecuteCommandLists = ll::memory::toFuncPtr(&executeCommandListsHook);
            ll::memory::hook(
                gTargetExecuteCommandLists, gDetourExecuteCommandLists,
                reinterpret_cast<ll::memory::FuncPtr*>(&gOriginalExecuteCommandLists),
                ll::memory::HookPriority::Normal);
            dummyQueue->Release();
        }
        dummyDevice12->Release();
    }

    if (!gOriginalPresent || !gOriginalResizeBuffers) {
        if (gTargetPresent && gDetourPresent)
            ll::memory::unhook(gTargetPresent, gDetourPresent);
        if (gTargetResizeBuffers && gDetourResizeBuffers)
            ll::memory::unhook(gTargetResizeBuffers, gDetourResizeBuffers);
        return false;
    }

    gHooksInstalled.store(true, std::memory_order_release);
    return true;
}

void uninstallGraphicsHooks() {
    gShuttingDown.store(true, std::memory_order_release);

    if (gTargetPresent && gDetourPresent)
        ll::memory::unhook(gTargetPresent, gDetourPresent);
    if (gTargetPresent1 && gDetourPresent1)
        ll::memory::unhook(gTargetPresent1, gDetourPresent1);
    if (gTargetResizeBuffers && gDetourResizeBuffers)
        ll::memory::unhook(gTargetResizeBuffers, gDetourResizeBuffers);
    if (gTargetExecuteCommandLists && gDetourExecuteCommandLists)
        ll::memory::unhook(gTargetExecuteCommandLists, gDetourExecuteCommandLists);

    for (int i = 0; i < 200 &&
         gRenderInFlight.load(std::memory_order_acquire) > 0; ++i) {
        Sleep(10);
    }

    resetGraphics();
    removeWindowProc();
    gWindow = nullptr;
    if (gGameQueue) {
        gGameQueue->Release();
        gGameQueue = nullptr;
    }
    gHooksInstalled.store(false, std::memory_order_release);
}

} // namespace graphics

} // namespace show_the_lyrics::windows

LL_REGISTER_MOD(show_the_lyrics::windows::ShowTheLyricsMod,
                show_the_lyrics::windows::ShowTheLyricsMod::getInstance())
