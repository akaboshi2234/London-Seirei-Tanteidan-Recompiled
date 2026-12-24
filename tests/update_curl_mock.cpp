// Deterministic offline libcurl stand-in for update checker tests.
//
// Compiled as a shared object named libcurl.so.4 and loaded through
// LD_LIBRARY_PATH, so update_check.cpp's dlopen("libcurl.so.4") resolves here
// and no socket is ever opened.  Behaviour is driven by environment variables:
//   UPDATE_MOCK_PLAN   file with one plan line per request (newline separated):
//                        ok <path>             -> HTTP 200 with body from <path>
//                        status <code> <path>  -> HTTP <code> with body from <path>
//                        error                 -> CURLE_COULDNT_CONNECT
//                        timeout               -> CURLE_OPERATION_TIMEDOUT
//                        hang <ms>             -> sleep then CURLE_OPERATION_TIMEDOUT
//                      the last line is reused once the plan is exhausted;
//                      without a plan the mock fails like a dropped connection.
//   UPDATE_MOCK_COUNT  file to append one "<index> <status> <url>" line per
//                      curl_easy_perform call.
//   UPDATE_MOCK_LOADED optional file to append "loaded" when the DSO loads.
#include <curl/curl.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace {

struct MockCurl {
    curl_write_callback write = nullptr;
    void* writeData = nullptr;
    std::string url;
    long status = 0;
};

std::mutex gMutex;
MockCurl gHandle;
int gCalls = 0;

std::string envValue(const char* name) {
    const char* value = std::getenv(name);
    return value ? std::string(value) : std::string();
}

void appendLine(const std::string& path, const std::string& line) {
    if (path.empty()) return;
    std::ofstream out(path, std::ios::binary | std::ios::app);
    out << line << '\n';
}

std::vector<std::string> readPlan() {
    std::vector<std::string> lines;
    const std::string path = envValue("UPDATE_MOCK_PLAN");
    if (path.empty()) return lines;
    std::ifstream in(path);
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (!line.empty()) lines.push_back(line);
    }
    return lines;
}

std::string readBodyFile(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

}  // namespace

extern "C" {

__attribute__((constructor)) void londonMockLoaded() {
    appendLine(envValue("UPDATE_MOCK_LOADED"), "loaded");
}

CURL* curl_easy_init() {
    std::lock_guard<std::mutex> lock(gMutex);
    gHandle = MockCurl{};
    return reinterpret_cast<CURL*>(&gHandle);
}

CURLcode curl_easy_setopt(CURL* handle, CURLoption option, ...) {
    if (handle != reinterpret_cast<CURL*>(&gHandle)) return CURLE_FAILED_INIT;
    std::lock_guard<std::mutex> lock(gMutex);
    va_list args;
    va_start(args, option);
    switch (option) {
        case CURLOPT_WRITEFUNCTION:
            gHandle.write = va_arg(args, curl_write_callback);
            break;
        case CURLOPT_WRITEDATA:
            gHandle.writeData = va_arg(args, void*);
            break;
        case CURLOPT_URL: {
            const char* url = va_arg(args, const char*);
            gHandle.url = url ? url : "";
            break;
        }
        default:
            break;
    }
    va_end(args);
    return CURLE_OK;
}

CURLcode curl_easy_perform(CURL* handle) {
    if (handle != reinterpret_cast<CURL*>(&gHandle)) return CURLE_FAILED_INIT;
    int callIndex = 1;
    std::string url;
    curl_write_callback write = nullptr;
    void* writeData = nullptr;
    {
        std::lock_guard<std::mutex> lock(gMutex);
        url = gHandle.url;
        write = gHandle.write;
        writeData = gHandle.writeData;
        // The transport dlopens and dlcloses libcurl per request, so the
        // static counter resets; the count file is the durable call log.
        const std::string countPath = envValue("UPDATE_MOCK_COUNT");
        if (!countPath.empty()) {
            std::ifstream in(countPath);
            std::string line;
            int lines = 0;
            while (std::getline(in, line))
                if (!line.empty()) ++lines;
            callIndex = lines + 1;
        }
        ++gCalls;
    }
    const auto plan = readPlan();
    std::string step = "error";
    if (!plan.empty()) {
        const std::size_t index = static_cast<std::size_t>(std::max(0, callIndex - 1));
        step = plan[index < plan.size() ? index : plan.size() - 1];
    }
    std::string mode = step;
    std::string arg;
    const auto space = step.find(' ');
    if (space != std::string::npos) {
        mode = step.substr(0, space);
        arg = step.substr(space + 1);
    }
    long status = 0;
    CURLcode result = CURLE_OK;
    if (mode == "ok" || mode == "status") {
        if (mode == "status") {
            const auto next = arg.find(' ');
            const std::string code = next == std::string::npos ? arg : arg.substr(0, next);
            status = std::strtol(code.c_str(), nullptr, 10);
            arg = next == std::string::npos ? std::string() : arg.substr(next + 1);
        } else {
            status = 200;
        }
        if (!arg.empty()) {
            const std::string body = readBodyFile(arg);
            if (write && !body.empty()) {
                const std::size_t written =
                    write(const_cast<char*>(body.data()), 1, body.size(), writeData);
                if (written != body.size()) result = CURLE_WRITE_ERROR;
            }
        }
    } else if (mode == "timeout") {
        result = CURLE_OPERATION_TIMEDOUT;
    } else if (mode == "hang") {
        const long ms = std::strtol(arg.c_str(), nullptr, 10);
        std::this_thread::sleep_for(std::chrono::milliseconds(ms > 0 ? ms : 0));
        result = CURLE_OPERATION_TIMEDOUT;
    } else {
        result = CURLE_COULDNT_CONNECT;
    }
    {
        std::lock_guard<std::mutex> lock(gMutex);
        gHandle.status = status;
    }
    appendLine(envValue("UPDATE_MOCK_COUNT"),
               std::to_string(callIndex) + " " + std::to_string(status) + " " + url);
    return result;
}

CURLcode curl_easy_getinfo(CURL* handle, CURLINFO info, ...) {
    if (handle != reinterpret_cast<CURL*>(&gHandle)) return CURLE_BAD_FUNCTION_ARGUMENT;
    std::lock_guard<std::mutex> lock(gMutex);
    va_list args;
    va_start(args, info);
    if (info == CURLINFO_RESPONSE_CODE) {
        long* out = va_arg(args, long*);
        if (out) *out = gHandle.status;
    }
    va_end(args);
    return CURLE_OK;
}

void curl_easy_cleanup(CURL*) {}

const char* curl_easy_strerror(CURLcode code) {
    switch (code) {
        case CURLE_OPERATION_TIMEDOUT:
            return "Operation timed out after mock timeout";
        case CURLE_COULDNT_CONNECT:
            return "mock network failure";
        case CURLE_WRITE_ERROR:
            return "mock write error";
        default:
            return "mock transport error";
    }
}

curl_slist* curl_slist_append(curl_slist*, const char*) {
    return reinterpret_cast<curl_slist*>(1);
}

void curl_slist_free_all(curl_slist*) {}

}  // extern "C"
