#pragma once
#include <filesystem>
#include <mutex>
#include <string>

// Shared between the headless installer (install.cpp) and the optional
// preparation window (launcher.cpp). The installer runs on a worker thread
// while the UI thread reads snapshots under the mutex.
struct InstallProgress {
    std::mutex mutex;
    float value = 0.0f;   // 0..1 overall progress
    int phase = 0;        // 1 BIN, 2 patch, 3 JP, 4 EN, 5 compile JP, 6 compile EN, 7 ready, 8 music
    std::string detail;   // sub-stage code inside a phase
    std::string logPath;  // compile.log path when a native build starts/fails

    void state(float v, int p, const char* d = "") {
        std::lock_guard<std::mutex> guard(mutex);
        if (v > value) value = v;
        if (p) phase = p;
        detail = d ? d : "";
    }
    void setLog(const std::string& path) {
        std::lock_guard<std::mutex> guard(mutex);
        logPath = path;
    }
    void snapshot(float& v, int& p, std::string& d, std::string& log) {
        std::lock_guard<std::mutex> guard(mutex);
        v = value;
        p = phase;
        d = detail;
        log = logPath;
    }
};

struct InstallRequest {
    std::filesystem::path data;
    std::filesystem::path game;
    std::filesystem::path patch;
    bool headless = false;
    bool explicitPatch = false;
    bool direct = false;
};

InstallRequest parseInstallArgs(int argc, char** argv, const std::filesystem::path& base);
bool runtimeReady(const std::filesystem::path& data);
std::filesystem::path chooseGameFile();
std::filesystem::path runInstall(InstallRequest& request, const std::filesystem::path& base,
                                 InstallProgress* progress);

// Defined in launcher.cpp (portable build). Runs runInstall on a worker thread
// while showing a responsive preparation window. Returns an empty path when the
// setup failed or the user cancelled the BIN selection; fatal errors are shown
// inside the window with the compile.log path.
std::filesystem::path launchPreparation(InstallRequest request,
                                        const std::filesystem::path& base,
                                        InstallProgress& progress);
