// Deterministic offline tests for the update checker core (semver, GitHub
// release parsing, preference persistence and the async error state).
#include "../src/launcher/update_check.hpp"
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <thread>

using namespace london::update;
using json = nlohmann::json;
namespace fs = std::filesystem;

static int failures = 0;
#define CHECK(expr)                                                               \
    do {                                                                          \
        if (!(expr)) {                                                            \
            std::cerr << "FAIL line " << __LINE__ << ": " << #expr << '\n';       \
            ++failures;                                                           \
        }                                                                         \
    } while (false)

static std::string readFile(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

static std::string releaseBody(const std::string& tag, const std::string& url,
                               const std::string& name, const std::string& flags = "") {
    return "{\"tag_name\":\"" + tag + "\",\"html_url\":\"" + url + "\",\"name\":\"" + name +
           "\"" + flags + "}";
}

int main(int argc, char** argv) {
    fs::path fixtureDir = "tests/fixtures/update";
    fs::path realResponse;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--fixtures" && i + 1 < argc) {
            fixtureDir = argv[++i];
        } else if (arg == "--real" && i + 1 < argc) {
            realResponse = argv[++i];
        } else if (arg.rfind("--", 0) != 0) {
            realResponse = arg;  // backwards compatible positional response file
        }
    }
    if (!realResponse.empty()) {
        // Optional confirmation against a saved real GitHub API response.
        auto release = updateRelease(readFile(realResponse), "0.0.0");
        if (!release.valid || release.version.empty()) {
            std::cerr << "real release response not parsed\n";
            return 1;
        }
        std::cout << "real GitHub response parsed: " << release.version << '\n';
    }

    Version v;
    // Parsing: strict major.minor.patch with optional v prefix and semver suffix.
    CHECK(parseVersion("1.2.3", v) && v.major == 1 && v.minor == 2 && v.patch == 3 && v.prerelease.empty());
    CHECK(parseVersion("v1.2.3", v) && v.major == 1 && v.minor == 2 && v.patch == 3);
    CHECK(parseVersion("v0.0.0", v) && v.major == 0 && v.minor == 0 && v.patch == 0);
    CHECK(parseVersion("V12.34.56+build.5", v) && v.major == 12 && v.minor == 34 && v.patch == 56 &&
          v.prerelease.empty());
    CHECK(parseVersion("1.2.3-alpha.1", v) && v.prerelease == "alpha.1");
    CHECK(!parseVersion("", v));
    CHECK(!parseVersion("v", v));
    CHECK(!parseVersion("1.2", v));
    CHECK(!parseVersion("1.2.3.4", v));
    CHECK(!parseVersion("1..3", v));
    CHECK(!parseVersion("01.2.3", v));
    CHECK(!parseVersion("1.02.3", v));
    CHECK(!parseVersion("1.2.03", v));
    CHECK(!parseVersion("1x2x3", v));
    CHECK(!parseVersion("1.2.x", v));
    CHECK(!parseVersion(" 1.2.3", v));
    CHECK(!parseVersion("1.2.3 ", v));
    CHECK(!parseVersion("1.2.3-", v));
    CHECK(!parseVersion("1.2.3-alpha..1", v));
    CHECK(!parseVersion("1.2.3-01", v));
    CHECK(!parseVersion("1.2.3+", v));

    // Equality / remote greater / remote lower / v prefix.
    CHECK(!isNewer("1.2.3", "1.2.3"));
    CHECK(!isNewer("v1.2.3", "1.2.3"));
    CHECK(!isNewer("1.2.3", "v1.2.3"));
    CHECK(isNewer("1.9.9", "1.10.0"));
    CHECK(isNewer("0.9.9", "v0.10.0"));
    CHECK(isNewer("v1.2.3", "v1.2.4"));
    CHECK(isNewer("1.2.3", "2.0.0"));
    CHECK(!isNewer("1.10.0", "1.9.9"));
    CHECK(!isNewer("2.0.0", "1.99.99"));
    CHECK(compareVersionStrings("v1.2.3", "1.2.3") == 0);
    CHECK(compareVersionStrings("1.10.0", "1.9.9") > 0);
    CHECK(compareVersionStrings("1.9.9", "1.10.0") < 0);
    CHECK(compareVersionStrings("garbage", "1.0.0") == 0);

    // Prerelease precedence (semver 2.0.0).
    CHECK(isNewer("1.0.0-alpha", "1.0.0-alpha.1"));
    CHECK(isNewer("1.0.0-alpha.1", "1.0.0-alpha.beta"));
    CHECK(isNewer("1.0.0-alpha.beta", "1.0.0-beta"));
    CHECK(isNewer("1.0.0-beta", "1.0.0-beta.2"));
    CHECK(isNewer("1.0.0-beta.2", "1.0.0-beta.11"));
    CHECK(isNewer("1.0.0-beta.11", "1.0.0-rc.1"));
    CHECK(isNewer("1.0.0-rc.1", "1.0.0"));
    CHECK(!isNewer("1.0.0", "1.0.0-rc.1"));
    CHECK(!isNewer("1.0.0-beta.11", "1.0.0-beta.2"));
    CHECK(!isNewer("1.0.0-alpha", "1.0.0-alpha"));

    // Invalid tags never throw and never report an update.
    CHECK(!isNewer("1.0.0", "not-a-version"));
    CHECK(!isNewer("bad", "2.0.0"));
    CHECK(!isNewer("1.0.0", "1.0.0-beta..1"));
    CHECK(!isNewer("1.0.0", "v2"));
    CHECK(!isNewer("1.0.0", "999999999999999999999.0.0"));

    const std::string tagUrl = std::string(kTagUrlPrefix) + "v1.10.0";
    const std::string newerBody =
        releaseBody("v1.10.0", tagUrl, "Release 1.10", ",\"draft\":false,\"prerelease\":false");
    auto newer = updateRelease(newerBody, "1.9.9");
    CHECK(newer.valid && newer.version == "1.10.0" && newer.url == tagUrl && newer.name == "Release 1.10");
    auto equal = updateRelease(newerBody, "1.10.0");
    CHECK(equal.valid && equal.version.empty() && equal.url.empty());
    auto older = updateRelease(newerBody, "1.11.0");
    CHECK(older.valid && older.version.empty());

    CHECK(!updateRelease(releaseBody("v1.10.0", tagUrl, "draft", ",\"draft\":true"), "1.9.9").valid);
    CHECK(!updateRelease(releaseBody("v1.10.0", tagUrl, "pre", ",\"prerelease\":true"), "1.9.9").valid);
    CHECK(!updateRelease(releaseBody("v1.10.0", tagUrl, "bad", ",\"draft\":\"false\""), "1.9.9").valid);
    CHECK(!updateRelease(releaseBody("v1.10.0", "https://evil.invalid/x", "x"), "1.9.9").valid);
    CHECK(!updateRelease(releaseBody("v1.10.0", std::string(kTagUrlPrefix) + "v1.10.1", "x"), "1.9.9").valid);
    CHECK(!updateRelease(releaseBody("v1.10.0-beta", std::string(kTagUrlPrefix) + "v1.10.0-beta", "x"),
                         "1.9.9").valid);
    CHECK(!updateRelease("{broken", "1.9.9").valid);
    CHECK(!updateRelease("[]", "1.9.9").valid);
    const std::string plainTag = std::string(kTagUrlPrefix) + "1.10.0";
    auto noV = updateRelease(releaseBody("1.10.0", plainTag, ""), "1.9.9");
    CHECK(noV.valid && noV.version == "1.10.0" && noV.url == plainTag);

    // Release list fallback: highest valid newer version, drafts/prereleases/tag junk skipped.
    const std::string listBody =
        "[" + releaseBody("music-v1", "https://example.invalid/music", "music") + "," +
        releaseBody("v9.9.9", std::string(kTagUrlPrefix) + "v9.9.9", "draft", ",\"draft\":true") + "," +
        releaseBody("v8.8.8", std::string(kTagUrlPrefix) + "v8.8.8", "pre", ",\"prerelease\":true") + "," +
        releaseBody("v1.9.9", std::string(kTagUrlPrefix) + "v1.9.9", "old") + "," +
        releaseBody("v1.10.0", tagUrl, "new") + "," +
        releaseBody("v1.2.0", std::string(kTagUrlPrefix) + "v1.2.0", "older") + "]";
    auto best = updateReleaseList(listBody, "1.0.0");
    CHECK(best.valid && best.version == "1.10.0" && best.url == tagUrl && best.name == "new");
    auto none = updateReleaseList(listBody, "1.10.0");
    CHECK(none.valid && none.version.empty());
    CHECK(!updateReleaseList("{}", "1.0.0").valid);
    CHECK(!updateReleaseList("[{\"tag_name\":\"junk\"}]", "1.0.0").valid);
    CHECK(updateReleaseList("[" + releaseBody("v1.2.0", std::string(kTagUrlPrefix) + "v1.2.0", "old") + "]",
                            "1.0.0").valid);

    // evaluateCheck with fabricated transports (no sockets).
    FetchFn latestOk = [&](const std::string& url, std::string& body, std::string&, const std::atomic<bool>*) {
        if (url != kLatestUrl) return false;
        body = newerBody;
        return true;
    };
    auto outcome = evaluateCheck("1.9.9", latestOk);
    CHECK(outcome.status == CheckOutcome::Status::Available && outcome.version == "1.10.0" &&
          outcome.url == tagUrl && outcome.name == "Release 1.10");
    auto upToDate = evaluateCheck("1.10.0", latestOk);
    CHECK(upToDate.status == CheckOutcome::Status::UpToDate);

    int calls = 0;
    FetchFn fallback = [&](const std::string& url, std::string& body, std::string&, const std::atomic<bool>*) {
        ++calls;
        if (url == kLatestUrl) {
            body = releaseBody("music-v1", "https://example.invalid/music", "music");
            return true;
        }
        if (url == kReleasesUrl) {
            body = listBody;
            return true;
        }
        return false;
    };
    auto scanned = evaluateCheck("1.0.0", fallback);
    CHECK(scanned.status == CheckOutcome::Status::Available && scanned.version == "1.10.0" && calls == 2);

    FetchFn httpError = [](const std::string&, std::string&, std::string& error, const std::atomic<bool>*) {
        error = "HTTP 403";
        return false;
    };
    auto failedHttp = evaluateCheck("1.9.9", httpError);
    CHECK(failedHttp.status == CheckOutcome::Status::Error && failedHttp.error == "HTTP 403");

    FetchFn broken = [](const std::string& url, std::string& body, std::string&, const std::atomic<bool>*) {
        body = url == kLatestUrl ? std::string("{broken") : std::string("[]");
        return true;
    };
    auto failedParse = evaluateCheck("1.9.9", broken);
    CHECK(failedParse.status == CheckOutcome::Status::Error && failedParse.error == "unexpected release");

    FetchFn throws = [](const std::string&, std::string&, std::string&, const std::atomic<bool>*) -> bool {
        throw std::runtime_error("boom");
    };
    CHECK(evaluateCheck("1.9.9", throws).status == CheckOutcome::Status::Error);

    std::atomic<bool> cancel{true};
    int called = 0;
    FetchFn counted = [&](const std::string&, std::string&, std::string&, const std::atomic<bool>*) {
        ++called;
        return true;
    };
    auto cancelled = evaluateCheck("1.9.9", counted, &cancel);
    CHECK(cancelled.status == CheckOutcome::Status::Error && cancelled.error == "cancelled" && called == 0);

    // Local JSON fixtures (offline): parser and check outcomes for the cases
    // listed by the feature's acceptance criteria.
    {
        auto fixture = [&](const char* name) { return readFile(fixtureDir / name); };
        CHECK(fs::exists(fixtureDir / "release_newer.json"));
        const std::string newerJson = fixture("release_newer.json");
        const std::string tag07 = std::string(kTagUrlPrefix) + "v0.7.0";

        auto newerFixture = updateRelease(newerJson, "0.6.0");
        CHECK(newerFixture.valid && newerFixture.version == "1.10.0" &&
              newerFixture.name == "London 1.10" &&
              newerFixture.url ==
                  "https://github.com/akaboshi2234/London-Seirei-Tanteidan-Recompiled/releases/tag/v1.10.0");
        auto equalFixture = updateRelease(fixture("release_equal.json"), "0.6.0");
        CHECK(equalFixture.valid && equalFixture.version.empty());
        auto olderFixture = updateRelease(fixture("release_older.json"), "0.6.0");
        CHECK(olderFixture.valid && olderFixture.version.empty());
        CHECK(!updateRelease(fixture("release_prerelease.json"), "0.6.0").valid);
        CHECK(!updateRelease(fixture("release_prerelease_tag.json"), "0.6.0").valid);
        CHECK(!updateRelease(fixture("release_invalid_tag.json"), "0.6.0").valid);
        CHECK(!updateRelease(fixture("release_draft.json"), "0.6.0").valid);
        CHECK(!updateRelease(fixture("release_latest_nonversion.json"), "0.6.0").valid);
        // Truncated JSON must fall back to invalid without throwing.
        const std::string truncated = fixture("release_truncated.json");
        CHECK(!truncated.empty() && !updateRelease(truncated, "0.6.0").valid);
        const auto parsedTruncated = json::parse(truncated, nullptr, false);
        CHECK(parsedTruncated.is_discarded());

        // 404/403 response bodies are rejected as release objects and the
        // transport error itself is reported as an error state.
        CHECK(!updateRelease(fixture("http_404.json"), "0.6.0").valid);
        CHECK(!updateRelease(fixture("http_403.json"), "0.6.0").valid);
        for (const char* code : {"404", "403"}) {
            const std::string body = fixture(code == std::string("404") ? "http_404.json" : "http_403.json");
            const std::string errorText = std::string("HTTP ") + code;
            FetchFn httpStatusError = [&](const std::string&, std::string& out,
                                          std::string& error, const std::atomic<bool>*) {
                out = body;
                error = errorText;
                return false;
            };
            auto result = evaluateCheck("0.6.0", httpStatusError);
            CHECK(result.status == CheckOutcome::Status::Error && result.error == errorText &&
                  result.version.empty());
        }
        // A GitHub error document delivered with HTTP 200 is not a release
        // either: the fallback list is empty and the check reports an error.
        FetchFn errorBodyAsSuccess = [&](const std::string& url, std::string& out,
                                         std::string&, const std::atomic<bool>*) {
            out = url == kLatestUrl ? fixture("http_404.json") : fixture("releases_empty.json");
            return true;
        };
        auto unexpected = evaluateCheck("0.6.0", errorBodyAsSuccess);
        CHECK(unexpected.status == CheckOutcome::Status::Error && unexpected.error == "unexpected release");

        // Latest release is a non-launcher tag -> fallback list picks 0.7.0.
        int fixtureCalls = 0;
        FetchFn latestToFallback = [&](const std::string& url, std::string& out,
                                       std::string&, const std::atomic<bool>*) {
            ++fixtureCalls;
            if (url == kLatestUrl) {
                out = fixture("release_latest_nonversion.json");
                return true;
            }
            if (url == kReleasesUrl) {
                out = fixture("releases_list.json");
                return true;
            }
            return false;
        };
        auto fallbackOutcome = evaluateCheck("0.6.0", latestToFallback);
        CHECK(fallbackOutcome.status == CheckOutcome::Status::Available &&
              fallbackOutcome.version == "0.7.0" && fallbackOutcome.url == tag07 && fixtureCalls == 2);
        auto fallbackUpToDate = evaluateCheck("0.7.0", latestToFallback);
        CHECK(fallbackUpToDate.status == CheckOutcome::Status::UpToDate);
        auto listFixture = updateReleaseList(fixture("releases_list.json"), "0.6.0");
        CHECK(listFixture.valid && listFixture.version == "0.7.0" && listFixture.name == "0.7");
        CHECK(!updateReleaseList(fixture("releases_empty.json"), "0.6.0").valid);
        CHECK(!updateReleaseList(fixture("release_truncated.json"), "0.6.0").valid);
    }

    // Preference: own key, default OFF, tolerant to absent/corrupt values.
    json config = json::object();
    CHECK(!preferenceEnabled(config));
    config[kConfigKey] = true;
    CHECK(preferenceEnabled(config));
    config[kConfigKey] = "true";
    CHECK(!preferenceEnabled(config));
    config[kConfigKey] = 1;
    CHECK(!preferenceEnabled(config));
    CHECK(!preferenceEnabled(json::array()));
    CHECK(!preferenceEnabled(json(nullptr)));
    json brokenConfig = json::array();
    setPreference(brokenConfig, true);
    CHECK(brokenConfig.is_object() && preferenceEnabled(brokenConfig));
    setPreference(brokenConfig, false);
    CHECK(!preferenceEnabled(brokenConfig));

    // Toggle persistence on disk: default OFF, write/read round trip and a
    // corrupted launcher.json must not throw or enable the option.
    {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        const fs::path dir = fs::temp_directory_path() / ("london-update-test-" + std::to_string(stamp));
        fs::create_directories(dir);
        const fs::path file = dir / "launcher.json";

        // Missing file / missing key stays OFF (default).
        CHECK(!preferenceEnabled(json::parse("{}", nullptr, false)));
        json on = json::object();
        setPreference(on, true);
        {
            std::ofstream out(file, std::ios::binary | std::ios::trunc);
            out << on.dump();
        }
        const auto loadedOn = json::parse(readFile(file), nullptr, false);
        CHECK(loadedOn.is_object() && preferenceEnabled(loadedOn));

        json off = json::object();
        setPreference(off, false);
        {
            std::ofstream out(file, std::ios::binary | std::ios::trunc);
            out << off.dump();
        }
        const auto loadedOff = json::parse(readFile(file), nullptr, false);
        CHECK(loadedOff.is_object() && !preferenceEnabled(loadedOff));

        // Other launcher settings survive next to the toggle key.
        json mixed = json::object();
        mixed["volume"] = 73;
        mixed["musicRepeat"] = 2;
        setPreference(mixed, true);
        const auto reloadedMixed = json::parse(mixed.dump(), nullptr, false);
        CHECK(reloadedMixed.is_object() && preferenceEnabled(reloadedMixed) &&
              reloadedMixed.value("volume", 0) == 73 && reloadedMixed.value("musicRepeat", 0) == 2);

        // Corrupted files: truncated JSON, wrong root type and binary junk.
        for (const auto& garbage : {std::string("{broken"), std::string("[]"),
                                    std::string("{\"checkUpdates\":\"true\"}"),
                                    std::string("\x00\xff\xfe", 3)}) {
            {
                std::ofstream out(file, std::ios::binary | std::ios::trunc);
                out << garbage;
            }
            const auto parsed = json::parse(readFile(file), nullptr, false);
            const json recovered = parsed.is_object() ? parsed : json::object();
            CHECK(!preferenceEnabled(recovered));
        }
        fs::remove_all(dir);
    }

    // Async state machine: transport error becomes a distinguishable 'error'
    // state without an exception escaping the worker.
    auto state = std::make_shared<UpdateState>();
    FetchFn slowError = [](const std::string&, std::string&, std::string& error, const std::atomic<bool>*) {
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        error = "timeout";
        return false;
    };
    startCheck(state, "1.0.0", slowError);
    bool done = false;
    for (int i = 0; i < 300 && !done; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        std::lock_guard<std::mutex> lock(state->mu);
        done = state->checked;
    }
    {
        std::lock_guard<std::mutex> lock(state->mu);
        CHECK(done && !state->running && state->error == "timeout" && state->version.empty() &&
              state->url.empty());
    }
    startCheck(state, "1.9.9", latestOk);
    done = false;
    for (int i = 0; i < 300 && !done; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        std::lock_guard<std::mutex> lock(state->mu);
        done = state->checked;
    }
    {
        std::lock_guard<std::mutex> lock(state->mu);
        CHECK(done && !state->running && state->error.empty() && state->version == "1.10.0" &&
              state->url == tagUrl && state->name == "Release 1.10");
    }
    cancelCheck(state);
    {
        std::lock_guard<std::mutex> lock(state->mu);
        CHECK(!state->running && !state->checked && state->version.empty() && state->error.empty());
    }

    // A fresh state is idle: nothing runs until startCheck is called, which is
    // the path the launcher follows when the toggle is OFF at startup.
    {
        auto idle = std::make_shared<UpdateState>();
        CHECK(!idle->running && !idle->checked && idle->generation == 0 && idle->version.empty());
    }

    // Timeout/network error path completes within a bounded time, never throws
    // and exposes the error text to the UI.
    {
        auto errorState = std::make_shared<UpdateState>();
        const auto begin = std::chrono::steady_clock::now();
        startCheck(errorState, "1.0.0", slowError);
        bool errored = false;
        for (int i = 0; i < 200 && !errored; ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
            std::lock_guard<std::mutex> lock(errorState->mu);
            errored = errorState->checked;
        }
        const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                                 std::chrono::steady_clock::now() - begin)
                                 .count();
        std::lock_guard<std::mutex> lock(errorState->mu);
        CHECK(errored && elapsed < 1000 && !errorState->running && errorState->error == "timeout" &&
              errorState->version.empty() && errorState->url.empty());
    }

    // A transport that throws is converted to the error state instead of
    // terminating or hanging the worker thread.
    {
        auto throwState = std::make_shared<UpdateState>();
        FetchFn throws = [](const std::string&, std::string&, std::string&,
                            const std::atomic<bool>*) -> bool {
            throw std::runtime_error("socket blew up");
        };
        startCheck(throwState, "1.0.0", throws);
        bool errored = false;
        for (int i = 0; i < 200 && !errored; ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
            std::lock_guard<std::mutex> lock(throwState->mu);
            errored = throwState->checked;
        }
        std::lock_guard<std::mutex> lock(throwState->mu);
        CHECK(errored && !throwState->running && throwState->error == "update check failed" &&
              throwState->version.empty());
    }

    // Disabling the option cancels an in-flight request without blocking the
    // caller; a late transport failure is discarded and leaves the state clear.
    {
        auto hangState = std::make_shared<UpdateState>();
        FetchFn hanging = [](const std::string&, std::string&, std::string& error,
                             const std::atomic<bool>*) {
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
            error = "timeout";
            return false;
        };
        startCheck(hangState, "1.0.0", hanging);
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        const auto before = std::chrono::steady_clock::now();
        cancelCheck(hangState);
        const auto cancelMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                                  std::chrono::steady_clock::now() - before)
                                  .count();
        CHECK(cancelMs < 50);
        {
            std::lock_guard<std::mutex> lock(hangState->mu);
            CHECK(!hangState->running && !hangState->checked && hangState->error.empty() &&
                  hangState->version.empty());
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(260));
        {
            std::lock_guard<std::mutex> lock(hangState->mu);
            CHECK(!hangState->running && !hangState->checked && hangState->error.empty() &&
                  hangState->version.empty());
        }
    }

    if (failures) {
        std::cerr << failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "update core tests passed\n";
    return 0;
}
