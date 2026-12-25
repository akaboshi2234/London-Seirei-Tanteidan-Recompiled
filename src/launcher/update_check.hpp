#pragma once
// Core of the launcher's opt-in update checker.
//
// Pure logic (semver comparison, GitHub Releases parsing, preference helpers
// and the asynchronous check state machine) lives here so deterministic tests
// can cover it without a network connection or UI.  The per-platform HTTP
// transport lives in update_check.cpp.  Nothing in this module downloads or
// installs files: a check only returns the release page URL.
#include "json.hpp"
#include <atomic>
#include <charconv>
#include <cstddef>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>

namespace london::update {

inline constexpr const char* kLatestUrl =
    "https://api.github.com/repos/akaboshi2234/London-Seirei-Tanteidan-Recompiled/releases/latest";
inline constexpr const char* kReleasesUrl =
    "https://api.github.com/repos/akaboshi2234/London-Seirei-Tanteidan-Recompiled/releases?per_page=20";
inline constexpr const char* kReleasesPageUrl =
    "https://github.com/akaboshi2234/London-Seirei-Tanteidan-Recompiled/releases";
inline constexpr const char* kTagUrlPrefix =
    "https://github.com/akaboshi2234/London-Seirei-Tanteidan-Recompiled/releases/tag/";
inline constexpr const char* kConfigKey = "checkUpdates";
inline constexpr const char* kDefaultUserAgent = "LondonRecompiled";
inline constexpr std::size_t kMaxResponseBytes = 1024 * 1024;

inline std::string userAgentFor(const std::string& version) {
    if (version.empty()) return kDefaultUserAgent;
    return std::string(kDefaultUserAgent) + "/" + version;
}

struct Version {
    int major = 0;
    int minor = 0;
    int patch = 0;
    std::string prerelease;
};

namespace detail {

inline bool allDigits(std::string_view text) noexcept {
    if (text.empty()) return false;
    for (char c : text)
        if (c < '0' || c > '9') return false;
    return true;
}

inline bool validIdentifierChars(std::string_view text) noexcept {
    if (text.empty()) return false;
    for (char c : text) {
        const bool ok = (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') ||
                        (c >= 'a' && c <= 'z') || c == '-';
        if (!ok) return false;
    }
    return true;
}

// Numeric version components and numeric prerelease identifiers follow semver:
// no sign, no empty value and no leading zeros.
inline bool parseNumber(std::string_view text, int& out) noexcept {
    if (!allDigits(text)) return false;
    if (text.size() > 1 && text[0] == '0') return false;
    int value = 0;
    const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
    if (result.ec != std::errc{} || result.ptr != text.data() + text.size() || value < 0)
        return false;
    out = value;
    return true;
}

inline bool validPrereleaseIdentifier(std::string_view id) noexcept {
    if (!validIdentifierChars(id)) return false;
    if (allDigits(id) && id.size() > 1 && id[0] == '0') return false;
    return true;
}

inline bool validDotList(std::string_view text, bool numericRules) noexcept {
    if (text.empty()) return false;
    std::size_t start = 0;
    while (start <= text.size()) {
        const std::size_t dot = text.find('.', start);
        const std::size_t end = dot == std::string_view::npos ? text.size() : dot;
        const std::string_view id = text.substr(start, end - start);
        if (numericRules ? !validPrereleaseIdentifier(id) : !validIdentifierChars(id))
            return false;
        if (dot == std::string_view::npos) break;
        start = dot + 1;
    }
    return true;
}

// Semver 2.0.0 prerelease precedence: numeric identifiers compare numerically
// (length first so arbitrarily large numbers never overflow), numeric sorts
// before alphanumeric, and a shorter identifier list sorts first when equal.
inline int comparePrerelease(std::string_view a, std::string_view b) noexcept {
    std::size_t ai = 0, bi = 0;
    while (true) {
        if (ai >= a.size() && bi >= b.size()) return 0;
        if (ai >= a.size()) return -1;
        if (bi >= b.size()) return 1;
        std::size_t ae = a.find('.', ai);
        if (ae == std::string_view::npos) ae = a.size();
        std::size_t be = b.find('.', bi);
        if (be == std::string_view::npos) be = b.size();
        const std::string_view x = a.substr(ai, ae - ai);
        const std::string_view y = b.substr(bi, be - bi);
        const bool xn = allDigits(x), yn = allDigits(y);
        int cmp = 0;
        if (xn && yn) {
            if (x.size() != y.size())
                cmp = x.size() < y.size() ? -1 : 1;
            else {
                const int c = x.compare(y);
                cmp = c < 0 ? -1 : c > 0 ? 1 : 0;
            }
        } else if (xn != yn) {
            cmp = xn ? -1 : 1;
        } else {
            const int c = x.compare(y);
            cmp = c < 0 ? -1 : c > 0 ? 1 : 0;
        }
        if (cmp != 0) return cmp;
        ai = ae + 1;
        bi = be + 1;
    }
}

}  // namespace detail

// Parses "[v|V]major.minor.patch[-prerelease][+build]".  Malformed text simply
// returns false (never throws, never crashes).
inline bool parseVersion(std::string_view text, Version& out) {
    try {
        Version parsed;
        if (!text.empty() && (text.front() == 'v' || text.front() == 'V'))
            text.remove_prefix(1);
        if (text.empty()) return false;

        const std::size_t plus = text.find('+');
        if (plus != std::string_view::npos) {
            const std::string_view build = text.substr(plus + 1);
            if (!detail::validDotList(build, false)) return false;
            text = text.substr(0, plus);
        }

        std::string_view prerelease;
        const std::size_t dash = text.find('-');
        if (dash != std::string_view::npos) {
            prerelease = text.substr(dash + 1);
            if (!detail::validDotList(prerelease, true)) return false;
            text = text.substr(0, dash);
        }

        const std::size_t first = text.find('.');
        if (first == std::string_view::npos) return false;
        const std::size_t second = text.find('.', first + 1);
        if (second == std::string_view::npos) return false;
        if (text.find('.', second + 1) != std::string_view::npos) return false;
        if (!detail::parseNumber(text.substr(0, first), parsed.major)) return false;
        if (!detail::parseNumber(text.substr(first + 1, second - first - 1), parsed.minor)) return false;
        if (!detail::parseNumber(text.substr(second + 1), parsed.patch)) return false;
        if (!prerelease.empty()) parsed.prerelease = std::string(prerelease);

        out = std::move(parsed);
        return true;
    } catch (...) {
        return false;
    }
}

inline int compareVersions(const Version& a, const Version& b) noexcept {
    if (a.major != b.major) return a.major < b.major ? -1 : 1;
    if (a.minor != b.minor) return a.minor < b.minor ? -1 : 1;
    if (a.patch != b.patch) return a.patch < b.patch ? -1 : 1;
    if (a.prerelease.empty() && b.prerelease.empty()) return 0;
    if (a.prerelease.empty()) return 1;
    if (b.prerelease.empty()) return -1;
    return detail::comparePrerelease(a.prerelease, b.prerelease);
}

// Compares two version strings.  Invalid input is treated as "not newer" (0).
inline int compareVersionStrings(std::string_view a, std::string_view b) noexcept {
    Version va, vb;
    if (!parseVersion(a, va) || !parseVersion(b, vb)) return 0;
    return compareVersions(va, vb);
}

// True only when both versions are valid and `remote` is strictly greater.
// Malformed tags return false (treated as "no update").
inline bool isNewer(std::string_view current, std::string_view remote) noexcept {
    Version local, latest;
    if (!parseVersion(current, local) || !parseVersion(remote, latest)) return false;
    return compareVersions(latest, local) > 0;
}

struct UpdateRelease {
    bool valid = false;   // a published release of this repository was parsed
    std::string version;  // normalized remote version when it is newer than local
    std::string url;      // release page when it is newer than local
    std::string name;     // release title, may be empty
    std::string assetName;
    std::string assetUrl;
    long long assetSize = 0;
};

namespace detail {

inline bool jsonBoolFlag(const nlohmann::json& item, const char* key, bool& out) noexcept {
    try {
        if (!item.contains(key)) {
            out = false;
            return true;
        }
        if (!item[key].is_boolean()) return false;
        out = item[key].get<bool>();
        return true;
    } catch (...) {
        return false;
    }
}

inline std::string currentPlatform() {
#if defined(__ANDROID__)
    return "android";
#elif defined(_WIN32)
    return "windows";
#else
    return "linux";
#endif
}

inline bool platformAsset(const nlohmann::json& item, const std::string& platform,
                          std::string& name, std::string& url, long long& size) {
    if (!item.contains("assets") || !item["assets"].is_array()) return false;
    for (const auto& asset : item["assets"]) {
        if (!asset.is_object()) continue;
        if (!asset.contains("name") || !asset["name"].is_string()) continue;
        if (!asset.contains("browser_download_url") || !asset["browser_download_url"].is_string()) continue;
        const std::string assetName = asset["name"].get<std::string>();
        const bool match = platform == "android" ? assetName.find("-android.apk") != std::string::npos
            : platform == "windows" ? assetName.find("-Windows-x64.zip") != std::string::npos
            : assetName.find("-Linux-x64.tar.gz") != std::string::npos;
        if (!match) continue;
        const std::string assetUrl = asset["browser_download_url"].get<std::string>();
        if (assetUrl.rfind("https://", 0) != 0) continue;
        long long assetSize = 0;
        if (asset.contains("size") && asset["size"].is_number_integer())
            assetSize = asset["size"].get<long long>();
        name = assetName;
        url = assetUrl;
        size = assetSize;
        return true;
    }
    return false;
}

inline UpdateRelease releaseFromJson(const nlohmann::json& item, std::string_view current,
                                     const std::string& platform = currentPlatform()) noexcept {
    try {
        if (!item.is_object()) return {};
        if (!item.contains("tag_name") || !item["tag_name"].is_string()) return {};
        if (!item.contains("html_url") || !item["html_url"].is_string()) return {};
        bool draft = false, prerelease = false;
        if (!jsonBoolFlag(item, "draft", draft) || !jsonBoolFlag(item, "prerelease", prerelease))
            return {};
        if (draft || prerelease) return {};

        const std::string tag = item["tag_name"].get<std::string>();
        const std::string url = item["html_url"].get<std::string>();
        Version remote;
        if (tag.size() > 128 || !parseVersion(tag, remote)) return {};
        // Prerelease tags are never offered as updates even when GitHub did
        // not flag the release as prerelease.
        if (!remote.prerelease.empty()) return {};
        if (url != std::string(kTagUrlPrefix) + tag) return {};

        UpdateRelease release;
        release.valid = true;
        if (item.contains("name") && item["name"].is_string())
            release.name = item["name"].get<std::string>();
        if (!isNewer(current, tag)) return release;
        release.version = (tag.front() == 'v' || tag.front() == 'V') ? tag.substr(1) : tag;
        release.url = url;
        platformAsset(item, platform, release.assetName, release.assetUrl, release.assetSize);
        return release;
    } catch (...) {
        return {};
    }
}

}  // namespace detail

// Parses a GitHub "release" object.  Drafts, prereleases and malformed tags
// yield valid=false; a valid release older than or equal to `current` yields
// valid=true with an empty version (no update).
inline UpdateRelease updateRelease(const std::string& body, const std::string& current,
                                  const std::string& platform = detail::currentPlatform()) noexcept {
    try {
        const auto doc = nlohmann::json::parse(body, nullptr, false);
        if (!doc.is_object()) return {};
        return detail::releaseFromJson(doc, current, platform);
    } catch (...) {
        return {};
    }
}

// Scans a GitHub "releases" array and picks the highest valid version newer
// than `current` (used when the latest release is not a launcher version).
inline UpdateRelease updateReleaseList(const std::string& body, const std::string& current,
                                      const std::string& platform = detail::currentPlatform()) noexcept {
    try {
        const auto doc = nlohmann::json::parse(body, nullptr, false);
        if (!doc.is_array()) return {};
        UpdateRelease best;
        bool bestNewer = false;
        for (const auto& item : doc) {
            auto release = detail::releaseFromJson(item, current, platform);
            if (!release.valid) continue;
            if (release.version.empty()) {
                if (!best.valid) best = std::move(release);
                continue;
            }
            if (!bestNewer || isNewer(best.version, release.version)) {
                best = std::move(release);
                bestNewer = true;
            }
        }
        return best;
    } catch (...) {
        return {};
    }
}

struct CheckOutcome {
    enum class Status { Available, UpToDate, Error };
    Status status = Status::Error;
    std::string version;
    std::string url;
    std::string name;
    std::string assetName;
    std::string assetUrl;
    long long assetSize = 0;
    std::string error;
};

using FetchFn =
    std::function<bool(const std::string& url, std::string& body, std::string& error,
                       const std::atomic<bool>* cancel)>;

// Pure orchestration of one check: GET /releases/latest, fall back to the
// recent releases list when the latest release is not a launcher version, then
// compare against `currentVersion`.  Any failure becomes Status::Error with a
// short machine-readable message; malformed responses never throw.
inline CheckOutcome evaluateCheck(const std::string& currentVersion, const FetchFn& fetch,
                                  const std::atomic<bool>* cancel = nullptr,
                                  const std::string& platform = detail::currentPlatform()) noexcept {
    auto failed = [](std::string message) {
        CheckOutcome out;
        out.status = CheckOutcome::Status::Error;
        out.error = std::move(message);
        return out;
    };
    auto cancelled = [cancel]() {
        return cancel && cancel->load(std::memory_order_relaxed);
    };
    try {
        if (!fetch) return failed("no transport");
        if (cancelled()) return failed("cancelled");
        std::string body, error;
        if (!fetch(kLatestUrl, body, error, cancel))
            return failed(error.empty() ? "network error" : error);
        if (cancelled()) return failed("cancelled");
        UpdateRelease release = updateRelease(body, currentVersion, platform);
        if (!release.valid) {
            std::string listBody, listError;
            if (!fetch(kReleasesUrl, listBody, listError, cancel))
                return failed(listError.empty() ? "network error" : listError);
            if (cancelled()) return failed("cancelled");
            release = updateReleaseList(listBody, currentVersion, platform);
        }
        if (!release.valid) return failed("unexpected release");
        CheckOutcome out;
        if (release.version.empty()) {
            out.status = CheckOutcome::Status::UpToDate;
            return out;
        }
        out.status = CheckOutcome::Status::Available;
        out.version = std::move(release.version);
        out.url = std::move(release.url);
        out.name = std::move(release.name);
        out.assetName = std::move(release.assetName);
        out.assetUrl = std::move(release.assetUrl);
        out.assetSize = release.assetSize;
        return out;
    } catch (...) {
        return failed("update check failed");
    }
}

// Opt-in preference stored in the launcher's existing settings object under
// its own key.  Missing, corrupted or non-boolean values mean disabled.
inline bool preferenceEnabled(const nlohmann::json& config) noexcept {
    try {
        if (!config.is_object()) return false;
        const auto it = config.find(kConfigKey);
        if (it == config.end() || !it->is_boolean()) return false;
        return it->get<bool>();
    } catch (...) {
        return false;
    }
}

inline void setPreference(nlohmann::json& config, bool enabled) {
    if (!config.is_object()) config = nlohmann::json::object();
    config[kConfigKey] = enabled;
}

// Shared state between the UI thread and the detached check worker.  Fields
// `running`, `checked`, `error`, `version`, `url` and `name` are read under
// `mu`; `cancel` is atomic so the transport can abort without taking the lock.
struct UpdateState {
    std::mutex mu;
    bool running = false;
    bool checked = false;
    unsigned generation = 0;
    std::string error, version, url, name;
    std::string assetUrl, assetName;
    long long assetSize = 0;
    bool downloading = false;
    bool downloaded = false;
    int progress = 0;
    std::string path, downloadError;
    bool active = false;
    bool restart = false;
    std::atomic<bool> cancel{false};
};

// Platform HTTP transport (WinHTTP / libcurl via dlopen / Android
// HttpURLConnection).  Only HTTPS URLs are accepted, responses are capped at
// kMaxResponseBytes and the whole operation has a short timeout.
bool httpGet(const std::string& url, std::string& body, std::string& error,
             const std::string& userAgent = {}, const std::atomic<bool>* cancel = nullptr);

// Starts one check outside the caller's thread.  `fetch` defaults to the
// platform transport; tests can inject a deterministic fake.  At most one
// request is in flight at a time; requesting again while a cancelled request
// is still unwinding restarts once it finishes.
void startCheck(const std::shared_ptr<UpdateState>& state, const std::string& currentVersion,
                FetchFn fetch = {});

// Cancels an in-flight check and clears the visible result.  Never blocks on
// the network and is safe to call from the UI thread.
void cancelCheck(const std::shared_ptr<UpdateState>& state);

using ProgressFn = std::function<void(long long now, long long total)>;
using DownloadFn = std::function<bool(const std::string& url, const std::string& dest,
                                      const ProgressFn& progress, std::string& error,
                                      const std::atomic<bool>* cancel)>;

// Downloads the verified HTTPS asset from the release selected by the last
// check.  The destination is written atomically (partial file removed on
// failure); progress is 0..100 in UpdateState::progress.
void startDownload(const std::shared_ptr<UpdateState>& state, const std::string& dest,
                   DownloadFn download = {});
void downloadFile(const std::string& url, const std::string& dest, const ProgressFn& progress,
                  std::string& error, const std::atomic<bool>* cancel);

// Applies a downloaded PC package when the launcher exits, then starts the new
// launcher.  Android gives the downloaded APK to the system installer instead.
void applyAndRestart(const std::string& archive, const std::string& base);

#if defined(__ANDROID__)
void androidInstallUpdate(const std::string& path);
// Opens the Android import screen again (used by Settings > Advanced when a
// recompilation is already complete and the home import button is hidden).
void androidStartImport();
void androidChooseMusicFolder();
std::string androidTakeMusicFolder();
void androidCopyMusic(const std::string& uri, const std::string& srcDir);
void androidOpenMusicFolder(const std::string& uri);
#endif

}  // namespace london::update
