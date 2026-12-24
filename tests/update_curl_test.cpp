// Deterministic transport tests for the update checker.
//
// Runs the real update_check.cpp transport code (dlopen of libcurl.so.4) with
// tests/update_curl_mock.cpp loaded as libcurl.so.4 through LD_LIBRARY_PATH.
// No network access happens.  Each scenario writes a plan for the mock and
// checks the resulting state, error text, call count and bounded timing.
#include "../src/launcher/update_check.hpp"
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <thread>
#include <vector>

using namespace london::update;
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

static void writeFile(const fs::path& path, const std::string& text) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << text;
}

static FetchFn transport() {
    return [](const std::string& url, std::string& body, std::string& error,
              const std::atomic<bool>* cancel) {
        return httpGet(url, body, error, userAgentFor("0.6.0"), cancel);
    };
}

int main(int argc, char** argv) {
    const fs::path fixtures = argc > 1 ? fs::path(argv[1]) : fs::path("tests/fixtures/update");
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const fs::path tmp = fs::temp_directory_path() / ("london-update-curl-" + std::to_string(stamp));
    fs::create_directories(tmp);
    const fs::path planFile = tmp / "plan.txt";
    const fs::path countFile = tmp / "count.txt";
    const fs::path loadedFile = tmp / "loaded.txt";
    setenv("UPDATE_MOCK_PLAN", planFile.c_str(), 1);
    setenv("UPDATE_MOCK_COUNT", countFile.c_str(), 1);
    setenv("UPDATE_MOCK_LOADED", loadedFile.c_str(), 1);

    int scenarioCount = 0;
    auto scenario = [&](const std::string& name, const std::vector<std::string>& plan) {
        ++scenarioCount;
        (void)name;
        std::string text;
        for (const auto& line : plan) text += line + "\n";
        writeFile(planFile, text);
        writeFile(countFile, "");
        writeFile(loadedFile, "");
    };
    auto callLines = [&]() {
        std::vector<std::string> lines;
        std::ifstream in(countFile);
        std::string line;
        while (std::getline(in, line))
            if (!line.empty()) lines.push_back(line);
        return lines;
    };

    // 1. Dropped connection: transport fails with the DSO's error string.
    scenario("connect error", {"error"});
    {
        std::string body, error;
        const bool ok = httpGet(kLatestUrl, body, error, userAgentFor("0.6.0"));
        CHECK(!ok && error == "mock network failure" && body.empty());
        auto outcome = evaluateCheck("0.6.0", transport());
        CHECK(outcome.status == CheckOutcome::Status::Error &&
              outcome.error == "mock network failure" && outcome.version.empty());
        // One direct request plus the evaluateCheck request.
        CHECK(callLines().size() == 2);
        CHECK(fs::exists(loadedFile) && readFile(loadedFile).find("loaded") == 0);
        std::cout << "PASS connect error -> Status::Error (" << outcome.error << ")\n";
    }

    // 2. Timeout reported by the transport; no exception, bounded time.
    scenario("timeout", {"timeout"});
    {
        const auto begin = std::chrono::steady_clock::now();
        auto outcome = evaluateCheck("0.6.0", transport());
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                            std::chrono::steady_clock::now() - begin)
                            .count();
        CHECK(outcome.status == CheckOutcome::Status::Error &&
              outcome.error.find("timed out") != std::string::npos);
        CHECK(ms < 500);
        CHECK(callLines().size() == 1);
        std::cout << "PASS timeout -> Status::Error in " << ms << " ms\n";
    }

    // 3. Slow network that times out: still bounded and non-throwing.
    scenario("slow timeout", {"hang 80"});
    {
        const auto begin = std::chrono::steady_clock::now();
        auto outcome = evaluateCheck("0.6.0", transport());
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                            std::chrono::steady_clock::now() - begin)
                            .count();
        CHECK(outcome.status == CheckOutcome::Status::Error && ms >= 70 && ms < 1000);
        CHECK(callLines().size() == 1);
        std::cout << "PASS slow timeout -> Status::Error in " << ms << " ms\n";
    }

    // 4/5. HTTP 404 and 403: status error is propagated, no fallback request.
    for (const char* code : {"404", "403"}) {
        const std::string fixture = std::string(code) == "404" ? "http_404.json" : "http_403.json";
        scenario(std::string("HTTP ") + code,
                 {"status " + std::string(code) + " " + (fixtures / fixture).string()});
        std::string body, error;
        const bool ok = httpGet(kLatestUrl, body, error, userAgentFor("0.6.0"));
        CHECK(!ok && error == std::string("HTTP ") + code);
        auto outcome = evaluateCheck("0.6.0", transport());
        CHECK(outcome.status == CheckOutcome::Status::Error &&
              outcome.error == std::string("HTTP ") + code && outcome.version.empty());
        // One direct httpGet plus the evaluateCheck request; no list fallback.
        CHECK(callLines().size() == 2);
        std::cout << "PASS HTTP " << code << " -> Status::Error (HTTP " << code << ")\n";
    }

    // 6. Newer release served with HTTP 200.
    scenario("newer release", {"ok " + (fixtures / "release_newer.json").string()});
    {
        auto outcome = evaluateCheck("0.6.0", transport());
        CHECK(outcome.status == CheckOutcome::Status::Available && outcome.version == "1.10.0" &&
              outcome.name == "London 1.10" &&
              outcome.url ==
                  "https://github.com/akaboshi2234/London-Seirei-Tanteidan-Recompiled/releases/tag/v1.10.0");
        CHECK(callLines().size() == 1);
        std::cout << "PASS newer release -> Status::Available " << outcome.version << '\n';
    }

    // 7. Equal version -> UpToDate with a single request.
    scenario("equal release", {"ok " + (fixtures / "release_equal.json").string()});
    {
        auto outcome = evaluateCheck("0.6.0", transport());
        CHECK(outcome.status == CheckOutcome::Status::UpToDate && outcome.version.empty());
        CHECK(callLines().size() == 1);
        std::cout << "PASS equal release -> Status::UpToDate\n";
    }

    // 8. Latest tag is not a launcher version -> fallback list picks 0.7.0.
    scenario("fallback list",
             {"ok " + (fixtures / "release_latest_nonversion.json").string(),
              "ok " + (fixtures / "releases_list.json").string()});
    {
        auto outcome = evaluateCheck("0.6.0", transport());
        CHECK(outcome.status == CheckOutcome::Status::Available && outcome.version == "0.7.0" &&
              outcome.url ==
                  std::string(kTagUrlPrefix) + "v0.7.0");
        CHECK(callLines().size() == 2);
        std::cout << "PASS non-version latest -> list fallback -> " << outcome.version << '\n';
    }

    // 9. Truncated JSON on both endpoints -> Error, no crash or hang.
    scenario("truncated JSON",
             {"ok " + (fixtures / "release_truncated.json").string(),
              "ok " + (fixtures / "releases_empty.json").string()});
    {
        auto outcome = evaluateCheck("0.6.0", transport());
        CHECK(outcome.status == CheckOutcome::Status::Error &&
              outcome.error == "unexpected release");
        CHECK(callLines().size() == 2);
        std::cout << "PASS truncated JSON -> Status::Error (unexpected release)\n";
    }

    // 10. Async state machine over the mock transport: cancellation is prompt
    // and a late mock timeout never leaks into the visible state.
    scenario("async cancel", {"hang 250"});
    {
        auto state = std::make_shared<UpdateState>();
        startCheck(state, "0.6.0", transport());
        std::this_thread::sleep_for(std::chrono::milliseconds(30));
        const auto begin = std::chrono::steady_clock::now();
        cancelCheck(state);
        const auto cancelMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                                  std::chrono::steady_clock::now() - begin)
                                  .count();
        CHECK(cancelMs < 50);
        {
            std::lock_guard<std::mutex> lock(state->mu);
            CHECK(!state->running && !state->checked && state->error.empty() &&
                  state->version.empty());
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(320));
        {
            std::lock_guard<std::mutex> lock(state->mu);
            CHECK(!state->running && !state->checked && state->error.empty() &&
                  state->version.empty());
        }
        std::cout << "PASS async cancel during mock hang (" << cancelMs << " ms, state clear)\n";
    }

    // 11. Async success over the mock transport sets the update state.
    scenario("async success", {"ok " + (fixtures / "release_newer.json").string()});
    {
        auto state = std::make_shared<UpdateState>();
        startCheck(state, "0.6.0", transport());
        bool done = false;
        for (int i = 0; i < 200 && !done; ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
            std::lock_guard<std::mutex> lock(state->mu);
            done = state->checked;
        }
        std::lock_guard<std::mutex> lock(state->mu);
        CHECK(done && !state->running && state->error.empty() && state->version == "1.10.0" &&
              state->url == std::string(kTagUrlPrefix) + "v1.10.0");
        CHECK(callLines().size() == 1);
        std::cout << "PASS async success -> state version " << state->version << '\n';
    }

    fs::remove_all(tmp);
    if (failures) {
        std::cerr << failures << " transport check(s) failed\n";
        return 1;
    }
    std::cout << "update transport mock tests passed (" << scenarioCount << " scenarios)\n";
    return 0;
}
