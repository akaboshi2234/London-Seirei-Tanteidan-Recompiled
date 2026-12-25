// Platform transport and worker thread for the launcher's update checker.
// See update_check.hpp for the pure semver/parsing/state logic.
#include "update_check.hpp"

#include <chrono>
#include <filesystem>
#include <thread>
#include <utility>

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#include <winhttp.h>
#elif defined(__ANDROID__)
#include <jni.h>
#include <SDL3/SDL_system.h>
#else
#include <curl/curl.h>
#include <dlfcn.h>
#endif

namespace london::update {

namespace {

#ifdef _WIN32
std::wstring widen(const std::string& text) {
    return std::wstring(text.begin(), text.end());
}

bool splitHttpsUrl(const std::string& url, std::string& host, std::string& path) {
    constexpr const char* scheme = "https://";
    constexpr std::size_t schemeLength = 8;
    if (url.compare(0, schemeLength, scheme) != 0) return false;
    const std::size_t slash = url.find('/', schemeLength);
    host = url.substr(schemeLength, slash == std::string::npos ? std::string::npos : slash - schemeLength);
    path = slash == std::string::npos ? "/" : url.substr(slash);
    if (host.empty() || host.find('@') != std::string::npos || host.find(':') != std::string::npos)
        return false;
    return true;
}

bool winHttpGet(const std::string& url, std::string& body, std::string& err,
                const std::string& userAgent, const std::atomic<bool>* cancel) {
    std::string host, path;
    if (!splitHttpsUrl(url, host, path)) {
        err = "invalid URL";
        return false;
    }
    const std::string agent = userAgent.empty() ? std::string(kDefaultUserAgent) : userAgent;
    const std::wstring hostW = widen(host);
    const std::wstring pathW = widen(path);
    const std::wstring agentW = widen(agent);

    HINTERNET session = WinHttpOpen(agentW.c_str(), WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                    nullptr, nullptr, 0);
    if (!session) {
        err = "WinHttpOpen";
        return false;
    }
    if (!WinHttpSetTimeouts(session, 3000, 3000, 5000, 5000)) {
        err = "WinHTTP timeout setup";
        WinHttpCloseHandle(session);
        return false;
    }
    HINTERNET conn = WinHttpConnect(session, hostW.c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0);
    HINTERNET req = conn ? WinHttpOpenRequest(conn, L"GET", pathW.c_str(), nullptr, nullptr, nullptr,
                                              WINHTTP_FLAG_SECURE)
                         : nullptr;
    const std::wstring headers =
        L"Accept: application/vnd.github+json\r\nUser-Agent: " + agentW + L"\r\n";
    auto closeAll = [&]() {
        if (req) WinHttpCloseHandle(req);
        if (conn) WinHttpCloseHandle(conn);
        WinHttpCloseHandle(session);
        req = nullptr;
        conn = nullptr;
        session = nullptr;
    };
    bool ok = conn && req &&
              WinHttpAddRequestHeaders(req, headers.c_str(), static_cast<DWORD>(-1), 0) &&
              WinHttpSendRequest(req, nullptr, 0, nullptr, 0, 0, 0) &&
              WinHttpReceiveResponse(req, nullptr);
    if (!ok) {
        err = "HTTP request failed";
        closeAll();
        return false;
    }
    DWORD status = 0, length = sizeof(status);
    if (!WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                             WINHTTP_HEADER_NAME_BY_INDEX, &status, &length,
                             WINHTTP_NO_HEADER_INDEX)) {
        err = "HTTP status";
        closeAll();
        return false;
    }
    if (status != 200) {
        err = "HTTP " + std::to_string(status);
        closeAll();
        return false;
    }
    body.clear();
    char buffer[16384];
    DWORD read = 0;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    for (;;) {
        if (cancel && cancel->load(std::memory_order_relaxed)) {
            err = "cancelled";
            closeAll();
            return false;
        }
        if (std::chrono::steady_clock::now() >= deadline) {
            err = "timeout";
            closeAll();
            return false;
        }
        if (!WinHttpReadData(req, buffer, sizeof(buffer), &read)) {
            if (GetLastError() != ERROR_HANDLE_EOF) {
                err = "HTTP read failed";
                closeAll();
                return false;
            }
            break;
        }
        if (!read) break;
        if (read > kMaxResponseBytes - body.size()) {
            err = "response too large";
            closeAll();
            return false;
        }
        body.append(buffer, read);
    }
    closeAll();
    return true;
}

#elif defined(__ANDROID__)

bool androidHttpGet(const std::string& url, std::string& body, std::string& err,
                    const std::string& userAgent, const std::atomic<bool>* cancel) {
    if (cancel && cancel->load(std::memory_order_relaxed)) {
        err = "cancelled";
        return false;
    }
    void* raw = SDL_GetAndroidJNIEnv();
    if (!raw) {
        err = "JNI env unavailable";
        return false;
    }
    JNIEnv* env = static_cast<JNIEnv*>(raw);
    JavaVM* vm = nullptr;
    if (env->GetJavaVM(&vm) != JNI_OK || !vm) {
        err = "JavaVM unavailable";
        return false;
    }
    bool attached = false;
    if (vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) != JNI_OK) {
        if (vm->AttachCurrentThread(&env, nullptr) != JNI_OK) {
            err = "AttachCurrentThread";
            return false;
        }
        attached = true;
    }
    const std::string agent = userAgent.empty() ? std::string(kDefaultUserAgent) : userAgent;
    bool ok = false;
    jclass cls = nullptr;
    jmethodID method = nullptr;
    jstring jurl = nullptr;
    jstring jagent = nullptr;
    jobject result = nullptr;
    do {
        cls = env->FindClass("org/londonrecompiled/game/UpdateCheck");
        if (!cls) {
            if (env->ExceptionCheck()) env->ExceptionClear();
            err = "UpdateCheck class";
            break;
        }
        method = env->GetStaticMethodID(cls, "get",
            "(Ljava/lang/String;Ljava/lang/String;)Ljava/lang/String;");
        if (!method) {
            if (env->ExceptionCheck()) env->ExceptionClear();
            err = "UpdateCheck.get";
            break;
        }
        jurl = env->NewStringUTF(url.c_str());
        jagent = env->NewStringUTF(agent.c_str());
        if (!jurl || !jagent) {
            err = "NewStringUTF";
            break;
        }
        result = env->CallStaticObjectMethod(cls, method, jurl, jagent);
        if (env->ExceptionCheck()) {
            env->ExceptionClear();
            err = "HTTP exception";
            break;
        }
        if (!result) {
            err = "empty response";
            break;
        }
        const jsize utfLength = env->GetStringUTFLength(static_cast<jstring>(result));
        if (utfLength < 0 || static_cast<std::size_t>(utfLength) > kMaxResponseBytes) {
            err = "response too large";
            break;
        }
        const char* text = env->GetStringUTFChars(static_cast<jstring>(result), nullptr);
        if (!text) {
            if (env->ExceptionCheck()) env->ExceptionClear();
            err = "GetStringUTFChars";
            break;
        }
        body.assign(text);
        env->ReleaseStringUTFChars(static_cast<jstring>(result), text);
        ok = true;
    } while (false);
    if (result) env->DeleteLocalRef(result);
    if (jagent) env->DeleteLocalRef(jagent);
    if (jurl) env->DeleteLocalRef(jurl);
    if (cls) env->DeleteLocalRef(cls);
    if (attached) vm->DetachCurrentThread();
    return ok;
}

#else

struct CurlWrite {
    std::string* out = nullptr;
    const std::atomic<bool>* cancel = nullptr;
    bool overflow = false;
};

std::size_t updateWrite(char* ptr, std::size_t size, std::size_t nmemb, void* userdata) {
    auto* ctx = static_cast<CurlWrite*>(userdata);
    if (!ctx || !ctx->out) return 0;
    if (ctx->cancel && ctx->cancel->load(std::memory_order_relaxed)) return 0;
    if (!size || !nmemb) return 0;
    if (nmemb > kMaxResponseBytes / size) {
        ctx->overflow = true;
        return 0;
    }
    const std::size_t n = size * nmemb;
    if (n > kMaxResponseBytes - ctx->out->size()) {
        ctx->overflow = true;
        return 0;
    }
    ctx->out->append(ptr, n);
    return n;
}

int updateProgress(void* data, curl_off_t, curl_off_t, curl_off_t, curl_off_t) {
    const auto* cancel = static_cast<const std::atomic<bool>*>(data);
    return (cancel && cancel->load(std::memory_order_relaxed)) ? 1 : 0;
}

bool linuxHttpGet(const std::string& url, std::string& body, std::string& err,
                  const std::string& userAgent, const std::atomic<bool>* cancel) {
    // dlopen/dlclose is serialized so one request can never unload libcurl
    // while another request in this process is still using it.
    static std::mutex curlMutex;
    std::lock_guard<std::mutex> guard(curlMutex);
    if (cancel && cancel->load(std::memory_order_relaxed)) {
        err = "cancelled";
        return false;
    }
    void* lib = dlopen("libcurl.so.4", RTLD_LAZY | RTLD_LOCAL);
    if (!lib) lib = dlopen("libcurl-gnutls.so.4", RTLD_LAZY | RTLD_LOCAL);
    if (!lib) {
        err = "libcurl not found";
        return false;
    }
    using init_fn = CURL* (*)();
    using setopt_fn = CURLcode (*)(CURL*, CURLoption, ...);
    using perform_fn = CURLcode (*)(CURL*);
    using cleanup_fn = void (*)(CURL*);
    using getinfo_fn = CURLcode (*)(CURL*, CURLINFO, long*);
    using strerror_fn = const char* (*)(CURLcode);
    using slist_append_fn = curl_slist* (*)(curl_slist*, const char*);
    using slist_free_fn = void (*)(curl_slist*);
    auto init = reinterpret_cast<init_fn>(dlsym(lib, "curl_easy_init"));
    auto setopt = reinterpret_cast<setopt_fn>(dlsym(lib, "curl_easy_setopt"));
    auto perform = reinterpret_cast<perform_fn>(dlsym(lib, "curl_easy_perform"));
    auto cleanup = reinterpret_cast<cleanup_fn>(dlsym(lib, "curl_easy_cleanup"));
    auto getinfo = reinterpret_cast<getinfo_fn>(dlsym(lib, "curl_easy_getinfo"));
    auto strerror = reinterpret_cast<strerror_fn>(dlsym(lib, "curl_easy_strerror"));
    auto appendHeader = reinterpret_cast<slist_append_fn>(dlsym(lib, "curl_slist_append"));
    auto freeHeaders = reinterpret_cast<slist_free_fn>(dlsym(lib, "curl_slist_free_all"));
    if (!init || !setopt || !perform || !cleanup || !getinfo || !strerror || !appendHeader ||
        !freeHeaders) {
        dlclose(lib);
        err = "libcurl symbols missing";
        return false;
    }
    CURL* curl = init();
    if (!curl) {
        dlclose(lib);
        err = "curl_easy_init failed";
        return false;
    }
    body.clear();
    CurlWrite ctx{&body, cancel, false};
    curl_slist* headers = appendHeader(nullptr, "Accept: application/vnd.github+json");
    if (!headers) {
        cleanup(curl);
        dlclose(lib);
        err = "curl header setup failed";
        return false;
    }
    const std::string agent = userAgent.empty() ? std::string(kDefaultUserAgent) : userAgent;
    bool setup = true;
    auto option = [&](CURLoption name, auto value) {
        if (setopt(curl, name, value) != CURLE_OK) setup = false;
    };
    option(CURLOPT_URL, url.c_str());
    option(CURLOPT_FOLLOWLOCATION, 0L);
    option(CURLOPT_CONNECTTIMEOUT, 3L);
    option(CURLOPT_TIMEOUT, 5L);
    option(CURLOPT_NOSIGNAL, 1L);
    option(CURLOPT_USERAGENT, agent.c_str());
    option(CURLOPT_HTTPHEADER, headers);
    option(CURLOPT_WRITEFUNCTION, updateWrite);
    option(CURLOPT_WRITEDATA, &ctx);
    option(CURLOPT_MAXFILESIZE_LARGE, static_cast<curl_off_t>(kMaxResponseBytes));
    if (cancel) {
        option(CURLOPT_XFERINFOFUNCTION, updateProgress);
        option(CURLOPT_XFERINFODATA, const_cast<std::atomic<bool>*>(cancel));
        option(CURLOPT_NOPROGRESS, 0L);
    }
    CURLcode result = setup ? perform(curl) : CURLE_FAILED_INIT;
    long status = 0;
    if (setup) getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
    if (result != CURLE_OK) {
        if (cancel && cancel->load(std::memory_order_relaxed))
            err = "cancelled";
        else if (ctx.overflow)
            err = "response too large";
        else if (!setup)
            err = "curl option setup failed";
        else
            err = strerror(result);  // copied before dlclose: string lives in libcurl
    }
    cleanup(curl);
    freeHeaders(headers);
    dlclose(lib);
    if (result != CURLE_OK) return false;
    if (status != 200) {
        err = "HTTP " + std::to_string(status);
        return false;
    }
    return true;
}

#endif

void runWorker(std::shared_ptr<UpdateState> state, std::string currentVersion, FetchFn customFetch) {
    for (;;) {
        unsigned generation = 0;
        {
            std::lock_guard<std::mutex> lock(state->mu);
            if (!state->running) {
                state->active = false;
                return;
            }
            generation = state->generation;
            state->cancel.store(false, std::memory_order_relaxed);
        }
        FetchFn transport = customFetch;
        if (!transport) {
            const std::string agent = userAgentFor(currentVersion);
            transport = [agent](const std::string& url, std::string& body, std::string& error,
                                const std::atomic<bool>* cancel) {
                return httpGet(url, body, error, agent, cancel);
            };
        }
        CheckOutcome outcome;
        try {
            outcome = evaluateCheck(currentVersion, transport, &state->cancel);
        } catch (...) {
            outcome = {};
            outcome.status = CheckOutcome::Status::Error;
            outcome.error = "update check failed";
        }
        bool restart = false;
        {
            std::lock_guard<std::mutex> lock(state->mu);
            if (generation == state->generation && state->running) {
                if (outcome.status == CheckOutcome::Status::Error) {
                    state->error = outcome.error.empty() ? "update check failed" : outcome.error;
                } else if (outcome.status == CheckOutcome::Status::UpToDate) {
                    state->error.clear();
                    state->version.clear();
                    state->url.clear();
                    state->name.clear();
                    state->assetUrl.clear();
                    state->assetName.clear();
                    state->assetSize = 0;
                } else {
                    state->error.clear();
                    state->version = outcome.version;
                    state->url = outcome.url;
                    state->name = outcome.name;
                    state->assetUrl = outcome.assetUrl;
                    state->assetName = outcome.assetName;
                    state->assetSize = outcome.assetSize;
                }
                if (!state->restart) {
                    state->running = false;
                    state->checked = true;
                    state->active = false;
                }
            }
            if (state->restart && state->running) {
                state->restart = false;
                restart = true;
            } else if (!state->running) {
                state->active = false;
                state->restart = false;
                return;
            } else if (!restart) {
                // Stale generation without a pending restart: never leave a
                // worker marked active with no way to clear it.
                state->active = false;
                return;
            }
        }
        if (!restart) return;
    }
}

}  // namespace

bool httpGet(const std::string& url, std::string& body, std::string& error,
             const std::string& userAgent, const std::atomic<bool>* cancel) {
    body.clear();
    error.clear();
    if (url.rfind("https://", 0) != 0) {
        error = "invalid URL";
        return false;
    }
#ifdef _WIN32
    return winHttpGet(url, body, error, userAgent, cancel);
#elif defined(__ANDROID__)
    return androidHttpGet(url, body, error, userAgent, cancel);
#else
    return linuxHttpGet(url, body, error, userAgent, cancel);
#endif
}

#if defined(__ANDROID__)
void androidStartImport() {
    void* raw = SDL_GetAndroidJNIEnv();
    if (!raw) return;
    JNIEnv* env = static_cast<JNIEnv*>(raw);
    jclass cls = env->FindClass("org/londonrecompiled/game/GameActivity");
    if (!cls) {
        if (env->ExceptionCheck()) env->ExceptionClear();
        return;
    }
    jmethodID method = env->GetStaticMethodID(cls, "startImport", "()V");
    if (method) env->CallStaticVoidMethod(cls, method);
    if (env->ExceptionCheck()) env->ExceptionClear();
    env->DeleteLocalRef(cls);
}

// Music export on Android: the SAF tree picker, the result poll, copying the
// exported WAVs into the chosen tree and opening that folder in the file manager.
void androidChooseMusicFolder() {
    void* raw = SDL_GetAndroidJNIEnv();
    if (!raw) return;
    JNIEnv* env = static_cast<JNIEnv*>(raw);
    jclass cls = env->FindClass("org/londonrecompiled/game/GameActivity");
    if (!cls) {
        if (env->ExceptionCheck()) env->ExceptionClear();
        return;
    }
    jmethodID method = env->GetStaticMethodID(cls, "chooseMusicFolder", "()V");
    if (method) env->CallStaticVoidMethod(cls, method);
    if (env->ExceptionCheck()) env->ExceptionClear();
    env->DeleteLocalRef(cls);
}

std::string androidTakeMusicFolder() {
    void* raw = SDL_GetAndroidJNIEnv();
    if (!raw) return {};
    JNIEnv* env = static_cast<JNIEnv*>(raw);
    jclass cls = env->FindClass("org/londonrecompiled/game/GameActivity");
    if (!cls) {
        if (env->ExceptionCheck()) env->ExceptionClear();
        return {};
    }
    std::string out;
    jmethodID method = env->GetStaticMethodID(cls, "takeMusicFolder", "()Ljava/lang/String;");
    if (method) {
        jstring value = static_cast<jstring>(env->CallStaticObjectMethod(cls, method));
        if (value) {
            const char* chars = env->GetStringUTFChars(value, nullptr);
            if (chars) { out = chars; env->ReleaseStringUTFChars(value, chars); }
            env->DeleteLocalRef(value);
        }
    }
    if (env->ExceptionCheck()) env->ExceptionClear();
    env->DeleteLocalRef(cls);
    return out;
}

void androidCopyMusic(const std::string& uri, const std::string& srcDir) {
    void* raw = SDL_GetAndroidJNIEnv();
    if (!raw) return;
    JNIEnv* env = static_cast<JNIEnv*>(raw);
    jclass cls = env->FindClass("org/londonrecompiled/game/GameActivity");
    if (!cls) {
        if (env->ExceptionCheck()) env->ExceptionClear();
        return;
    }
    jmethodID method = env->GetStaticMethodID(cls, "copyMusicFiles", "(Ljava/lang/String;Ljava/lang/String;)V");
    if (method) {
        jstring jUri = env->NewStringUTF(uri.c_str());
        jstring jDir = env->NewStringUTF(srcDir.c_str());
        env->CallStaticVoidMethod(cls, method, jUri, jDir);
        env->DeleteLocalRef(jUri);
        env->DeleteLocalRef(jDir);
    }
    if (env->ExceptionCheck()) env->ExceptionClear();
    env->DeleteLocalRef(cls);
}

void androidOpenMusicFolder(const std::string& uri) {
    void* raw = SDL_GetAndroidJNIEnv();
    if (!raw) return;
    JNIEnv* env = static_cast<JNIEnv*>(raw);
    jclass cls = env->FindClass("org/londonrecompiled/game/GameActivity");
    if (!cls) {
        if (env->ExceptionCheck()) env->ExceptionClear();
        return;
    }
    jmethodID method = env->GetStaticMethodID(cls, "openMusicFolder", "(Ljava/lang/String;)V");
    if (method) {
        jstring jUri = env->NewStringUTF(uri.c_str());
        env->CallStaticVoidMethod(cls, method, jUri);
        env->DeleteLocalRef(jUri);
    }
    if (env->ExceptionCheck()) env->ExceptionClear();
    env->DeleteLocalRef(cls);
}
#endif

void startCheck(const std::shared_ptr<UpdateState>& state, const std::string& currentVersion,
                FetchFn fetch) {
    if (!state) return;
    {
        std::lock_guard<std::mutex> lock(state->mu);
        if (state->running) return;
        ++state->generation;
        state->running = true;
        state->checked = false;
        state->error.clear();
        state->version.clear();
        state->url.clear();
        state->name.clear();
        state->assetUrl.clear();
        state->assetName.clear();
        state->assetSize = 0;
        state->downloading = false;
        state->downloaded = false;
        state->progress = 0;
        state->path.clear();
        state->downloadError.clear();
        state->restart = false;
        if (state->active) {
            // A cancelled request is still unwinding: stop it and start the
            // fresh request as soon as it exits, so two requests never overlap.
            state->restart = true;
            state->cancel.store(true, std::memory_order_relaxed);
            return;
        }
        state->active = true;
        state->cancel.store(false, std::memory_order_relaxed);
    }
    try {
        std::thread(runWorker, state, currentVersion, std::move(fetch)).detach();
    } catch (...) {
        std::lock_guard<std::mutex> lock(state->mu);
        state->active = false;
        state->running = false;
        state->checked = true;
        state->error = "failed to start update check";
    }
}

void cancelCheck(const std::shared_ptr<UpdateState>& state) {
    if (!state) return;
    std::lock_guard<std::mutex> lock(state->mu);
    ++state->generation;
    state->running = false;
    state->checked = false;
    state->restart = false;
    state->error.clear();
    state->version.clear();
    state->url.clear();
    state->name.clear();
    state->assetUrl.clear();
    state->assetName.clear();
    state->assetSize = 0;
    state->downloading = false;
    state->downloaded = false;
    state->progress = 0;
    state->path.clear();
    state->downloadError.clear();
    state->cancel.store(true, std::memory_order_relaxed);
}

}  // namespace london::update
