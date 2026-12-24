#include <SDL3/SDL.h>
#include "imgui.h"
#include "imgui_internal.h"
#include "imgui_impl_sdl3.h"
#include "imgui_impl_sdlrenderer3.h"
#include "json.hpp"
#include "audio_output.hpp"
#include <array>
#include <vector>
#include <algorithm>
#include <cctype>
#include <fstream>
#include <filesystem>
#include <iostream>
#include <map>
#include <string>
#include <mutex>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <thread>
#include <atomic>
#include <chrono>
#include <random>
#include <cfloat>
#include <set>
#include <utility>
#include "fps60.hpp"
#ifdef LONDON_PORTABLE
#include "../../install.h"
#endif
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

#ifdef __ANDROID__
#include <jni.h>
#include <SDL3/SDL_system.h>
#endif

namespace fs=std::filesystem;
using json=nlohmann::json;
using namespace ImGui;
using Host=int(*)(const char*,const char*,int,void*,void*,char*);
using Str=std::string;
// Aggregate pt-BR game-text coverage shipped inside the translation package
// (translations/pt-BR/coverage.json). Only counts are stored; percentages are
// recomputed from them so the launcher never shows a stale or invented value.
struct PtCoverageGroup{int ids=0,translated=0,conflicts=0,percent=0;};
struct PtCoverage{
    bool valid=false;
    int textIds=0,textTranslated=0,textConflicts=0,percent=0,scenes=0;
    PtCoverageGroup dialogues,menus,items;
};
static int coveragePercent(int translated,int ids){
    if(ids<=0) return 0;
    return int(std::floor(100.0*double(translated)/double(ids)+0.5));
}
static bool coverageCount(const json& j,const char* key,int& out){
    if(!j.is_object() || !j.contains(key)) return false;
    const auto& v=j.at(key);
    if(!v.is_number_integer()) return false;
    long long n=v.get<long long>();
    if(n<0 || n>1000000000) return false;
    out=int(n);
    return true;
}
static PtCoverage parsePtCoverage(const json& doc){
    PtCoverage c;
    if(!doc.is_object() || doc.value("schema",Str{})!="london-ptbr-coverage-v1") return c;
    if(!doc.contains("groups") || !doc["groups"].is_object()) return c;
    const auto& g=doc["groups"];
    auto readGroup=[&](const char* key,PtCoverageGroup& out){
        if(!g.contains(key) || !g[key].is_object()) return false;
        const auto& item=g[key];
        if(!coverageCount(item,"ids",out.ids) || !coverageCount(item,"translated_ids",out.translated)) return false;
        if(item.contains("conflict_ids") && !coverageCount(item,"conflict_ids",out.conflicts)) return false;
        if(out.translated>out.ids || out.conflicts>out.ids) return false;
        out.percent=coveragePercent(out.translated,out.ids);
        return true;
    };
    if(!readGroup("dialogos",c.dialogues) || !readGroup("menus-ui",c.menus) ||
       !readGroup("itens-habilidades",c.items)) return c;
    if(!g.contains("imagens-cenas") || !g["imagens-cenas"].is_object() ||
       !coverageCount(g["imagens-cenas"],"ids",c.scenes)) return c;
    if(!doc.contains("overall_text") || !doc["overall_text"].is_object()) return c;
    const auto& o=doc["overall_text"];
    if(!coverageCount(o,"ids",c.textIds) || !coverageCount(o,"translated_ids",c.textTranslated)) return c;
    if(o.contains("conflict_ids") && !coverageCount(o,"conflict_ids",c.textConflicts)) return c;
    if(c.textTranslated>c.textIds) return c;
    if(c.textIds!=c.dialogues.ids+c.menus.ids+c.items.ids) return c;
    if(c.textTranslated!=c.dialogues.translated+c.menus.translated+c.items.translated) return c;
    c.percent=coveragePercent(c.textTranslated,c.textIds);
    c.valid=c.textIds>0;
    return c;
}
static PtCoverage loadPtCoverage(const fs::path& file){
    std::error_code ec;
    if(!fs::is_regular_file(file,ec)) return {};
    try{
        std::ifstream in(file);
        if(!in) return {};
        auto doc=json::parse(in,nullptr,false);
        return parsePtCoverage(doc);
    }catch(...){return {};}
}
static std::mutex lockPath;
static Str picked;
static void SDLCALL selected(void*,const char* const* files,int){
    std::lock_guard guard(lockPath);
    if(files && *files) picked=*files;
}
// Card import/export dialogs share a callback but remember which card and
// direction the player picked before opening the native dialog.
static int cardPickAction=0, cardPickSlot=0;
static Str cardPicked, cardPickName;
static void SDLCALL cardSelected(void*,const char* const* files,int){
    std::lock_guard guard(lockPath);
    if(files && *files) cardPicked=*files;
}
// Folder picker for the music page "Baixar"/"Baixar todas" actions. The
// callback can arrive on another thread, so the chosen folder is handed over
// under lockPath and consumed at the start of the next music page frame.
static Str musicFolderPicked;
static int musicFolderPickTrack=-1;
static void SDLCALL musicFolderSelected(void*,const char* const* files,int){
    std::lock_guard guard(lockPath);
    if(files && *files) musicFolderPicked=*files;
}

static const char* APP_VERSION = "0.6.0";

static size_t updateWriteCb(char* ptr,size_t size,size_t nmemb,void* userdata){
    const size_t n=size*nmemb;
    auto* out=static_cast<std::string*>(userdata);
    if(out->size()+n>1024*1024)return 0;
    out->append(ptr,n);
    return n;
}

#ifdef __ANDROID__
static bool androidHttpGet(const std::string& url,std::string& body,std::string& err){
    void* raw=SDL_GetAndroidJNIEnv();
    if(!raw){err="JNI env unavailable";return false;}
    JNIEnv* env=reinterpret_cast<JNIEnv*>(raw);
    JavaVM* vm=nullptr;
    if(env->GetJavaVM(&vm)!=JNI_OK){err="JavaVM unavailable";return false;}
    bool attached=false;
    if(vm->GetEnv(reinterpret_cast<void**>(&env),JNI_VERSION_1_6)!=JNI_OK){
        if(vm->AttachCurrentThread(&env,nullptr)!=JNI_OK){err="AttachCurrentThread";return false;}
        attached=true;
    }
    bool ok=false;
    jclass cls=nullptr;
    jmethodID mid=nullptr;
    jstring jurl=nullptr;
    jobject result=nullptr;
    do {
        cls=env->FindClass("org/londonrecompiled/game/UpdateCheck");
        if(!cls){err="UpdateCheck class";break;}
        mid=env->GetStaticMethodID(cls,"get","(Ljava/lang/String;)Ljava/lang/String;");
        if(!mid){err="UpdateCheck.get";break;}
        jurl=env->NewStringUTF(url.c_str());
        if(!jurl){err="NewStringUTF";break;}
        result=env->CallStaticObjectMethod(cls,mid,jurl);
        if(env->ExceptionCheck()){env->ExceptionDescribe();env->ExceptionClear();err="HTTP exception";break;}
        if(!result){err="empty response";break;}
        const char* text=env->GetStringUTFChars(reinterpret_cast<jstring>(result),nullptr);
        if(!text){err="GetStringUTFChars";break;}
        body=text;
        env->ReleaseStringUTFChars(reinterpret_cast<jstring>(result),text);
        ok=true;
    } while(false);
    if(result)env->DeleteLocalRef(result);
    if(jurl)env->DeleteLocalRef(jurl);
    if(cls)env->DeleteLocalRef(cls);
    if(attached)vm->DetachCurrentThread();
    return ok;
}
#endif

static bool updateHttpGet(const std::string& url,std::string& body,std::string& err) {
#ifdef _WIN32
    HINTERNET session=WinHttpOpen(L"LondonRecompiled/0.6.0",WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
        nullptr,nullptr,0);
    if(!session){err="WinHttpOpen";return false;}
    HINTERNET conn=WinHttpConnect(session,L"api.github.com",443,0);
    HINTERNET req=conn?WinHttpOpenRequest(conn,L"GET",
        L"/repos/akaboshi2234/London-Seirei-Tanteidan-Recompiled/releases/latest",
        nullptr,nullptr,nullptr,WINHTTP_FLAG_SECURE):nullptr;
    const wchar_t headers[]=L"Accept: application/vnd.github+json\r\nUser-Agent: LondonRecompiled/0.6.0\r\n";
    bool ok=conn&&req&&
        WinHttpAddRequestHeaders(req,headers,sizeof(headers)-sizeof(wchar_t),0)&&
        WinHttpSendRequest(req,nullptr,0,nullptr,0,0,0)&&WinHttpReceiveResponse(req,nullptr);
    if(!ok){err="HTTP request failed";if(req)WinHttpCloseHandle(req);if(conn)WinHttpCloseHandle(conn);WinHttpCloseHandle(session);return false;}
    DWORD status=0,len=sizeof(status);
    if(!WinHttpQueryHeaders(req,WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,
            nullptr,&status,&len,nullptr)||status!=200){
        err="HTTP "+std::to_string(status);WinHttpCloseHandle(req);WinHttpCloseHandle(conn);WinHttpCloseHandle(session);return false;
    }
    body.clear();
    char buf[16384];DWORD n=0;
    for(;;){
        if(!WinHttpReadData(req,buf,sizeof buf,&n)){
            if(GetLastError()!=ERROR_HANDLE_EOF){err="HTTP read failed";WinHttpCloseHandle(req);WinHttpCloseHandle(conn);WinHttpCloseHandle(session);return false;}
            break;
        }
        if(!n)break;
        body.append(buf,n);
        if(body.size()>1024*1024)break;
    }
    WinHttpCloseHandle(req);WinHttpCloseHandle(conn);WinHttpCloseHandle(session);
    return true;
#elif defined(__ANDROID__)
    return androidHttpGet(url,body,err);
#else
    void* lib=dlopen("libcurl.so.4",RTLD_LAZY|RTLD_LOCAL);
    if(!lib)lib=dlopen("libcurl-gnutls.so.4",RTLD_LAZY|RTLD_LOCAL);
    if(!lib){err="libcurl not found";return false;}
    using init_fn=CURL*(*)();
    using setopt_fn=CURLcode(*)(CURL*,CURLoption,...);
    using perform_fn=CURLcode(*)(CURL*);
    using cleanup_fn=void(*)(CURL*);
    using getinfo_fn=CURLcode(*)(CURL*,CURLINFO,long*);
    using strerror_fn=const char*(*)(CURLcode);
    auto init=(init_fn)dlsym(lib,"curl_easy_init");
    auto setopt=(setopt_fn)dlsym(lib,"curl_easy_setopt");
    auto perform=(perform_fn)dlsym(lib,"curl_easy_perform");
    auto cleanup=(cleanup_fn)dlsym(lib,"curl_easy_cleanup");
    auto getinfo=(getinfo_fn)dlsym(lib,"curl_easy_getinfo");
    auto strerror=(strerror_fn)dlsym(lib,"curl_easy_strerror");
    if(!init||!setopt||!perform||!cleanup||!getinfo||!strerror){dlclose(lib);err="libcurl symbols missing";return false;}
    CURL* curl=init();
    if(!curl){dlclose(lib);err="curl_easy_init failed";return false;}
    body.clear();
    setopt(curl,CURLOPT_URL,url.c_str());
    setopt(curl,CURLOPT_FOLLOWLOCATION,1L);
    setopt(curl,CURLOPT_CONNECTTIMEOUT,3L);
    setopt(curl,CURLOPT_TIMEOUT,5L);
    setopt(curl,CURLOPT_NOSIGNAL,1L);
    setopt(curl,CURLOPT_USERAGENT,"LondonRecompiled/0.6.0");
    setopt(curl,CURLOPT_WRITEFUNCTION,updateWriteCb);
    setopt(curl,CURLOPT_WRITEDATA,&body);
    setopt(curl,CURLOPT_MAXFILESIZE_LARGE,(curl_off_t)1024*1024);
    CURLcode rc=perform(curl);
    long code=0;getinfo(curl,CURLINFO_RESPONSE_CODE,&code);
    cleanup(curl);dlclose(lib);
    if(rc!=CURLE_OK){err=strerror(rc);return false;}
    if(code!=200){err="HTTP "+std::to_string(code);return false;}
    return true;
#endif
}

static bool parseVersion(const std::string& text,int parts[3]){
    std::string v=text;
    if(!v.empty()&&v[0]=='v')v.erase(0,1);
    int got=0;size_t i=0;
    while(got<3&&i<v.size()){
        if(v[i]<'0'||v[i]>'9')break;
        size_t j=i;while(j<v.size()&&v[j]>='0'&&v[j]<='9')++j;
        parts[got++]=std::stoi(v.substr(i,j-i));i=j;
        if(got<3&&i<v.size()&&v[i]=='.')++i;
    }
    return got==3;
}

static bool updateIsNewer(const std::string& current,const std::string& latest){
    int a[3]={},b[3]={};
    if(!parseVersion(current,a)||!parseVersion(latest,b))return false;
    for(int i=0;i<3;++i)if(b[i]!=a[i])return b[i]>a[i];
    return false;
}

static Str guideTimeLabel(long long t){
    if(t<=0)return "-";
    std::time_t tt=(std::time_t)t;
    std::tm tmv{};
#ifdef _WIN32
    localtime_s(&tmv,&tt);
#else
    localtime_r(&tt,&tmv);
#endif
    char b[48];
    std::strftime(b,sizeof b,"%d/%m/%Y %H:%M",&tmv);
    return b;
}

struct App {
    Host host;
    SDL_Window* win{};
    SDL_Renderer* renderer{};
    SDL_Texture *screen{},*preview{};
    SDL_AudioStream* sound{};
    bool enhancedAudio=false;
    int gameVolume=100, audioPrimeFrames=800;
    london::audio::Output audioOutput;
    std::array<float,2*london::audio::Output::maxFrames(london::audio::tickFrames)> enhancedPcm{};
    SDL_AudioDeviceID device{};
    SDL_Gamepad* pad{};
    std::array<unsigned char,230400> rgb{};
    std::array<short,1470> pcm{};
    char output[65536]{};
    json state, cfg, english, lang;
    std::map<Str,json> locales;
    PtCoverage coverage;
    Str error, notice, page="home", language, localeId="en-US";
    bool aiNoticeShown=false;
    int slot=0, capture=-1;
    bool playing=false, running=true, hasPreview=false;
    // Memory card mode: the game writes to a raw 128 KiB card image in
    // <profile>/memcards and the gameplay/autosave slots keep working.
    bool memoryCard=true, memoryCard2=false;
    Str memCardFile1="card1.mcd", memCardFile2="card2.mcd";
    json cardInfo;
    int cardSlot=0, cardSaveIndex=0;
    // Guia de Londres (enemy guide): profile-scoped record fed by the host's
    // battle observer (guide op) and sprites served as raw RGBA (guideArt).
    json guideData;
    bool guideLoaded=false;
    int guideSel=-1, guideFilter=0;
    char guideSearch[80]{};
    SDL_Texture* guideTex{};
    int guideTexId=-1;
    float pendingScroll=-1;
    // 14 game actions plus two launcher actions available while playing:
    // fast-forward (hold) and rewind (hold), both remappable per device.
    static constexpr int fastAction=14, rewindAction=15;
    static constexpr int actionCount=16;
    std::array<int,actionCount> keys{SDL_SCANCODE_Z,SDL_SCANCODE_X,SDL_SCANCODE_S,SDL_SCANCODE_A,
        SDL_SCANCODE_UP,SDL_SCANCODE_DOWN,SDL_SCANCODE_LEFT,SDL_SCANCODE_RIGHT,
        SDL_SCANCODE_RETURN,SDL_SCANCODE_BACKSPACE,SDL_SCANCODE_Q,SDL_SCANCODE_W,SDL_SCANCODE_1,SDL_SCANCODE_2,
        SDL_SCANCODE_F3,SDL_SCANCODE_F2};
    static constexpr int masks[]{32,64,16,128,4096,16384,32768,8192,2048,256,4,8,1,2};
    std::array<int,actionCount> buttons{SDL_GAMEPAD_BUTTON_EAST,SDL_GAMEPAD_BUTTON_SOUTH,
        SDL_GAMEPAD_BUTTON_NORTH,SDL_GAMEPAD_BUTTON_WEST,SDL_GAMEPAD_BUTTON_DPAD_UP,
        SDL_GAMEPAD_BUTTON_DPAD_DOWN,SDL_GAMEPAD_BUTTON_DPAD_LEFT,SDL_GAMEPAD_BUTTON_DPAD_RIGHT,
        SDL_GAMEPAD_BUTTON_START,SDL_GAMEPAD_BUTTON_BACK,SDL_GAMEPAD_BUTTON_LEFT_SHOULDER,
        SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER,100,101,101,100};
    const std::array<int,actionCount> defaultKeys=keys,defaultButtons=buttons;
    std::array<int,2> custom{1280,960},editSize{1280,960};
    int xpBonus=0,encounterRate=0;
    // Battle speed (0 normal, 1 2x, 2 4x, 3 instant) and simple autobattle.
    // Applied only inside battles; music and sound effects keep normal speed.
    int battleSpeed=0;
    bool autobattle=false;
    bool debugSurvival=false;
    int volume=80, mode=0, size=0, dead=22;
    bool vsync=true, crt=false;
    // Low input latency (docs/INPUT-LATENCY.md). On by default: menus wake
    // the idle wait on queued input and vsync'd gameplay ticks start late
    // inside the 60 Hz grid so the frame lands on the next display refresh.
    bool lowLatency=true;
    // Optional 60 fps display interpolation (docs/60FPS.md). Off by default.
    bool fps60=false, smokeRun=false, checkUpdates=false;
    bool updateRunning=false, updateChecked=false;
    std::mutex updateMu;
    Str updateError, updateVersion, updateUrl;
    std::thread updateThread;
    london60::Smooth60 smooth;
    int aspect=0;
    SDL_Texture* landscape{};
    std::vector<unsigned char> widePixels;
    bool command(const char* op,Str arg="0"){
        if(host(op,arg.c_str(),0,rgb.data(),pcm.data(),output)<0){ error=output; return false; }
        if(Str(op)=="save"||Str(op)=="stop"||Str(op)=="load"||Str(op)=="new"||Str(op)=="newGamePlus"||Str(op)=="replay"||Str(op)=="resumeCampaign")refreshCampaign=true;
        state=json::parse(output);
        if(Str(op)=="stop")refreshCards();
        if(!state["error"].get<Str>().empty()) error=state["error"];
        return true;
    }
    // Query a host operation whose reply is not the standard status object
    // (currently cardInfo) without replacing the launcher state.
    void refreshCards(){
        if(host("cardInfo","0",0,rgb.data(),pcm.data(),output)<0)return;
        try{
            auto doc=json::parse(output);
            if(doc.is_object() && doc.contains("cards")) cardInfo=std::move(doc);
        }catch(const std::exception&){}
    }
    // Refresh state (save slots, campaign backup) and the memory card list
    // after returning from the game, where saves were written outside a
    // launcher command.
    void refreshStatus(){
        if(host("poll","0",0,rgb.data(),pcm.data(),output)<0)return;
        try{
            auto doc=json::parse(output);
            if(doc.is_object())state=std::move(doc);
        }catch(const std::exception&){}
        refreshCards();
    }
    // Guia de Londres: the state (guide) and the sprite pixels (guideArt) come
    // from the host's profile-scoped battle observer. Nothing here writes to
    // saves; the guide only reads that host op.
    void destroyGuideSprite(){
        if(guideTex){SDL_DestroyTexture(guideTex);guideTex=nullptr;}
        guideTexId=-1;
    }
    void loadGuide(){
        guideLoaded=true;
        destroyGuideSprite();
        guideData=json::object();
        if(host("guide","",0,rgb.data(),pcm.data(),output)<0)return;
        try{
            auto doc=json::parse(output);
            if(doc.is_object()&&doc.contains("entries"))guideData=std::move(doc);
        }catch(const std::exception&){}
    }
    bool loadGuideSprite(int id){
        if(guideTex&&guideTexId==id)return true;
        destroyGuideSprite();
        if(id<1)return false;
        Str arg=std::to_string(id);
        if(host("guideArt",arg.c_str(),0,rgb.data(),pcm.data(),output)<0)return false;
        int gw=0,gh=0;
        if(std::sscanf(output,"%d %d",&gw,&gh)!=2||gw<=0||gh<=0)return false;
        if(size_t(gw)*size_t(gh)*4>rgb.size())return false;
        SDL_Texture* tex=SDL_CreateTexture(renderer,SDL_PIXELFORMAT_RGBA32,SDL_TEXTUREACCESS_STATIC,gw,gh);
        if(!tex)return false;
        SDL_SetTextureBlendMode(tex,SDL_BLENDMODE_BLEND);
        SDL_SetTextureScaleMode(tex,SDL_SCALEMODE_NEAREST);
        if(!SDL_UpdateTexture(tex,nullptr,rgb.data(),gw*4)){SDL_DestroyTexture(tex);return false;}
        guideTex=tex;guideTexId=id;
        return true;
    }
    // Fold accents/case for the search box (pt-BR names).
    static Str guideFold(const Str& in){
        Str out;
        const unsigned char* s=(const unsigned char*)in.data();
        const size_t n=in.size();
        for(size_t i=0;i<n;){
            unsigned cp=0;size_t len=1;
            if(s[i]<0x80)cp=s[i];
            else if((s[i]&0xE0)==0xC0&&i+1<n){cp=((s[i]&0x1Fu)<<6)|(s[i+1]&0x3Fu);len=2;}
            else if((s[i]&0xF0)==0xE0&&i+2<n){cp=((s[i]&0x0Fu)<<12)|((s[i+1]&0x3Fu)<<6)|(s[i+2]&0x3Fu);len=3;}
            else {++i;continue;}
            i+=len;
            if(cp>='A'&&cp<='Z')cp+=32;
            else if(cp>=0xC0&&cp<=0xDE){
                if(cp<=0xC5||cp==0xE0||cp==0xE1||cp==0xE2||cp==0xE3||cp==0xE4||cp==0xE5)cp='a';
                else if(cp==0xC7||cp==0xE7)cp='c';
                else if((cp>=0xC8&&cp<=0xCB)||(cp>=0xE8&&cp<=0xEB))cp='e';
                else if((cp>=0xCC&&cp<=0xCF)||(cp>=0xEC&&cp<=0xEF))cp='i';
                else if(cp==0xD1||cp==0xF1)cp='n';
                else if((cp>=0xD2&&cp<=0xD6)||(cp>=0xF2&&cp<=0xF6)||cp==0xD8||cp==0xF8)cp='o';
                else if((cp>=0xD9&&cp<=0xDC)||(cp>=0xF9&&cp<=0xFC))cp='u';
                else if(cp==0xDD||cp==0xFD||cp==0xFF)cp='y';
                else cp=' ';
            }
            else if(cp>=0xDF&&cp<=0xFF){
                if(cp==0xE7)cp='c';
                else if(cp>=0xE8&&cp<=0xEB)cp='e';
                else if(cp==0xF1)cp='n';
                else if(cp==0xDF)cp='s';
                else cp=' ';
            }
            if(cp<0x80)out+=char(cp);
            else if(cp<0x800){out+=char(0xC0|(cp>>6));out+=char(0x80|(cp&0x3F));}
            else {out+=char(0xE0|(cp>>12));out+=char(0x80|((cp>>6)&0x3F));out+=char(0x80|(cp&0x3F));}
        }
        return out;
    }
    void guidePage(){
        ImVec4 gold{1,.77f,.44f,1};
        auto dimWrapped=[&](const char* text){
            PushStyleColor(ImGuiCol_Text,GetStyle().Colors[ImGuiCol_TextDisabled]);
            TextWrapped("%s",text);
            PopStyleColor();
        };
        if(!guideLoaded)loadGuide();
        TextWrapped("%s",tr("guideHint"));
        if(!guideData.is_object()||!guideData.contains("entries")||!guideData["entries"].is_array()){
            dimWrapped(tr("guideEmpty"));
            return;
        }
        auto& entries=guideData["entries"];
        int total=guideData.value("total",80),seen=guideData.value("seen",0),defeated=guideData.value("defeated",0);
        SetNextItemWidth(std::min(180.f,std::max(110.f,childSize.x*.40f)));
        InputTextWithHint("##guideSearch",tr("guideSearchHint"),guideSearch,sizeof guideSearch);
        static const char* filterKeys[]={"guideFilterAll","guideFilterSeen","guideFilterUnseen","guideFilterDefeated"};
        for(int i=0;i<4;i++){
            if(i)SameLine();
            PushID(i);
            if(RadioButton(tr(filterKeys[i]),guideFilter==i))guideFilter=i;
            PopID();
        }
        if(seen==0){
            TextWrapped("%s",tr("guideEmpty"));
            dimWrapped(tr("guideProfileNote"));
            return;
        }
        char line[160];
        std::snprintf(line,sizeof line,tr("guideCount"),seen,total,defeated);
        TextDisabled("%s",line);
        Separator();
        Str search=guideFold(guideSearch);
        float listH=std::clamp(childSize.y*.17f,88.f,112.f);
        BeginChild("##guideList",{0,listH},ImGuiChildFlags_Borders);
        int shown=0;
        bool selectedVisible=false;
        for(const auto& e:entries){
            if(!e.is_object())continue;
            int id=e.value("id",0);
            if(id<1)continue;
            bool eseen=e.value("seen",false),edef=e.value("defeated",false);
            if(guideFilter==1&&!eseen)continue;
            if(guideFilter==2&&eseen)continue;
            if(guideFilter==3&&!(eseen&&edef))continue;
            Str name=eseen?e.value("name",Str("?")):Str("???");
            if(!search.empty()){
                if(!eseen)continue;
                Str idtxt=std::to_string(id);
                if(guideFold(name).find(search)==Str::npos&&idtxt.find(guideSearch)==Str::npos)continue;
            }
            char num[24];
            std::snprintf(num,sizeof num,"#%03d",id);
            Str label=Str(num)+"  "+name+"  —  ";
            label+=tr(eseen?(edef?"guideStatusDefeated":"guideStatusNotDefeated"):"guideUnseenShort");
            if(id==guideSel)selectedVisible=true;
            PushID(id);
            if(Selectable((label+"##row").c_str(),guideSel==id)){guideSel=id;selectedVisible=true;}
            PopID();
            ++shown;
        }
        if(!shown)TextDisabled("%s",tr("guideNoMatch"));
        EndChild();
        Separator();
        if(!selectedVisible)guideSel=-1;
        if(guideSel<0){
            TextWrapped("%s",tr("guideSelect"));
            dimWrapped(tr("guideProfileNote"));
            return;
        }
        const json* chosen=nullptr;
        for(const auto& e:entries)
            if(e.is_object()&&e.value("id",-1)==guideSel){chosen=&e;break;}
        char num[32];
        std::snprintf(num,sizeof num,"Nº %03d",guideSel);
        if(!chosen||!chosen->value("seen",false)){
            TextColored(gold,"%s",num);
            TextWrapped("%s",tr("guideUnseenTitle"));
            dimWrapped(tr("guideUnseenHint"));
            return;
        }
        const auto& e=*chosen;
        Str name=e.value("name",Str(""));
        bool edef=e.value("defeated",false);
        int sw=0,sh=0;
        if(e.contains("sprite")&&e["sprite"].is_object()){
            sw=e["sprite"].value("w",0);sh=e["sprite"].value("h",0);
        }
        bool hasSprite=sw>0&&sh>0&&loadGuideSprite(guideSel);
        if(hasSprite&&guideTex){
            const float box=96.f;
            float sc=std::min((box-8.f)/float(sw),(box-8.f)/float(sh));
            float dw=std::max(1.f,std::floor(sw*sc)),dh=std::max(1.f,std::floor(sh*sc));
            Image((ImTextureID)(intptr_t)guideTex,{dw,dh});
            SameLine();
            BeginGroup();
            TextColored(gold,"%s",name.c_str());
            SameLine();
            TextDisabled("%s",num);
            if(edef)TextColored(gold,"%s",tr("guideStatusDefeated"));
            else TextDisabled("%s",tr("guideStatusNotDefeated"));
            EndGroup();
        }else{
            TextColored(gold,"%s",name.c_str());
            SameLine();
            TextDisabled("%s",num);
            if(edef)TextColored(gold,"%s",tr("guideStatusDefeated"));
            else TextDisabled("%s",tr("guideStatusNotDefeated"));
            dimWrapped(tr("guideSpriteMissing"));
            TextWrapped("%s",tr("guideProfileNote"));
        }
        Separator();
        auto stamp=[&](long long at,int ch){
            Str when=guideTimeLabel(at);
            Str chap=ch<0?Str(tr("guideChapterUnknown")):chapterName(ch);
            return chap+" — "+when;
        };
        char buf[384];
        std::snprintf(buf,sizeof buf,tr("guideFirstSeen"),
                      stamp(e.value("seenAt",(long long)0),e.value("seenChapter",-1)).c_str());
        TextWrapped("%s",buf);
        if(edef){
            std::snprintf(buf,sizeof buf,tr("guideFirstDefeat"),
                          stamp(e.value("defeatAt",(long long)0),e.value("defeatChapter",-1)).c_str());
            TextWrapped("%s",buf);
            Separator();
            TextColored(gold,"%s",tr("guideStatsTitle"));
            int hp=-1,sp=-1,atk=-1,def=-1;
            if(e.contains("stats")&&e["stats"].is_object()){
                hp=e["stats"].value("hp",-1);sp=e["stats"].value("sp",-1);
                atk=e["stats"].value("atk",-1);def=e["stats"].value("def",-1);
            }
            auto val=[&](int value){
                if(value>=0){Str v=std::to_string(value);TextUnformatted(v.c_str());}
                else TextDisabled("%s",tr("guideNotAvailable"));
            };
            auto row=[&](const char* label,int value){
                TextUnformatted(label);
                SameLine(std::max(120.f,childSize.x*.45f));
                val(value);
            };
            if(childSize.x>=460.f){
                const float v1=std::floor(childSize.x*.30f);
                const float l2=std::floor(childSize.x*.52f);
                const float v2=std::floor(childSize.x*.72f);
                TextUnformatted(tr("guideHp"));SameLine(v1);val(hp);
                SameLine(l2);TextUnformatted(tr("guideSp"));SameLine(v2);val(sp);
                TextUnformatted(tr("guideAtk"));SameLine(v1);val(atk);
                SameLine(l2);TextUnformatted(tr("guideDef"));SameLine(v2);val(def);
                TextUnformatted(tr("guideSpd"));SameLine(v1);val(-1);
            }else{
                row(tr("guideHp"),hp);
                row(tr("guideSp"),sp);
                row(tr("guideAtk"),atk);
                row(tr("guideDef"),def);
                row(tr("guideSpd"),-1);
            }
        }else{
            dimWrapped(tr("guideStatsLocked"));
        }
    }
    const char* tr(const Str& k){
        auto& t=lang.contains(k)?lang:english;
        if(auto it=t.find(k);it!=t.end())return it->get_ref<const Str&>().c_str();
        return "Menu";
    }
    Str trf(const Str& k,int value){
        char buffer[256];
        std::snprintf(buffer,sizeof buffer,tr(k),value);
        return buffer;
    }
    Str trf(const Str& k,const Str& value){
        char buffer[512];
        std::snprintf(buffer,sizeof buffer,tr(k),value.c_str());
        return buffer;
    }
    Str trf(const Str& k,const Str& first,const Str& second){
        char buffer[512];
        std::snprintf(buffer,sizeof buffer,tr(k),first.c_str(),second.c_str());
        return buffer;
    }
    // Chapter indices are the game's own 0..19 counter at 0xaa840: index 0 is
    // the Prologue, indices 1..19 are Chapters 1..19.
    Str chapterName(int chapter){
        return chapter==0?Str(tr("prologue")):trf("chapterLabel",chapter);
    }
    Str chapterEntry(int chapter,bool unlocked,bool snapshot,bool replaying){
        Str label=chapterName(chapter);
        if(!unlocked)label+="     "+Str(tr("locked"));
        else if(!snapshot)label+="     "+Str(tr("snapshotMissing"));
        else if(replaying)label+="     "+Str(tr("replaying"));
        return label;
    }
    Str replayBanner(int chapter){
        return chapter==0?Str(tr("replayPrologue")):trf("replayChapter",chapter);
    }
    void languages(){
        locales.clear();
        for(auto& file:fs::directory_iterator("locales")){
            if(file.path().extension()!=".json") continue;
            std::ifstream in(file.path());
            auto j=json::parse(in,nullptr,false);
            if(j.is_object() && j.contains("name") && std::all_of(j.begin(),j.end(),[](auto& v){return v.is_string();}))
                locales[file.path().stem().string()]=j;
        }
        english=locales.at("en-US");
        Str match=language;
        if(match.empty()){
            int n=0;
            auto list=SDL_GetPreferredLocales(&n);
            if(n){
                Str code=list[0]->language;
                match=code+"-"+(list[0]->country?list[0]->country:"");
                if(!locales.contains(match))
                    for(auto& [id,t]:locales) if(id.starts_with(code+"-")){match=id;break;}
            }
            SDL_free(list);
        }
        lang=locales.contains(match)?locales.at(match):english;
        localeId=locales.contains(match)?match:"en-US";
        coverage=loadPtCoverage("translations/pt-BR/coverage.json");
    }
    Str ptCoverageLabel(){
        Str label="Português (Brasil)";
        if(coverage.valid) label+=" — "+std::to_string(coverage.percent)+"%";
        return label;
    }
#include "presets.inc"
#include "devices.inc"
#include "display.inc"
    void startUpdateCheck(){
        if(updateRunning)return;
        {
            std::lock_guard<std::mutex> lk(updateMu);
            updateRunning=true;updateChecked=false;updateError.clear();updateVersion.clear();updateUrl.clear();
        }
        updateThread=std::thread([this]{
            std::string body,err;
            const bool ok=updateHttpGet("https://api.github.com/repos/akaboshi2234/London-Seirei-Tanteidan-Recompiled/releases/latest",body,err);
            std::lock_guard<std::mutex> lk(updateMu);
            if(!ok)updateError=err;
            else{
                auto j=json::parse(body,nullptr,false);
                if(!j.is_object())updateError="invalid JSON";
                else{
                    const Str tag=j.value("tag_name",Str());
                    const Str url=j.value("html_url",Str());
                    if(tag.empty()||tag[0]!='v'||
                       url.rfind("https://github.com/akaboshi2234/London-Seirei-Tanteidan-Recompiled/releases/",0)!=0)
                        updateError="unexpected release";
                    else{
                        updateVersion=tag.substr(1);
                        updateUrl=url;
                        if(!updateIsNewer(APP_VERSION,updateVersion))updateVersion.clear();
                    }
                }
            }
            updateRunning=false;updateChecked=true;
        });
        updateThread.detach();
    }
    void store(){
        rememberLayout();
        cfg={{"schema",controlsSchema},{"controls",{{"active",activeDevice},{"devices",layouts}}},
             {"language",language},{"volume",volume},{"mode",mode},{"size",size},{"custom",custom},
             {"viewMode",int(viewMode)},{"manualView",manualView},{"eco",eco},{"lowLatency",lowLatency},{"fps60",fps60},{"touchOn",touchOn},
             {"useTouchSize",useTouchSize},{"useTouchAlpha",useTouchAlpha},{"useTouchY",useTouchY},
             {"touchSize",touchSize},{"touchAlpha",touchAlpha},{"touchY",touchY},
             {"debugSurvival",debugSurvival},
             {"memoryCard",memoryCard},{"memoryCard2",memoryCard2},
             {"memoryCardFile1",memCardFile1},{"memoryCardFile2",memCardFile2},
             {"enhancedAudio",enhancedAudio},{"gameVolume",gameVolume},
             {"battleSpeed",battleSpeed},{"autobattle",autobattle},
             {"musicVolume",musicVolume},{"musicRepeat",musicRepeat},{"musicShuffle",musicShuffle},
             {"checkUpdates",checkUpdates}};
        cfg.update(picture());
        command("settings",cfg.dump());
    }
    // Read the battle speed and autobattle keys so missing keys keep the
    // faithful defaults (normal speed, no autobattle).
    void loadBattleOptions(const json& c){
        battleSpeed=std::clamp(c.value("battleSpeed",0),0,3);
        autobattle=c.value("autobattle",false);
    }
    void clearAudio(){
        if(sound)SDL_ClearAudioStream(sound);
        audioOutput.reset();
    }
    void audio(SDL_AudioDeviceID id){
        using namespace london::audio;
        if(sound)SDL_DestroyAudioStream(sound);
        audioOutput.reset();
        SDL_AudioSpec spec{enhancedAudio?SDL_AUDIO_F32:SDL_AUDIO_S16,2,enhancedAudio?enhancedRate:sourceRate};
        const bool periodHint=enhancedAudio && !SDL_GetHint(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES) &&
            SDL_SetHint(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES,"512");
        sound=SDL_OpenAudioDeviceStream(id,&spec,nullptr,nullptr);
        if(!sound)error=SDL_GetError();
        if(periodHint)SDL_ResetHint(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES);
        device=id;
        if(sound){
            int period=0;
            SDL_AudioSpec actual{};
            SDL_GetAudioDeviceFormat(SDL_GetAudioStreamDevice(sound),&actual,&period);
            audioPrimeFrames=primeFrames(period,actual.freq);
            SDL_SetAudioStreamGain(sound,volume/100.f);
            SDL_ResumeAudioStreamDevice(sound);
        }
    }
    int audioBlockBytes()const{return enhancedAudio?sizeof(enhancedPcm):sizeof(pcm);}
    void queueAudio(int frames,int gainPercent,bool prime){
        if(!sound)return;
        if(enhancedAudio){
            if(prime&&SDL_GetAudioStreamQueued(sound)==0){
                static const std::array<float,1600> silence{};
                SDL_PutAudioStreamData(sound,silence.data(),audioPrimeFrames*2*sizeof(float));
            }
            const int count=audioOutput.process(pcm.data(),frames,enhancedPcm.data(),gainPercent/100.f);
            SDL_PutAudioStreamData(sound,enhancedPcm.data(),count*2*sizeof(float));
        }else{
            if(prime&&SDL_GetAudioStreamQueued(sound)==0){
                static const short silence[1470]{};
                SDL_PutAudioStreamData(sound,silence,sizeof silence);
            }
            if(gainPercent!=100){
                const float gain=gainPercent/100.f;
                for(int i=0;i<frames*2;++i)pcm[i]=static_cast<short>(std::lround(pcm[i]*gain));
            }
            SDL_PutAudioStreamData(sound,pcm.data(),frames*2*sizeof(short));
        }
    }
    void video(){
#ifndef __ANDROID__
        static const int heights[]{720,240,720,1080,1440,2160};
        SDL_SetWindowFullscreen(win,mode==1);
        if(mode!=1){
            SDL_SetWindowBordered(win,mode==0);
            int h=size==6?custom[1]:heights[size];
            SDL_SetWindowSize(win,size==6?custom[0]:size?h*16/9:1040,h);
            SDL_SetWindowPosition(win,SDL_WINDOWPOS_CENTERED,SDL_WINDOWPOS_CENTERED);
        }
#endif
        SDL_SetRenderVSync(renderer,vsync?1:0);
    }
    void init(bool smoke){
        if(!command("init")) throw std::runtime_error(error);
        cfg=state["config"];
        debugSurvival=cfg.contains("debugSurvival")&&cfg["debugSurvival"]==true;
        loadBattleOptions(cfg);
        memoryCard=cfg.value("memoryCard",true);
        memoryCard2=cfg.value("memoryCard2",false);
        if(cfg.contains("memoryCardFile1")&&cfg["memoryCardFile1"].is_string())memCardFile1=cfg["memoryCardFile1"].get<Str>();
        if(cfg.contains("memoryCardFile2")&&cfg["memoryCardFile2"].is_string())memCardFile2=cfg["memoryCardFile2"].get<Str>();
        refreshCards();
        readDisplay();
        if(viewMode!=Manual && (cfg.value("xpBonus",-1)!=xpBonus ||
                               cfg.value("encounterRate",-1)!=encounterRate)){
            cfg["xpBonus"]=xpBonus;
            cfg["encounterRate"]=encounterRate;
            cfg["manualView"]=manualView;
            if(!command("settings",cfg.dump()))throw std::runtime_error(error);
        }
        language=cfg.value("language","");
        mode=std::clamp(cfg.value("mode",0),0,2);
        size=std::clamp(cfg.value("size",0),0,6);
        custom=cfg.value("custom",custom);
        custom[0]=std::clamp(custom[0],400,7680);
        custom[1]=std::clamp(custom[1],240,4320);
        editSize=custom;
        volume=std::clamp(cfg.value("volume",80),0,100);
        gameVolume=std::clamp(cfg.value("gameVolume",100),0,100);
        enhancedAudio=cfg.value("enhancedAudio",false);
        musicVolume=std::clamp(cfg.value("musicVolume",80),0,100);
        musicRepeat=std::clamp(cfg.value("musicRepeat",0),0,2);
        musicShuffle=cfg.value("musicShuffle",false);
        checkUpdates=cfg.value("checkUpdates",false);
        const bool legacyControls=!(cfg.contains("schema") && cfg["schema"].is_number_integer() &&
                                   cfg["schema"].get<int>()>=controlsSchema);
        loadControls(cfg);
        if(legacyControls)store(); // Persist the migrated schema 2 layout.
        languages();
        if(checkUpdates)startUpdateCheck();
        win=SDL_CreateWindow("London Seirei Tanteidan Recompiled",1040,720,
            SDL_WINDOW_RESIZABLE|(smoke?SDL_WINDOW_HIDDEN:0));
        if(win)SDL_SetWindowMinimumSize(win,400,240);
        if(!win || !(renderer=SDL_CreateRenderer(win,nullptr))) throw std::runtime_error(SDL_GetError());
        screen=SDL_CreateTexture(renderer,SDL_PIXELFORMAT_RGB24,SDL_TEXTUREACCESS_STREAMING,320,240);
        preview=SDL_CreateTexture(renderer,SDL_PIXELFORMAT_RGB24,SDL_TEXTUREACCESS_STREAMING,320,240);
        if(!screen || !preview) throw std::runtime_error(SDL_GetError());
        SDL_SetTextureScaleMode(screen,SDL_SCALEMODE_NEAREST);
        SDL_SetTextureScaleMode(preview,SDL_SCALEMODE_NEAREST);
        audio(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK);
        video();
        CreateContext();
        auto& io=GetIO();
        io.IniFilename=nullptr;
        io.ConfigFlags|=ImGuiConfigFlags_NavEnableKeyboard|ImGuiConfigFlags_NavEnableGamepad;
        // Keep the Dear ImGui duplicate-ID detector on: it catches widgets
        // sharing a label/ID before they silently misbehave, and the smoke
        // test hovers every launcher page with it enabled.
        io.ConfigDebugHighlightIdConflicts=true;
        bool first=true;
        for(auto file:{"assets/fonts/ui.ttf","C:/Windows/Fonts/segoeui.ttf",
                       "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf","/usr/share/fonts/TTF/DejaVuSans.ttf",
                       "C:/Windows/Fonts/msyh.ttc","C:/Windows/Fonts/msgothic.ttc","C:/Windows/Fonts/meiryo.ttc",
                       "C:/Windows/Fonts/YuGothR.ttc","C:/Windows/Fonts/malgun.ttf",
                       "/system/fonts/Roboto-Regular.ttf","/system/fonts/NotoSansCJK-Regular.ttc",
                       "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
                       "/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc"}){
            if(!fs::exists(file)) continue;
            ImFontConfig fc;fc.MergeMode=!first;
            io.Fonts->AddFontFromFileTTF(file,19,&fc);
            first=false;
        }
        if(fs::exists("C:/Windows/Fonts/georgiab.ttf"))
            displayFont=io.Fonts->AddFontFromFileTTF("C:/Windows/Fonts/georgiab.ttf",48);
        loadArt();
        auto& s=GetStyle();
        s.FrameRounding=4;s.FramePadding={12,8};s.ItemSpacing={10,9};s.ScrollbarSize=10;
        auto c=s.Colors;
        c[ImGuiCol_WindowBg]=c[ImGuiCol_PopupBg]={.06f,.13f,.11f,1};
        c[ImGuiCol_Text]={.98f,.93f,.81f,1};
        c[ImGuiCol_TextDisabled]={.69f,.73f,.65f,1};
        c[ImGuiCol_Button]=c[ImGuiCol_FrameBg]=c[ImGuiCol_Tab]={.12f,.235f,.19f,1};
        c[ImGuiCol_ButtonHovered]=c[ImGuiCol_HeaderHovered]=c[ImGuiCol_FrameBgHovered]=
            c[ImGuiCol_TabHovered]={.2f,.38f,.295f,1};
        c[ImGuiCol_ButtonActive]=c[ImGuiCol_Header]=c[ImGuiCol_HeaderActive]=
            c[ImGuiCol_FrameBgActive]=c[ImGuiCol_TabSelected]={.17f,.32f,.25f,1};
        c[ImGuiCol_Separator]=c[ImGuiCol_Border]={.64f,.51f,.32f,.46f};
        c[ImGuiCol_NavCursor]=c[ImGuiCol_CheckMark]=c[ImGuiCol_SliderGrab]=
            c[ImGuiCol_TabSelectedOverline]={.91f,.73f,.43f,1};
        c[ImGuiCol_SliderGrabActive]={1,.86f,.6f,1};
        if(!ImGui_ImplSDL3_InitForSDLRenderer(win,renderer)||!ImGui_ImplSDLRenderer3_Init(renderer))
            throw std::runtime_error("ImGui");
        ImGui_ImplSDL3_SetGamepadMode(ImGui_ImplSDL3_GamepadMode_Manual,nullptr,0);
        if(!state["ready"].get<bool>()) page="import";
        if(state.value("runtimeLegacy",false) && notice.empty()) notice=tr("runtimeLegacyNotice");
    }
    void pause(){
        refreshCampaign=true;
        refreshStatus();
        playing=false; gameScreen=false; page="home";lastPage.clear();
                navArmed=false;GetIO().ClearInputKeys();GetIO().ClearEventsQueue();
        clearAudio();
#ifdef __ANDROID__
        fingers.clear();
#endif
    }
    bool start(bool load,int index){
        notifyUntil=0;
        musicStop(true);
        if(!command(load?"load":"new",std::to_string(index))) return false;
        playing=true; error.clear(); notice.clear();
        clearAudio();
        return true;
    }
    bool replay(int index){
        notifyUntil=0;
        musicStop(true);
        if(!command("replay",std::to_string(index))) return false;
        playing=true; error.clear(); notice.clear();
        clearAudio();
        return true;
    }
    bool resumeCampaign(){
        notifyUntil=0;
        musicStop(true);
        if(!command("resumeCampaign"))return false;
        playing=true; error.clear(); notice.clear();
        clearAudio();
        return true;
    }
    // Load the most recent valid save from the home Resume button.
    bool resumeLatest(){
        const ResumePick pick=latestSave();
        if(pick.slot>=0)return start(true,pick.slot);
        if(pick.campaign)return resumeCampaign();
        if(pick.card)return start(false,0);
        return false;
    }
    // Hidden New Game+: only reachable after the confirmation dialog. Nothing
    // is changed until the host op runs on Confirm.
    bool startNewGamePlus(){
        notifyUntil=0;
        musicStop(true);
        if(!command("newGamePlus"))return false;
        playing=true; error.clear(); notice=tr("ngplusStarted");
        clearAudio();
        return true;
    }
    bool ngplusDialog=false,ngplusWarningShown=false,ngplusButtonDrawn=false;
    ImVec2 ngplusButtonPoint{},ngplusCancelPoint{},ngplusConfirmPoint{};
    Uint64 notifyUntil=0;
    void save(int i){
        if(!canSaveSlot(i))return;
        if(command("save",std::to_string(i))){
            notice=tr("saved");notifyUntil=SDL_GetTicks()+1800;
        }
    }
    // The automatic save (slot 0) can only be loaded, never written over by a
    // manual save; slots 1..6 are the manual slots.
    static constexpr int manualSlotCount=6;
    static bool canSaveSlot(int i){return i>=1&&i<=manualSlotCount;}
    // Saved progress for the home Resume button. Uses the host's save files
    // and validity flags (never the active session flag): automatic slot 0,
    // replay campaign backup, manual slots 1-6 and PS1 memory card saves.
    struct ResumePick{
        int slot=-1;
        bool campaign=false;
        bool card=false;
        Str stamp;
        bool any()const{return slot>=0||campaign||card;}
    };
    Str slotStamp(int i) const {
        if(i<0||!state.contains("slots")||!state["slots"].is_array()||i>=int(state["slots"].size()))return {};
        const auto& v=state["slots"][i];
        return v.is_string()?v.get<Str>():Str{};
    }
    bool slotValid(int i) const {
        if(slotStamp(i).empty())return false;
        if(!state.contains("slotsValid")||!state["slotsValid"].is_array()||i>=int(state["slotsValid"].size()))return true;
        const auto& v=state["slotsValid"][i];
        return v.is_boolean()?v.get<bool>():true;
    }
    bool campaignSaved() const {
        if(!state.value("hasCampaign",false))return false;
        if(state.contains("campaignValid")&&state["campaignValid"].is_boolean())
            return state["campaignValid"].get<bool>();
        return true;
    }
    bool cardSaved() const {
        if(!cardInfo.value("enabled",true))return false;
        if(!cardInfo.contains("cards")||!cardInfo["cards"].is_array())return false;
        for(const auto& card:cardInfo["cards"])
            if(card.is_object()&&card.contains("files")&&card["files"].is_array()&&!card["files"].empty())
                return true;
        return false;
    }
    // Autosave/campaign are preferred (newest of the two by timestamp); the
    // newest valid manual slot is only used when neither of them exists. A
    // memory card save alone still enables Resume, starting the game so its
    // own Load menu reads the card.
    ResumePick latestSave() const {
        ResumePick pick;
        if(slotValid(0)){pick.slot=0;pick.stamp=slotStamp(0);}
        if(campaignSaved()){
            const Str stamp=state.contains("campaignStamp")&&state["campaignStamp"].is_string()
                ?state["campaignStamp"].get<Str>():Str{};
            if(!pick.any()||(!stamp.empty()&&stamp>pick.stamp)){
                pick=ResumePick{};pick.campaign=true;pick.stamp=stamp;
            }
        }
        if(pick.any())return pick;
        const int count=state.contains("slots")&&state["slots"].is_array()?int(state["slots"].size()):0;
        for(int i=1;i<count&&i<=manualSlotCount;i++){
            if(!slotValid(i))continue;
            const Str stamp=slotStamp(i);
            if(pick.slot<0||stamp>pick.stamp){pick.slot=i;pick.stamp=stamp;}
        }
        if(pick.slot>=0)return pick;
        if(cardSaved())pick.card=true;
        return pick;
    }
    bool hasSavedProgress() const {return latestSave().any();}
    Str slotLabel(int i){
        Str stamp=i>=0&&i<int(state["slots"].size())?state["slots"][i].get<Str>():Str{};
        Str name=i==0?Str(tr("auto")):std::to_string(i);
        return name+"     "+(stamp.empty()?(i==0?Str("—"):Str(tr("savesEmpty"))):stamp);
    }
    void memoryCardSection(){
        PushStyleVar(ImGuiStyleVar_ItemSpacing,{GetStyle().ItemSpacing.x,5.f});
        Separator();
        TextColored({1,.77f,.44f,1},"%s",tr("memCardTitle"));
        bool changed=Checkbox((Str(tr("memCardEnable"))+"##memCardEnable").c_str(),&memoryCard);
        changed|=Checkbox((Str(tr("memCardSecond"))+"##memCardSecond").c_str(),&memoryCard2);
        if(changed){
            if(!memoryCard2&&cardSlot==1)cardSlot=0;
            store();refreshCards();
        }
        TextWrapped("%s",tr("memCardHint"));
        TextWrapped("%s",tr("memCardFormatHint"));
        if(!memoryCard){PopStyleVar();return;}
        if(memoryCard2){
            if(RadioButton((trf("memCardSlot",1)+"##memCardSlot1").c_str(),cardSlot==0)){cardSlot=0;cardSaveIndex=0;}
            SameLine();
            if(RadioButton((trf("memCardSlot",2)+"##memCardSlot2").c_str(),cardSlot==1)){cardSlot=1;cardSaveIndex=0;}
        }
        const json* info=nullptr;
        if(cardInfo.contains("cards")&&cardInfo["cards"].is_array()&&
           cardSlot<int(cardInfo["cards"].size()))info=&cardInfo["cards"][cardSlot];
        bool readyCard=info&&info->value("present",false)&&info->value("formatted",false);
        json files=json::array();
        if(readyCard){
            int free=info->value("free",0);
            Str status=trf("memCardSlot",cardSlot+1)+"  —  "+trf("memCardFree",free);
            TextColored({1,.77f,.44f,1},"%s",status.c_str());
            files=info->contains("files")&&(*info)["files"].is_array()?(*info)["files"]:json::array();
            if(files.empty()){
                TextWrapped("%s",tr("memCardNoFiles"));
            }else{
                if(cardSaveIndex<0||cardSaveIndex>=int(files.size()))cardSaveIndex=0;
                for(int i=0;i<int(files.size());i++){
                    const auto& file=files[i];
                    Str label=file.value("title",Str{});
                    if(label.empty())label=file.value("name",Str{});
                    if(label.empty())label="?";
                    Str blocks=trf("memCardBlocks",file.value("blocks",0));
                    Str line=label+"  —  "+blocks;
                    PushID(i);
                    if(Selectable((line+"##cardFile").c_str(),cardSaveIndex==i,0,{0,24}))cardSaveIndex=i;
                    if(IsItemHovered()){
                        Str name=file.value("name",Str{});
                        if(!name.empty())SetTooltip("%s",name.c_str());
                    }
                    PopID();
                }
            }
        }else{
            Str status=trf("memCardSlot",cardSlot+1)+"  —  "+Str(tr("memCardNotReady"));
            TextWrapped("%s",status.c_str());
        }
        const float gap=GetStyle().ItemSpacing.x;
        const float col=(GetContentRegionAvail().x-gap)*0.5f;
        if(Button((Str(tr("memCardCreate"))+"##memCardFormat").c_str(),{-1,28})){
            if(command("cardFormat",std::to_string(cardSlot))){
                notice=tr("memCardFormatted");notifyUntil=SDL_GetTicks()+2400;
                refreshCards();
            }
        }
        static const SDL_DialogFileFilter cardFilters[]={
            {"PlayStation memory card","mcd;mcr;gme"},{"All files","*"}};
        static const SDL_DialogFileFilter saveFilters[]={
            {"PlayStation single save","mcs;psv"},{"All files","*"}};
        if(Button((Str(tr("memCardImport"))+"##memCardImport").c_str(),{col,28})){
            cardPickAction=1;cardPickSlot=cardSlot;
            SDL_ShowOpenFileDialog(cardSelected,nullptr,win,cardFilters,2,nullptr,false);
        }
        SameLine();
        if(Button((Str(tr("memCardExport"))+"##memCardExport").c_str(),{col,28})){
            cardPickAction=2;cardPickSlot=cardSlot;
            SDL_ShowSaveFileDialog(cardSelected,nullptr,win,cardFilters,2,nullptr);
        }
        if(Button((Str(tr("memCardImportSave"))+"##memCardImportSave").c_str(),{col,28})){
            cardPickAction=3;cardPickSlot=cardSlot;
            SDL_ShowOpenFileDialog(cardSelected,nullptr,win,saveFilters,2,nullptr,false);
        }
        SameLine();
        BeginDisabled(files.empty());
        if(Button((Str(tr("memCardExportSave"))+"##memCardExportSave").c_str(),{col,28})){
            cardPickAction=4;cardPickSlot=cardSlot;
            cardPickName=files[cardSaveIndex].value("name",Str{});
            SDL_ShowSaveFileDialog(cardSelected,nullptr,win,saveFilters,2,nullptr);
        }
        EndDisabled();
        PopStyleVar();
    }
    void thumbnail(){
        hasPreview=host("preview",std::to_string(slot).c_str(),0,rgb.data(),pcm.data(),output)==0;
        if(hasPreview) SDL_UpdateTexture(preview,nullptr,rgb.data(),960);
    }
#include "touch.inc"
    // True while the action's key or gamepad button/trigger is held. Trigger
    // codes 100/101 map to left/right triggers as in capture.
    bool bindingDown(int index,bool keyboard=true){
        bool down=false;
        if(keyboard){
            const bool* held=SDL_GetKeyboardState(nullptr);
            int k=keys[index];
            down=k>0 && k<SDL_SCANCODE_COUNT && held[k];
        }
        if(pad){
            int b=buttons[index];
            if(b>=0 && b<SDL_GAMEPAD_BUTTON_COUNT) down|=SDL_GetGamepadButton(pad,SDL_GamepadButton(b));
            if(b==100 || b==101) down|=SDL_GetGamepadAxis(pad,b==100?SDL_GAMEPAD_AXIS_LEFT_TRIGGER:SDL_GAMEPAD_AXIS_RIGHT_TRIGGER)>16000;
        }
        return down;
    }
    // Hold-to-rewind / hold-to-fast-forward for both keyboard and gamepad.
    // Rewind wins if both are held, matching the original F2/F3 precedence.
    int playRate(){
        const bool focused=SDL_GetKeyboardFocus()==win;
        if(bindingDown(rewindAction,focused))return -1;
        if(bindingDown(fastAction,focused))return 2;
        return 1;
    }
    int input(){
        int result=0;
#ifdef __ANDROID__
        for(auto [id,mask]:fingers)result|=mask;
#endif
        for(int i=0;i<14;i++)if(bindingDown(i))result|=masks[i];
        if(pad){
            int x=SDL_GetGamepadAxis(pad,SDL_GAMEPAD_AXIS_LEFTX),y=SDL_GetGamepadAxis(pad,SDL_GAMEPAD_AXIS_LEFTY);
            int threshold=32767*dead/100;
            if(abs(x)>threshold) result|=x<0?32768:8192;
            if(abs(y)>threshold) result|=y<0?4096:16384;
        }
        return result;
    }
    void events(){
        SDL_Event e;
        while(SDL_PollEvent(&e)){
            if((!playing && capture<0)||e.type==SDL_EVENT_KEY_UP||e.type==SDL_EVENT_MOUSE_BUTTON_UP)
                ImGui_ImplSDL3_ProcessEvent(&e);
#ifdef __ANDROID__
            if(e.type==SDL_EVENT_FINGER_DOWN||e.type==SDL_EVENT_FINGER_MOTION){
                int w=0,h=0;SDL_GetWindowSize(win,&w,&h);
                auto safe=safeArea(w,h);
                e.tfinger.x=(e.tfinger.x*w-safe.x)/std::max(1,safe.w);
                e.tfinger.y=(e.tfinger.y*h-safe.y)/std::max(1,safe.h);
            }
            touchEvent(e);
#endif
            if(e.type==SDL_EVENT_QUIT) running=false;
            if(e.type==SDL_EVENT_GAMEPAD_ADDED){
                if(!pad){
                    pad=SDL_OpenGamepad(e.gdevice.which);
                    if(pad)useDevice(classifyPad(pad));
                }
                fingers.clear();
            }
            if(e.type==SDL_EVENT_GAMEPAD_REMOVED && pad && SDL_GetGamepadID(pad)==e.gdevice.which){
                const Str removed=classifyPad(pad);
                SDL_CloseGamepad(pad);pad=nullptr;fingers.clear();
                if(activeDevice==removed)useDevice("keyboard");
            }
#ifndef _WIN32
            if(e.type==SDL_EVENT_WINDOW_FOCUS_LOST && playing) pause();
#endif
#ifndef LONDON_PORTABLE
            if(e.type==SDL_EVENT_DROP_FILE && e.drop.data && !playing && !state["active"].get<bool>()){
                page="import"; command("import",e.drop.data);
            }
#endif
            // Detect which input the player is actually using. Each family
            // (keyboard or gamepad type) restores its own preset on switch.
            if(e.type==SDL_EVENT_KEY_DOWN && !e.key.repeat)useDevice("keyboard");
            else if(pad && e.type==SDL_EVENT_GAMEPAD_BUTTON_DOWN)useDevice(classifyPad(pad));
            else if(pad && e.type==SDL_EVENT_GAMEPAD_AXIS_MOTION && std::abs(int(e.gaxis.value))>16000)
                useDevice(classifyPad(pad));
            if(capture>=0){
                if(e.type==SDL_EVENT_KEY_DOWN && !e.key.repeat){
                    if(e.key.key!=SDLK_ESCAPE){
                        keys[capture]=e.key.scancode;
                        detectedInput=trf("detected",keyLabel(e.key.scancode));
                    }else detectedInput.clear();
                    capture=-1; store();
                }else if(e.type==SDL_EVENT_GAMEPAD_BUTTON_DOWN){
                    buttons[capture]=e.gbutton.button;
                    detectedInput=trf("detected",padLabel(e.gbutton.button,activeDevice));
                    capture=-1;store();
                }else if(e.type==SDL_EVENT_GAMEPAD_AXIS_MOTION && e.gaxis.axis>=SDL_GAMEPAD_AXIS_LEFT_TRIGGER && e.gaxis.value>22000){
                    buttons[capture]=e.gaxis.axis==SDL_GAMEPAD_AXIS_LEFT_TRIGGER?100:101;
                    detectedInput=trf("detected",padLabel(buttons[capture],activeDevice));
                    capture=-1;store();
                }
                continue;
            }
            if(playing && e.type==SDL_EVENT_GAMEPAD_BUTTON_DOWN && e.gbutton.button==SDL_GAMEPAD_BUTTON_GUIDE)pause();
            if(e.type!=SDL_EVENT_KEY_DOWN || e.key.repeat)continue;
            if(e.key.key==SDLK_ESCAPE || e.key.key==SDLK_AC_BACK){
                if(playing)pause();
                else if(page!="home"){page="home";detectedInput.clear();}
                else if(state["active"].get<bool>())playing=true;
            }else if(playing){
                switch(e.key.key){
                case SDLK_F8:if(command("export"))notice=tr("saved");break;
                case SDLK_F5:save(1);break;
                case SDLK_F6:save(2);break;
                case SDLK_F9:start(true,1);break;
                case SDLK_F10:start(true,2);break;
                case SDLK_F11:mode=mode==1?0:1;video();store();break;
                }
                if(!error.empty())pause();
            }
        }
        Str importPath, cardPath;
        int cardAction=0, cardTarget=0;
        Str cardName;
        {
            std::lock_guard guard(lockPath);
            if(!picked.empty()){importPath=std::move(picked);picked.clear();}
            if(!cardPicked.empty()){
                cardPath=std::move(cardPicked);cardPicked.clear();
                cardAction=cardPickAction;cardTarget=cardPickSlot;cardPickAction=0;
                cardName=std::move(cardPickName);cardPickName.clear();
            }
        }
        if(!importPath.empty())command("import",importPath);
        if(!cardPath.empty() && cardAction){
            error.clear();notice.clear();
            const Str slotArg=std::to_string(cardTarget);
            if(cardAction==1||cardAction==3){
                if(command("cardImport",slotArg+"|"+cardPath)){
                    notice=tr(cardAction==3?"memCardSaveImported":"memCardImported");
                    notifyUntil=SDL_GetTicks()+2400;
                }
            }else if(cardAction==2){
                Str lower=cardPath;
                for(char& c:lower)c=char(std::tolower((unsigned char)c));
                if(!lower.ends_with(".mcd")&&!lower.ends_with(".mcr")&&!lower.ends_with(".gme"))cardPath+=".mcd";
                if(command("cardExport",slotArg+"|"+cardPath)){
                    notice=tr("memCardExported");notifyUntil=SDL_GetTicks()+2400;
                }
            }else if(cardAction==4&&!cardName.empty()){
                Str lower=cardPath;
                for(char& c:lower)c=char(std::tolower((unsigned char)c));
                if(!lower.ends_with(".mcs")&&!lower.ends_with(".psv"))cardPath+=".mcs";
                if(command("cardExportSave",slotArg+"|"+cardName+"|"+cardPath)){
                    notice=tr("memCardSaveExported");notifyUntil=SDL_GetTicks()+2400;
                }
            }
            refreshCards();
        }
    }
#include "artwork.inc"
#include "music.inc"
    void options(){
        quickSetup();
        if(BeginTabBar("adjustments")){
            auto tab=[&](const char* key,int index){
                const Str label=Str(tr(key))+"##tab-"+key;
                return BeginTabItem(label.c_str(),nullptr,probeTab==index?ImGuiTabItemFlags_SetSelected:0);
            };
            if(tab("display",0)){
                videoOptions();EndTabItem();
            }
            if(tab("soundTab",1)){
                audioOptions();EndTabItem();
            }
            if(tab("gameplayTab",2)){
                const char* rewards[]={"1x",tr("xp15"),"2x",tr("xp25")};
                const char* rates[]={"100%","50%","0%"};
                TextUnformatted(tr("xpReward"));
                SetNextItemWidth(-1);
                if(Combo("##xpBonus",&xpBonus,rewards,4))editPicture();
                TextUnformatted(tr("encounterRate"));
                SetNextItemWidth(-1);
                if(Combo("##encounterRate",&encounterRate,rates,3))editPicture();
                TextWrapped("%s",tr("encounterHint"));
                const char* speeds[]={tr("battleNormal"),"2x","4x",tr("battleInstant")};
                TextUnformatted(tr("battleSpeed"));
                SetNextItemWidth(-1);
                if(Combo("##battleSpeed",&battleSpeed,speeds,4))store();
                TextWrapped("%s",tr("battleSpeedHint"));
                if(Checkbox((Str(tr("autobattle"))+"##autobattle").c_str(),&autobattle))store();
                TextWrapped("%s",tr("autobattleHint"));
                EndTabItem();
            }
            if(tab("debugTab",3)){
                if(Checkbox((Str(tr("debugSurvival"))+"##debugSurvival").c_str(),&debugSurvival))store();
                TextWrapped("%s",tr("debugHint"));
                EndTabItem();
            }
            if(tab("updates",4)){
                if(Checkbox((Str(tr("updateCheck"))+"##updateCheck").c_str(),&checkUpdates)){
                    if(checkUpdates)startUpdateCheck();
                    else{
                        std::lock_guard<std::mutex> lk(updateMu);
                        updateChecked=false;updateError.clear();updateVersion.clear();updateUrl.clear();
                    }
                    store();
                }
                TextWrapped("%s",tr("updateCheckHint"));
                bool busy=false,hasResult=false,hasError=false,hasUpdate=false;
                Str err,ver;
                {
                    std::lock_guard<std::mutex> lk(updateMu);
                    busy=updateRunning;hasResult=updateChecked;hasError=!updateError.empty();
                    ver=updateVersion;err=updateError;
                }
                if(busy)TextColored(ImVec4(1,.77f,.44f,1),"%s",tr("updateChecking"));
                else if(hasError)TextColored(ImVec4(1,.42,.42,1),"%s: %s",tr("updateError"),err.c_str());
                else if(hasResult&&ver.empty())TextColored(ImVec4(1,.77f,.44f,1),"%s",tr("updateUpToDate"));
                else if(!ver.empty()){
                    TextColored(ImVec4(1,.77f,.44f,1),"%s",trf("updateAvailable",ver).c_str());
                    if(action("updateOpen")&&!SDL_OpenURL(updateUrl.c_str()))error=SDL_GetError();
                }
                EndTabItem();
            }
            EndTabBar();
        }
        if(action("resetPicture")){
            loadPicture(json::object());editPicture();
        }
    }
    void videoOptions(){
        bool changed=false;
#ifndef __ANDROID__
        const char* modes[]={tr("window"),tr("full"),tr("borderless")};
        const char* sizes[]={"1040 × 720","426 × 240","1280 × 720","1920 × 1080","2560 × 1440","3840 × 2160",tr("custom")};
        const Str displayLabel=Str(tr("display"))+"##display";
        changed|=Combo(displayLabel.c_str(),&mode,modes,3);
        BeginDisabled(mode==1);
        const Str resolutionLabel=Str(tr("resolution"))+"##resolution";
        changed|=Combo(resolutionLabel.c_str(),&size,sizes,7);
        if(size==6){
            InputInt2("##pixels",editSize.data());
            SameLine();
            BeginDisabled(editSize[0]<400||editSize[0]>7680||editSize[1]<240||editSize[1]>4320);
            if(Button((Str(tr("apply"))+"##apply").c_str())){custom=editSize;changed=true;}
            EndDisabled();
        }
        EndDisabled();
        if(changed){video();store();}
        changed=false;
#endif
        const char* ratios[]={"4:3","16:9","16:10","21:9",tr("adaptive")};
        const Str aspectLabel=Str(tr("aspect"))+"##aspect";
        changed|=Combo(aspectLabel.c_str(),&aspect,ratios,5);
        if(aspect)TextWrapped("%s",tr("aspectHint"));
        changed|=Checkbox("VSync",&vsync);
        changed|=Checkbox("CRT",&crt);
        if(crt)changed|=percent("crtStrength",crtStrength,0,100);

        if(changed)editPicture();
        if(Checkbox((Str(tr("eco"))+"##eco").c_str(),&eco))store();
        if(Checkbox((Str(tr("lowLatency"))+"##lowLatency").c_str(),&lowLatency))store();
        if(Checkbox((Str(tr("fps60"))+"##fps60").c_str(),&fps60))store();
    }
    void audioOptions(){
        if(SliderInt((Str(tr("volume"))+"##volume").c_str(),&volume,0,100,"%d%%")){
            if(sound) SDL_SetAudioStreamGain(sound,volume/100.f);
            store();
        }
        if(SliderInt((Str(tr("audioGameVolume"))+"##audio-game-volume").c_str(),&gameVolume,0,100,"%d%%"))store();
        if(SliderInt((Str(tr("audioPlayerVolume"))+"##audio-player-volume").c_str(),&musicVolume,0,100,"%d%%"))store();
        if(Checkbox((Str(tr("audioEnhanced"))+"##audio-enhanced").c_str(),&enhancedAudio)){
            audio(device);
            store();
        }
        TextWrapped("%s",tr("audioEnhancedHint"));
        const char* current=device==SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK?tr("auto"):SDL_GetAudioDeviceName(device);
        const Str audioLabel=Str(tr("audio"))+"##audio";
        if(BeginCombo(audioLabel.c_str(),current?current:tr("auto"))){
            if(Selectable((Str(tr("auto"))+"##audio-auto").c_str()))audio(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK);
            int count=0;
            auto ids=SDL_GetAudioPlaybackDevices(&count);
            for(int i=0;i<count;i++){
                auto name=SDL_GetAudioDeviceName(ids[i]);
                if(name){
                    const Str option=Str(name)+"##audio-"+std::to_string(i);
                    if(Selectable(option.c_str())) audio(ids[i]);
                }
            }
            SDL_free(ids);EndCombo();
        }
    }
    void controls(){
#ifdef __ANDROID__
        bool changed=Checkbox((Str(tr("touchOn"))+"##touchOn").c_str(),&touchOn);
        BeginDisabled(!touchOn);
        changed|=optionalPercent("touchSize",useTouchSize,touchSize,65,105);
        changed|=optionalPercent("touchAlpha",useTouchAlpha,touchAlpha,20,100);
        changed|=optionalPercent("touchY",useTouchY,touchY,-12,7);
        EndDisabled();
        if(changed)store();
#endif
        TextColored({1,.77f,.44f,1},"%s",trf("deviceActive",deviceName()).c_str());
        TextWrapped("%s",tr("deviceHint"));
        if(capture>=0)TextColored({1,.77f,.44f,1},"%s",trf("pressFor",deviceName()).c_str());
        else if(!detectedInput.empty())TextColored({1,.77f,.44f,1},"%s",detectedInput.c_str());
        if(SliderInt((Str(tr("dead"))+"##dead").c_str(),&dead,0,90,"%d%%",ImGuiSliderFlags_AlwaysClamp))store();
        static const char* actions[]={"○","×","△","□","↑","↓","←","→","Start","Select","L1","R1","L2","R2"};
        const float gap=GetStyle().ItemSpacing.x;
        const float column=std::max(120.f,(GetContentRegionAvail().x-gap)*0.5f);
        for(int i=0;i<actionCount;i++){
            const Str name=i==fastAction?Str(tr("actionFast")):
                i==rewindAction?Str(tr("actionRewind")):Str(actions[i]);
            const Str label=name+"   "+bindingLabel(i);
            if(i%2)SameLine();
            PushID(i);
            if(Button(label.c_str(),{column,34})){
                capture=i;
                detectedInput.clear();
            }
            PopID();
        }
    }
    // Sample the active controller only. A held direction must return to
    // neutral before another step, including after a page change.
    bool navArmed=false;
    ImGuiKey navStep(){
        if(!pad||capture>=0){navArmed=false;return ImGuiKey_None;}
        int x=SDL_GetGamepadAxis(pad,SDL_GAMEPAD_AXIS_LEFTX);
        int y=SDL_GetGamepadAxis(pad,SDL_GAMEPAD_AXIS_LEFTY);
        int limit=std::max(16000,dead*32767/100);
        bool up=SDL_GetGamepadButton(pad,SDL_GAMEPAD_BUTTON_DPAD_UP);
        bool down=SDL_GetGamepadButton(pad,SDL_GAMEPAD_BUTTON_DPAD_DOWN);
        bool left=SDL_GetGamepadButton(pad,SDL_GAMEPAD_BUTTON_DPAD_LEFT);
        bool right=SDL_GetGamepadButton(pad,SDL_GAMEPAD_BUTTON_DPAD_RIGHT);
        if(!up&&!down&&!left&&!right&&std::max(abs(x),abs(y))<limit*3/4){
            navArmed=true;return ImGuiKey_None;
        }
        if(!navArmed)return ImGuiKey_None;
        if(!up&&!down&&!left&&!right){
            if(std::max(abs(x),abs(y))<limit)return ImGuiKey_None;
            if(abs(x)>abs(y)){left=x<0;right=x>0;}
            else{up=y<0;down=y>0;}
        }
        navArmed=false;
        return up?ImGuiKey_GamepadDpadUp:down?ImGuiKey_GamepadDpadDown:
               left?ImGuiKey_GamepadDpadLeft:ImGuiKey_GamepadDpadRight;
    }
    bool padSeen=false,padFocus=false;
    void menuPad(){
        auto& io=GetIO();
        if(pad&&!padSeen)padFocus=true;
        padSeen=pad!=nullptr;
        if(pad)io.BackendFlags|=ImGuiBackendFlags_HasGamepad;
        if(page!=lastPage)navArmed=false;
        auto step=navStep();
        for(auto k:{ImGuiKey_GamepadDpadUp,ImGuiKey_GamepadDpadDown,ImGuiKey_GamepadDpadLeft,ImGuiKey_GamepadDpadRight})
            io.AddKeyEvent(k,k==step);
        auto map=[&](ImGuiKey key,SDL_GamepadButton button){
            io.AddKeyEvent(key,pad&&capture<0&&SDL_GetGamepadButton(pad,button));
        };
        map(ImGuiKey_GamepadFaceDown,SDL_GAMEPAD_BUTTON_SOUTH);
        map(ImGuiKey_GamepadFaceRight,SDL_GAMEPAD_BUTTON_EAST);
        map(ImGuiKey_GamepadFaceLeft,SDL_GAMEPAD_BUTTON_WEST);
        map(ImGuiKey_GamepadFaceUp,SDL_GAMEPAD_BUTTON_NORTH);
        map(ImGuiKey_GamepadL1,SDL_GAMEPAD_BUTTON_LEFT_SHOULDER);
        map(ImGuiKey_GamepadR1,SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER);
    }
    Str lastPage;
    bool goHome=false;
    // Smoke-test hooks: synthetic mouse position/scroll and settings tab to
    // let verifyWidgetIds() hover every launcher page for ID conflicts.
    ImVec2 probeHover{-1,-1},childPos{},childSize{};
    float probeScrollY=-1,childScrollMax=0;
    int probeTab=-1;
    ImVec2 backCenter{},modeButtons[3]{},homeButtons[10]{};
    bool quitFocused=false;
    void menu(int click=-1){
        musicPump();
        if(state["busy"].get<bool>()){
            command("poll");
            if(!state["busy"].get<bool>() && state["ready"].get<bool>() && error.empty()){
                page="home";notice=tr("ready");
            }
        }
        ImGui_ImplSDLRenderer3_NewFrame();ImGui_ImplSDL3_NewFrame();
        // Keep held keys down across pages: holding A must not also press Back.
        const bool editing=IsAnyItemActive()||IsPopupOpen(nullptr,ImGuiPopupFlags_AnyPopup);
        menuPad();
        ngplusButtonDrawn=false;
        if(click>=100){
            int group=(click-100)/2;
            auto point=group==0?ngplusButtonPoint:group==1?ngplusCancelPoint:ngplusConfirmPoint;
            GetIO().AddMousePosEvent(point.x,point.y);
            GetIO().AddMouseButtonEvent(0,(click-100)%2==1);
        }else if(click>=0){
            auto point=click>=8?homeButtons[(click-8)/2]:click>=2?modeButtons[click/2-1]:backCenter;
            GetIO().AddMousePosEvent(point.x,point.y);
            GetIO().AddMouseButtonEvent(0,click%2==1);
        }
        if(probeHover.x>=0)GetIO().AddMousePosEvent(probeHover.x,probeHover.y);
        NewFrame();
        if(!editing&&page!="home"&&IsKeyPressed(ImGuiKey_GamepadFaceRight,false))goHome=true;
        auto dim=GetIO().DisplaySize;
        auto area=safeArea(int(dim.x),int(dim.y));
        dim={float(area.w),float(area.h)};
        SetNextWindowPos({float(area.x),float(area.y)});SetNextWindowSize(dim);
        Begin("London",nullptr,ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoSavedSettings);
        loadArt();
        bool home=page=="home";
        float split=dim.x>=(home?820:1010)&&dim.y>=540?dim.x-(home?std::clamp(dim.x*.43f,390.f,570.f):620.f):0;
        backdrop(dim,split);
        float w=std::min(home?460.f:555.f,dim.x-split-64);
        float top=std::max(26.f,(dim.y-(home?(split?540:615):670))/2);
        SetCursorPos({split+(dim.x-split-w)/2,top});
        // Keep independent scrolling, but navigate buttons directly rather
        // than requiring activation of the child window first.
        const Str shown=page;
        BeginChild(shown.c_str(),{w,dim.y-top-26},ImGuiChildFlags_NavFlattened);
        childPos=GetWindowPos();childSize=GetWindowSize();childScrollMax=GetScrollMaxY();
        if(lastPage!=shown || padFocus){
            const bool newPage=lastPage!=shown;
            if(newPage)SetScrollY(0);
            if(pendingScroll>=0){SetScrollY(pendingScroll);pendingScroll=-1;}
            if(pad)SetNavCursorVisible(true);
            if(newPage || (!IsAnyItemActive() && !IsPopupOpen(nullptr,ImGuiPopupFlags_AnyPopup)))
                SetKeyboardFocusHere();
            lastPage=shown;
            padFocus=false;
        }
        if(probeScrollY>=0)SetScrollY(probeScrollY);
        ImVec4 gold{1,.77f,.44f,1};
        if(home&&!split){
            const bool badge=dim.x>=480&&(chapterArt||cast[0]);
            if(badge){
                if(chapterArt)Image((ImTextureID)(intptr_t)chapterArt,{72,54});
                else Image((ImTextureID)(intptr_t)cast[0],{34,54});
                SameLine();
                BeginGroup();
            }
            PushFont(displayFont,dim.x<600?21:29);
            TextColored(gold,"London Seirei Tanteidan");
            PopFont();
            TextDisabled("R E C O M P I L E D");
            if(badge)EndGroup();
            Separator();
        }
        bool active=state["active"], ready=state["ready"], busy=state["busy"];
        if(!error.empty()){
            TextWrapped("%s",error.c_str());
            if(Button("OK##error-ok"))error.clear();
        }
        if(!notice.empty())TextColored(gold,"%s",notice.c_str());
        if(page!="home"){
            const Str backLabel=Str(tr("back"))+"##back";
            const bool back=Button(backLabel.c_str());
            backCenter=GetItemRectMin();backCenter.x+=6;backCenter.y+=6;
            if(!split&&!roster.empty()&&dim.x>=400){
                auto end=GetWindowPos();
                drawParty(GetWindowDrawList(),end.x+w-56,end.y+21,.24f);
            }
            if(back){capture=-1;detectedInput.clear();goHome=true;}
            else {SameLine();TextColored(gold,"%s",tr(page));}
        }
        aiNoticeShown=false;
        if(page=="home"){
            if(state.value("portuguese",false)){
                Str label=ptCoverageLabel();
                TextColored(gold,"%s",label.c_str());
            }
            else if(state["english"].get<bool>())TextColored(gold,"English   /   Cabal Translations");
            else TextColored(gold,"日本語");
            Separator();
            if(state["english"].get<bool>()&&!state["available"].get<bool>())TextWrapped("%s",tr("missingEn"));
            BeginDisabled(!ready||busy);

            // Eleven rows must fit a 720p window without scrolling.
            PushStyleVar(ImGuiStyleVar_ItemSpacing,{GetStyle().ItemSpacing.x,6.f});
            const ResumePick resume=latestSave();
            const bool saved=resume.any();
            homeResumeDrawn=false;homeNewGameDrawn=false;
            playPrimary=!saved;
            if(active){
                if(action("resume"))playing=true;
                if(action("stop"))command("stop");
            }else if(saved){
                // Saved progress: Retomar loads the most recent valid save and
                // stays in front; Jogar still starts a new game.
                resumeLabel.clear();
                if(resume.card)resumeLabel="    "+Str(tr("resumeCardSave"));
                else if(!resume.stamp.empty())resumeLabel="    "+resume.stamp;
                if(action("resume"))resumeLatest();
                resumeLabel.clear();
                homeResumeDrawn=true;
                if(action("play"))start(false,0);
                homeNewGameDrawn=true;
            }else{
                if(action("play"))start(false,0);
                homeNewGameDrawn=true;
            }
            EndDisabled();
            if(state.value("ngplus",false)){
                bool hasSave=active||saved;
                BeginDisabled(busy||!hasSave);
                if(action("ngplusButton")){ngplusWarningShown=false;ngplusDialog=true;}
                ngplusButtonDrawn=true;
                ngplusButtonPoint=GetItemRectMin();ngplusButtonPoint.x+=10;ngplusButtonPoint.y+=10;
                EndDisabled();
            }
            int row=0;
            for(auto name:{"import","settings","controls","music","language","chapters","guide","saves","about"}){
#ifdef LONDON_PORTABLE
                if(std::string_view(name)=="import")continue;
#endif
                if(action(name)){
                    page=name;notice.clear();
                    if(page=="saves"){refreshCards();thumbnail();}
                    if(page=="guide"){guideSel=-1;guideFilter=0;guideSearch[0]=0;loadGuide();}
                }
                auto pos=GetItemRectMin();
                homeButtons[row++]={pos.x+10,pos.y+10};
            }
            if(action("quit"))running=false;
            quitFocused=IsItemFocused();
            PopStyleVar();
        }else if(page=="import"){
            TextWrapped("%s",tr("hint"));
            if(ready)TextColored(gold,"%s",tr("ready"));
            if(busy)ProgressBar(state["progress"].get<float>());
            BeginDisabled(active||busy);
            if(state["local"].get<bool>() && action("local"))command("import","local");
            if(action("browse")){
                static const SDL_DialogFileFilter filter{"PlayStation","cue;iso"};
                SDL_ShowOpenFileDialog(selected,nullptr,win,&filter,1,nullptr,false);
            }
            EndDisabled();
            if(active)TextWrapped("%s",tr("stop"));
        }else if(page=="settings")options();
        else if(page=="controls")controls();
        else if(page=="language"){
            TextColored(gold,"%s",tr("gameLanguage"));
            bool englishGame=state["english"];
            bool pt=state.value("portuguese",false);
            if(RadioButton("日本語##game-ja",!englishGame&&!pt))command("edition","ja");
            SameLine();
            BeginDisabled(!state["available"].get<bool>());
            if(RadioButton("English   /   Cabal Translations##game-en",englishGame&&!pt))command("edition","en");
            EndDisabled();
            if(state.value("ptCount",0)>0){
                Str label=ptCoverageLabel();
                Str option=label+"##game-pt";
                if(RadioButton(option.c_str(),pt))command("edition","pt-BR");
                if(state.value("portuguese",false)){
                    TextWrapped("%s",tr("ptDemoHint"));
                    PushStyleColor(ImGuiCol_Text,gold);
                    TextWrapped("%s",tr("aiTranslationNotice"));
                    PopStyleColor();
                    aiNoticeShown=true;
                    if(coverage.valid){
                        TextColored(gold,"%s",tr("ptCoverageTitle"));
                        char line[256];
                        std::snprintf(line,sizeof line,tr("ptCoverageCount"),coverage.textTranslated,coverage.textIds);
                        TextWrapped("%s",line);
                        auto row=[&](const char* key,const PtCoverageGroup& g){
                            std::snprintf(line,sizeof line,"%s — %d%% (%d/%d)",tr(key),g.percent,g.translated,g.ids);
                            TextUnformatted(line);
                        };
                        row("ptCoverageGroupDialogues",coverage.dialogues);
                        row("ptCoverageGroupMenus",coverage.menus);
                        row("ptCoverageGroupItems",coverage.items);
                        Str scenes=Str(tr("ptCoverageGroupScenes"))+" — "+trf("ptCoverageScenesNote",coverage.scenes);
                        TextUnformatted(scenes.c_str());
                        TextWrapped("%s",tr("ptCoverageHint"));
                    }
                }
            }
            TextWrapped("%s",tr("sharedSave"));
            if(!state["available"].get<bool>())TextWrapped("%s",tr("missingEn"));
            TextColored(gold,"Cabal Translations   /   English patch 1.2.2");
            TextUnformatted("aishsha  /  JP-EN         bigbanana23  /  Hacking & ASM");
            TextWrapped("Cash Ogawa, Ryusui, TheMajinZenki  /  Spot translations");
            TextWrapped("Pennywise  /  Editing & testing         vervalkon  /  Graphics");
            if(SmallButton("GitHub  /  bigbanana23/london-seirei-tanteidan##github"))
                SDL_OpenURL("https://github.com/bigbanana23/london-seirei-tanteidan");
            Separator();
            TextColored(gold,"%s",tr("uiLanguage"));
            if(action("auto")){language.clear();languages();store();}
            for(auto& [id,item]:locales){
                PushID(id.c_str());
                if(Selectable(item["name"].get_ref<const Str&>().c_str(),language==id,0,{0,30})){
                    language=id;lang=item;store();
                }
                PopID();
            }
            if(action("reload"))languages();
        }else if(page=="saves"){
            int slots=int(state["slots"].size());
            int manual=std::clamp(slots-1,0,manualSlotCount);
            if(slot<0||slot>manual)slot=0;
            TextColored(gold,"%s",tr("savesAutoTitle"));
            Str autoLabel=slotLabel(0)+"##autoSlot";
            if(Selectable(autoLabel.c_str(),slot==0,0,{0,26})){slot=0;thumbnail();}
            TextWrapped("%s",tr("savesAutoHint"));
            Separator();
            TextColored(gold,"%s",tr("savesManualTitle"));
            for(int i=1;i<=manual;i++){
                PushID(i);
                Str label=slotLabel(i)+"##slot";
                if(Selectable(label.c_str(),slot==i,0,{0,26})){slot=i;thumbnail();}
                PopID();
            }
            if(hasPreview)Image((ImTextureID)(intptr_t)preview,{160,120});
            if(slot>0){
                BeginDisabled(!active);
                if(action("save")){save(slot);thumbnail();}
                EndDisabled();
            }
            BeginDisabled(!ready||busy||state["slots"][slot]=="");
            if(action("load"))start(true,slot);
            EndDisabled();
            memoryCardSection();
        }else if(page=="chapters"){
            if(state.contains("chapters")){
                int replaying=state.value("replay",-1);
                if(replaying>=0){
                    TextColored(gold,"%s",replayBanner(replaying).c_str());
                    if(state.value("hasCampaign",false)){
                        if(Button((Str(tr("resumeCampaign"))+"##resumeCampaign").c_str(),{-1,34}))resumeCampaign();
                    }else{
                        TextWrapped("%s",tr("campaignNote"));
                    }
                    Separator();
                }
                for(int i=0;i<int(state["chapters"].size());i++){
                    const auto& ch=state["chapters"][i];
                    bool unlocked=ch.value("unlocked",false);
                    bool snapshot=ch.value("snapshot",false);
                    Str label=chapterEntry(i,unlocked,snapshot,replaying==i);
                    PushID(i);
                    BeginDisabled(!unlocked||!snapshot||replaying==i);
                    if(Button(label.c_str(),{-1,32}))replay(i);
                    EndDisabled();
                    PopID();
                }
            }
        }else if(page=="guide")guidePage();
        else if(page=="music")musicPage();
        else if(page=="about"){
            auto shortcut=[&](const Str& key,const char* label){
                const float column=std::max(148.f,CalcTextSize(key.c_str()).x+24.f);
                TextUnformatted(key.c_str());SameLine(column);TextWrapped("%s",tr(label));
            };
            shortcut("Esc / Guide","pauseKey");
            shortcut(bindingLabel(rewindAction),"rewindKey");
            shortcut(bindingLabel(fastAction),"fastKey");
            shortcut("F5 / F6","saveKeys");
            shortcut("F9 / F10","loadKeys");
            shortcut("F11","full");
            Separator();
            if(localeId=="pt-BR" || state.value("portuguese",false)){
                PushStyleColor(ImGuiCol_Text,gold);
                TextWrapped("%s",tr("aiTranslationNotice"));
                PopStyleColor();
            }
        }
        EndChild();
        if(ngplusDialog)OpenPopup("##ngplusConfirm");
        ngplusWarningShown=false;
        SetNextWindowSizeConstraints({440,0},{660,FLT_MAX});
        if(BeginPopupModal("##ngplusConfirm",&ngplusDialog,ImGuiWindowFlags_AlwaysAutoResize|ImGuiWindowFlags_NoSavedSettings)){
            ngplusWarningShown=true;
            ImVec4 dialogGold{1,.77f,.44f,1};
            TextColored(dialogGold,"%s",tr("ngplusWarningTitle"));
            Separator();
            TextWrapped("%s",tr("ngplusWarningBody"));
            Separator();
            PushStyleColor(ImGuiCol_Button,ImVec4(.88f,.70f,.39f,1));
            PushStyleColor(ImGuiCol_ButtonHovered,ImVec4(1,.84f,.54f,1));
            PushStyleColor(ImGuiCol_ButtonActive,ImVec4(.78f,.57f,.29f,1));
            PushStyleColor(ImGuiCol_Text,ImVec4(.075f,.15f,.12f,1));
            bool confirmPressed=Button((Str(tr("ngplusConfirm"))+"##ngplusConfirm").c_str(),{170,38});
            PopStyleColor(4);
            ngplusConfirmPoint=GetItemRectMin();ngplusConfirmPoint.x+=10;ngplusConfirmPoint.y+=10;
            SameLine();
            bool cancelPressed=Button((Str(tr("ngplusCancel"))+"##ngplusCancel").c_str(),{170,38});
            ngplusCancelPoint=GetItemRectMin();ngplusCancelPoint.x+=10;ngplusCancelPoint.y+=10;
            if(confirmPressed){
                ngplusDialog=false;CloseCurrentPopup();startNewGamePlus();
            }else if(cancelPressed){
                ngplusDialog=false;CloseCurrentPopup();
            }
            EndPopup();
        }
        End();
        if(probeHover.x>=0){
            EndFrame();
            if(goHome){page="home";goHome=false;detectedInput.clear();capture=-1;}
            return;
        }
        Render();
        if(goHome){page="home";goHome=false;detectedInput.clear();capture=-1;}
        ImGui_ImplSDLRenderer3_RenderDrawData(GetDrawData(),renderer);
    }
    SDL_Rect safeArea(int w,int h){
        SDL_Rect bounds{0,0,w,h};
#ifdef __ANDROID__
        SDL_Rect safe{};
        int logicalW=0,logicalH=0;
        if(SDL_GetWindowSafeArea(win,&safe)&&SDL_GetWindowSize(win,&logicalW,&logicalH)&&
           logicalW>0&&logicalH>0&&safe.w>0&&safe.h>0){
            bounds={safe.x*w/logicalW,safe.y*h/logicalH,safe.w*w/logicalW,safe.h*h/logicalH};
        }
#endif
        return bounds;
    }
    static int viewWidth(int choice,int w,int h){
        if(choice==4)return std::clamp(int(std::lround(240.0*w/std::max(1,h))),320,560);
        constexpr int widths[]={320,427,384,560};
        return widths[choice];
    }
    bool frame(int testRate=0){
        int outputW=0,outputH=0;
        SDL_GetRenderOutputSize(renderer,&outputW,&outputH);
        auto safe=safeArea(outputW,outputH);
        int w=safe.w,h=safe.h;
        int requested=viewWidth(aspect,w,h);
        if(requested>320 && !landscape){
            landscape=SDL_CreateTexture(renderer,SDL_PIXELFORMAT_RGB24,SDL_TEXTUREACCESS_STREAMING,560,240);
            if(landscape){
                widePixels.resize(560*240*3);
                SDL_SetTextureScaleMode(landscape,SDL_SCALEMODE_NEAREST);
            }else{error=SDL_GetError();aspect=0;requested=320;}
        }
        auto* pixels=requested>320?widePixels.data():rgb.data();
        int rate=playRate();
        if(testRate)rate=testRate;
        int result=0;
        const auto widthArg=std::to_string(requested);
        const int controls=input();
        for(int i=0;i<(rate==2?2:1);++i){
            result=host(rate<0?"rewind":"playTick",widthArg.c_str(),controls,pixels,pcm.data(),output);
            if(result<0){error=output;pause();return false;}
            if(result&1)break;
        }
        if(sound && rate!=1)clearAudio();
        if(sound && rate==1){
            const int maxBlocks=enhancedAudio?3:6;
            if((result&1) || SDL_GetAudioStreamQueued(sound)>audioBlockBytes()*maxBlocks)clearAudio();
            queueAudio(london::audio::tickFrames,gameVolume,true);
        }

        int width=(result&2)?requested:320;
        // Optional 60 fps presentation (docs/60FPS.md): only the picture
        // copied to the texture is interpolated; host RGB and emulation stay
        // untouched. Fast-forward/rewind and idle menus keep the raw frames.
        const unsigned char* shown=pixels;
        if(fps60 && playing && rate==1 && !smokeRun)shown=smooth.push(pixels,width);
        else smooth.reset();
        auto dest=fitGame(safe,width);
        SDL_Rect update{0,0,width,240};
        SDL_FRect source{0,0,float(width),240};
        auto* texture=width==320?screen:landscape;
        SDL_UpdateTexture(texture,&update,shown,width*3);
        SDL_RenderTexture(renderer,texture,&source,&dest);
        scanlines(dest,dest.h/240.f);
#ifdef __ANDROID__
        SDL_SetRenderViewport(renderer,&safe);
        touchDraw(w,h);
        SDL_SetRenderViewport(renderer,nullptr);
#endif
        bool hasSubtitle=output[0]!=0;
        if(rate!=1 || hasSubtitle || SDL_GetTicks()<notifyUntil){
            ImGui_ImplSDLRenderer3_NewFrame();ImGui_ImplSDL3_NewFrame();NewFrame();
            auto dim=GetIO().DisplaySize;
            auto area=safeArea(int(dim.x),int(dim.y));
            if(rate!=1){
                SetNextWindowPos({area.x+12.f,area.y+12.f});
                Begin("##speed",nullptr,ImGuiWindowFlags_NoInputs|ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_AlwaysAutoResize|ImGuiWindowFlags_NoSavedSettings);
                TextUnformatted(rate<0?"<<":">> 2x");
                End();
            }
            if(hasSubtitle || SDL_GetTicks()<notifyUntil){
            float captionWidth=std::min(area.w*.90f,860.f);
            SetNextWindowPos({area.x+area.w/2.f,area.y+area.h*.96f},{},{.5f,1});
            SetNextWindowSize({captionWidth,0});
            PushStyleColor(ImGuiCol_WindowBg,ImVec4(0,0,0,.94f));
            Begin("##captions",nullptr,ImGuiWindowFlags_NoInputs|ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoSavedSettings);
            PushFont(nullptr,std::clamp(area.h/27.f,16.f,36.f));
            TextWrapped("%s",hasSubtitle?output:notice.c_str());
            PopFont();
            End();PopStyleColor();
            }
            Render();
            ImGui_ImplSDLRenderer3_RenderDrawData(GetDrawData(),renderer);
        }
        return true;
    }
    void verifyChapterUi(bool capture){
        json savedLang=lang;
        const Str savedLanguage=language;
        const Str savedLocaleId=localeId;
        auto use=[&](const Str& code){language=code;lang=locales.at(code);localeId=code;};
        if(state.value("chapters",json::array()).size()!=20)
            throw std::runtime_error("Chapter list size");
        if(state["chapters"][0].value("chapter",-1)!=0 || state["chapters"][19].value("chapter",-1)!=19)
            throw std::runtime_error("Chapter indices");
        use("en-US");
        if(chapterName(0)!="Prologue" || chapterName(1)!="Chapter 1" || chapterName(19)!="Chapter 19" ||
           chapterEntry(0,false,false,false)!="Prologue     locked" ||
           chapterEntry(1,true,false,false)!="Chapter 1     snapshot missing" ||
           chapterEntry(19,true,true,true)!="Chapter 19     replaying" ||
           replayBanner(0)!="Replaying the prologue" || replayBanner(1)!="Replaying chapter 1")
            throw std::runtime_error("Chapter labels en-US");
        use("pt-BR");
        if(chapterName(0)!="Prólogo" || chapterName(1)!="Capítulo 1" || chapterName(19)!="Capítulo 19" ||
           chapterEntry(0,false,false,false)!="Prólogo     bloqueado" ||
           chapterEntry(1,true,false,false)!="Capítulo 1     sem ponto de partida" ||
           chapterEntry(19,true,true,true)!="Capítulo 19     rejogando" ||
           replayBanner(0)!="Rejogando o prólogo" || replayBanner(1)!="Rejogando capítulo 1")
            throw std::runtime_error("Chapter labels pt-BR");
        if(capture){
            json savedState=state;
            const Str savedPage=page;
            state["chapters"]=json::array();
            for(int i=0;i<20;i++)
                state["chapters"].push_back({{"chapter",i},{"unlocked",i==0||i==1||i==19},
                                             {"snapshot",i==0||i==1||i==19}});
            state["replay"]=0;
            state["hasCampaign"]=true;
            page="chapters";
            lastPage.clear();
            menu();
            auto* surface=SDL_RenderReadPixels(renderer,nullptr);
            if(!surface)throw std::runtime_error(SDL_GetError());
            std::error_code ec;
            fs::create_directories("generated",ec);
            SDL_SaveBMP(surface,"generated/ui-chapters-pt-BR.bmp");
            SDL_DestroySurface(surface);
            state=savedState;
            page=savedPage;
            lastPage.clear();
        }
        lang=savedLang;
        language=savedLanguage;
        localeId=savedLocaleId;
        std::cout<<"PASS chapter list with Prologue and localized labels\n";
    }
    void verifySaves(bool capture){
        json savedLang=lang;
        const Str savedLanguage=language;
        const Str savedLocaleId=localeId;
        json savedState=state;
        const Str savedPage=page;
        const int savedSlot=slot;
        const bool savedPreview=hasPreview;
        auto use=[&](const Str& code){language=code;lang=locales.at(code);localeId=code;};
        for(auto& [id,item]:locales)
            for(auto key:{"savesAutoTitle","savesAutoHint","savesManualTitle","savesEmpty",
                          "memCardTitle","memCardEnable","memCardSecond","memCardHint","memCardFormatHint",
                          "memCardSlot","memCardFree","memCardNotReady","memCardNoFiles",
                          "memCardBlocks","memCardCreate","memCardImport","memCardExport",
                          "memCardImportSave","memCardExportSave",
                          "memCardFormatted","memCardImported","memCardExported",
                          "memCardSaveImported","memCardSaveExported"}){
                if(!item.contains(key)||!item[key].is_string()||item[key].get_ref<const Str&>().empty())
                    throw std::runtime_error("Missing locale key "+Str(key)+" in "+id);
            }
        if(canSaveSlot(0)||canSaveSlot(-1)||canSaveSlot(manualSlotCount+1)||
           !canSaveSlot(1)||!canSaveSlot(manualSlotCount))
            throw std::runtime_error("Manual save slot range");
        json probeSlots=state["slots"];
        state["slots"]=json::array({"","","","","","",""});
        use("en-US");
        if(Str(tr("savesAutoTitle"))!="Automatic slot (read-only)" ||
           Str(tr("savesManualTitle"))!="Manual saves (1–6)" ||
           slotLabel(0)!="Automatic     —" || slotLabel(1)!="1     empty")
            throw std::runtime_error("Save labels en-US: "+Str(tr("savesAutoTitle"))+" | "+
                tr("savesManualTitle")+" | "+slotLabel(0)+" | "+slotLabel(1));
        use("pt-BR");
        if(Str(tr("savesAutoTitle"))!="Espaço automático (somente leitura)" ||
           Str(tr("savesManualTitle"))!="Salvos manuais (1–6)" ||
           slotLabel(0)!="Automático     —" || slotLabel(1)!="1     vazio")
            throw std::runtime_error("Save labels pt-BR: "+Str(tr("savesAutoTitle"))+" | "+
                tr("savesManualTitle")+" | "+slotLabel(0)+" | "+slotLabel(1));
        // The host refuses manual saves into the automatic slot.
        const Str savedError=error, savedNotice=notice;
        if(command("save","0") || error.find("read-only")==Str::npos)
            throw std::runtime_error("Automatic slot accepted a manual save");
        error=savedError;notice=savedNotice;
        // The UI never sends a save to the automatic slot in the first place.
        save(0);
        if(error!=savedError||notice!=savedNotice)
            throw std::runtime_error("Automatic slot save reached the host");
        // Memory card mode: labels and non-destructive card management through
        // the real host (format/import/export live in the Saves page).
        use("en-US");
        if(Str(tr("memCardTitle"))!="Memory card (in-game saves)" ||
           Str(tr("memCardEnable"))!="Save from the game menu to a memory card" ||
           Str(tr("memCardImport"))!="Import card" || Str(tr("memCardExportSave"))!="Export save" ||
           Str(tr("memCardSaveImported"))!="Save imported to memory card" ||
           Str(tr("memCardFormatHint")).find(".bak")==Str::npos ||
           trf("memCardSlot",1)!="Memory card 1" || trf("memCardFree",13)!="13 of 15 blocks free")
            throw std::runtime_error("Memory card labels en-US");
        use("pt-BR");
        if(Str(tr("memCardTitle"))!="Cartão de memória (salvos do jogo)" ||
           Str(tr("memCardEnable"))!="Salvar pelo menu do jogo no cartão" ||
           Str(tr("memCardImport"))!="Importar cartão" || Str(tr("memCardExportSave"))!="Exportar save" ||
           Str(tr("memCardSaveExported"))!="Save exportado do cartão de memória" ||
           Str(tr("memCardFormatHint")).find(".bak")==Str::npos ||
           trf("memCardSlot",1)!="Cartão de memória 1" || trf("memCardFree",13)!="13 de 15 blocos livres")
            throw std::runtime_error("Memory card labels pt-BR");
        refreshCards();
        if(!cardInfo.contains("cards")||!cardInfo["cards"].is_array()||
           cardInfo["cards"].size()!=2||!cardInfo["cards"][0].value("formatted",false))
            throw std::runtime_error("Host memory card info");
        const fs::path roundtrip="generated/__memcard_roundtrip.mcd";
        const fs::path gmeOut="generated/__memcard_roundtrip.gme";
        const fs::path saveMcsIn="generated/__memcard_save.mcs";
        const fs::path saveMcsOut="generated/__memcard_save_out.mcs";
        const fs::path savePsvOut="generated/__memcard_save_out.psv";
        std::error_code ignore;
        for(auto& name:{roundtrip,gmeOut,saveMcsIn,saveMcsOut,savePsvOut})fs::remove(name,ignore);
        if(!command("cardExport","0|generated/__memcard_roundtrip.mcd")||
           !fs::exists(roundtrip)||fs::file_size(roundtrip)!=0x20000)
            throw std::runtime_error("Memory card export: "+error);
        if(!command("cardImport","0|generated/__memcard_roundtrip.mcd"))
            throw std::runtime_error("Memory card import: "+error);
        if(!command("cardExport","0|generated/__memcard_roundtrip.gme")||
           !fs::exists(gmeOut)||fs::file_size(gmeOut)!=0x20F40)
            throw std::runtime_error("Memory card GME export: "+error);
        // Fresh formatted card plus a synthetic single save exercises the
        // .mcs/.psv import and per-block export through the host API.
        if(!command("cardFormat","0"))throw std::runtime_error("Memory card format: "+error);
        Str synthetic(0x2080,'\0');
        auto w32=[&](size_t off,uint32_t v){for(int i=0;i<4;i++)synthetic[off+size_t(i)]=char(v>>(8*i));};
        w32(0,0x51);w32(4,0x2000);
        synthetic[8]=char(0xff);synthetic[9]=char(0xff);
        memcpy(synthetic.data()+10,"BISLPS-01787UI",15);
        unsigned char crc=0;
        for(int i=0;i<0x7f;i++)crc^=(unsigned char)synthetic[size_t(i)];
        synthetic[0x7f]=char(crc);
        memcpy(synthetic.data()+0x80,"SC",2);
        synthetic[0x82]=char(0x11);synthetic[0x83]=char(1);
        memcpy(synthetic.data()+0x84,"London UI Save",14);
        {
            std::ofstream out(saveMcsIn,std::ios::binary|std::ios::trunc);
            out.write(synthetic.data(),std::streamsize(synthetic.size()));
            if(!out)throw std::runtime_error("Write synthetic MCS");
        }
        if(!command("cardImport","0|generated/__memcard_save.mcs"))
            throw std::runtime_error("Single save import: "+error);
        refreshCards();
        if(cardInfo["cards"][0]["files"].size()!=1||
           cardInfo["cards"][0]["files"][0].value("name","")!="BISLPS-01787UI"||
           cardInfo["cards"][0].value("free",-1)!=14)
            throw std::runtime_error("Single save listed after import");
        if(!command("cardExportSave","0|BISLPS-01787UI|generated/__memcard_save_out.mcs")||
           !fs::exists(saveMcsOut)||fs::file_size(saveMcsOut)!=0x2080)
            throw std::runtime_error("Single save MCS export: "+error);
        if(!command("cardExportSave","0|BISLPS-01787UI|generated/__memcard_save_out.psv")||
           !fs::exists(savePsvOut)||fs::file_size(savePsvOut)!=0x2084)
            throw std::runtime_error("Single save PSV export: "+error);
        if(!command("cardFormat","0")||
           !command("cardImport","0|generated/__memcard_save_out.psv"))
            throw std::runtime_error("Single save PSV import: "+error);
        refreshCards();
        if(cardInfo["cards"][0]["files"].size()!=1||
           cardInfo["cards"][0]["files"][0].value("name","")!="BISLPS-01787UI")
            throw std::runtime_error("Single save restored from PSV");
        const bool savedCard=memoryCard, savedCard2=memoryCard2;
        memoryCard=false;store();refreshCards();
        if(state.value("config",json::object()).value("memoryCard",true)||
           !cardInfo.contains("cards")||cardInfo["cards"][0].value("present",true))
            throw std::runtime_error("Memory card disable");
        memoryCard=savedCard;memoryCard2=savedCard2;store();refreshCards();
        if(savedCard&&(!state.value("config",json::object()).value("memoryCard",false)||
           !cardInfo.contains("cards")||!cardInfo["cards"][0].value("present",false)))
            throw std::runtime_error("Memory card enable");
        error=savedError;notice=savedNotice;
        if(capture){
            state["slots"]=json::array({"2026-12-21  18:40","2026-12-21  18:30","","2026-12-20  22:10","","",""});
            state["active"]=true;state["ready"]=true;state["busy"]=false;
            page="saves";lastPage.clear();hasPreview=false;
            auto shot=[&](const char* name){
                auto* surface=SDL_RenderReadPixels(renderer,nullptr);
                if(!surface)throw std::runtime_error(SDL_GetError());
                std::error_code ec;
                fs::create_directories("generated",ec);
                SDL_SaveBMP(surface,name);
                SDL_DestroySurface(surface);
            };
            use("pt-BR");
            slot=0;menu();
            shot("generated/ui-saves-pt-BR.bmp");
            slot=1;menu();
            shot("generated/ui-saves-manual-pt-BR.bmp");
            pendingScroll=2000.f;lastPage.clear();menu();
            pendingScroll=2000.f;lastPage.clear();menu();
            shot("generated/ui-saves-memcard-pt-BR.bmp");
            use("en-US");
            pendingScroll=-1;slot=0;lastPage.clear();menu();
            shot("generated/ui-saves-en-US.bmp");
        }
        if(!command("cardImport","0|generated/__memcard_roundtrip.mcd"))
            throw std::runtime_error("Memory card restore: "+error);
        for(auto& name:{roundtrip,gmeOut,saveMcsIn,saveMcsOut,savePsvOut})fs::remove(name,ignore);
        refreshCards();
        state=savedState;page=savedPage;slot=savedSlot;hasPreview=savedPreview;lastPage.clear();
        lang=savedLang;language=savedLanguage;localeId=savedLocaleId;
        std::cout<<"PASS saves page: automatic slot read-only, manual slots 1-6, memory card mode\n";
    }
    void verifyNgplus(){
        for(auto& [id,item]:locales){
            for(auto key:{"ngplusButton","ngplusWarningTitle","ngplusWarningBody","ngplusCancel","ngplusConfirm","ngplusStarted"}){
                if(!item.contains(key)||!item[key].is_string()||item[key].get_ref<const Str&>().empty())
                    throw std::runtime_error("Missing New Game+ locale key "+Str(key)+" in "+id);
            }
        }
        const Str ptBody=locales.at("pt-BR")["ngplusWarningBody"].get<Str>();
        if(ptBody.find("Prólogo")==Str::npos||ptBody.find("capítulos")==Str::npos||
           ptBody.find("snapshots")==Str::npos||ptBody.find("progressão")==Str::npos||
           ptBody.find("Cancelar")!=Str::npos)
            throw std::runtime_error("pt-BR New Game+ warning text");
        const Str enBody=locales.at("en-US")["ngplusWarningBody"].get<Str>();
        if(enBody.find("Prologue")==Str::npos||enBody.find("chapters")==Str::npos||
           enBody.find("progress")==Str::npos||enBody.find("backup")==Str::npos)
            throw std::runtime_error("en-US New Game+ warning text");
        if(locales.at("pt-BR")["ngplusCancel"]!="Cancelar"||locales.at("pt-BR")["ngplusConfirm"]!="Confirmar")
            throw std::runtime_error("pt-BR New Game+ buttons");
        const json savedState=state;
        const Str savedPage=page,savedLanguage=language;
        const json savedLang=lang;
        state["ngplus"]=false;
        page="home";lastPage.clear();notice.clear();error.clear();ngplusDialog=false;
        menu();
        if(ngplusButtonDrawn)throw std::runtime_error("New Game+ leaked without the hidden flag");
        state["ngplus"]=true;
        if(!state["slots"].is_array()||state["slots"].empty())state["slots"]=json::array({Str("2026-01-01  00:00")});
        else if(state["slots"][0].get<Str>().empty())state["slots"][0]="2026-01-01  00:00";
        state.erase("slotsValid");
        menu();
        if(!ngplusButtonDrawn)throw std::runtime_error("New Game+ button missing with the hidden flag");
        if(ngplusDialog)throw std::runtime_error("New Game+ dialog opened without a click");
        menu(100);menu(101);menu(100);
        if(!ngplusDialog)throw std::runtime_error("New Game+ dialog did not open");
        menu();
        if(!ngplusWarningShown)throw std::runtime_error("New Game+ warning not shown");
        const auto chaptersBefore=state["chapters"].dump();
        const auto slotsBefore=state["slots"].dump();
        const bool activeBefore=state["active"].get<bool>();
        const bool campaignBefore=state["hasCampaign"].get<bool>();
        menu(102);menu(103);menu(102);
        if(ngplusDialog)throw std::runtime_error("New Game+ cancel did not close the dialog");
        if(playing)throw std::runtime_error("New Game+ cancel started a session");
        if(state["chapters"].dump()!=chaptersBefore||state["slots"].dump()!=slotsBefore||
           state["active"].get<bool>()!=activeBefore||state["hasCampaign"].get<bool>()!=campaignBefore)
            throw std::runtime_error("New Game+ cancel changed the campaign state");
        language="pt-BR";lang=locales.at("pt-BR");
        ngplusDialog=true;
        menu();menu();
        if(!ngplusWarningShown||Str(tr("ngplusWarningBody"))!=ptBody||
           Str(tr("ngplusCancel"))!="Cancelar"||Str(tr("ngplusConfirm"))!="Confirmar")
            throw std::runtime_error("New Game+ pt-BR warning not rendered");
        ngplusDialog=false;
        menu();menu();
        state=savedState;page=savedPage;language=savedLanguage;lang=savedLang;
        lastPage.clear();notice.clear();error.clear();
        std::cout<<"PASS hidden New Game+ flag, localized warning and cancel without changes\n";
    }
    void verifyResume(bool capture){
        json savedLang=lang;
        const Str savedLanguage=language,savedLocaleId=localeId;
        json savedState=state,savedCards=cardInfo;
        const Str savedPage=page;
        for(auto& [id,item]:locales)
            for(auto key:{"resume","resumeCardSave"})
                if(!item.contains(key)||!item[key].is_string()||item[key].get_ref<const Str&>().empty())
                    throw std::runtime_error("Missing resume locale key "+Str(key)+" in "+id);
        if(locales.at("pt-BR")["resume"]!="Retomar"||locales.at("en-US")["resume"]!="Resume")
            throw std::runtime_error("Resume label");
        auto reset=[&]{
            state["slots"]=json::array({"","","","","","",""});
            state["slotsValid"]=json::array({false,false,false,false,false,false,false});
            state["hasCampaign"]=false;state["campaignStamp"]="";state["campaignValid"]=false;
            cardInfo=json{{"enabled",true},{"cards",json::array({json{{"files",json::array()}},json{{"files",json::array()}}})}};
        };
        reset();
        if(latestSave().any()||hasSavedProgress())throw std::runtime_error("Empty profile offered Resume");
        state["slots"][3]="2026-12-20  10:00";state["slotsValid"][3]=true;
        state["slots"][5]="2026-12-21  09:30";state["slotsValid"][5]=true;
        auto pick=latestSave();
        if(pick.slot!=5||pick.campaign||pick.card||pick.stamp!="2026-12-21  09:30")
            throw std::runtime_error("Newest manual slot not selected");
        state["slots"][0]="2026-12-19  08:00";state["slotsValid"][0]=true;
        pick=latestSave();
        if(pick.slot!=0)throw std::runtime_error("Autosave should be preferred over manual slots");
        state["hasCampaign"]=true;state["campaignValid"]=true;state["campaignStamp"]="2026-12-22  22:15";
        pick=latestSave();
        if(!pick.campaign||pick.slot>=0||pick.stamp!="2026-12-22  22:15")
            throw std::runtime_error("Newest campaign backup not selected");
        state["slots"][0]="2026-12-23  01:00";
        pick=latestSave();
        if(pick.slot!=0||pick.campaign)throw std::runtime_error("Autosave should win when newer than campaign");
        state["slotsValid"][0]=false;
        pick=latestSave();
        if(!pick.campaign)throw std::runtime_error("Invalid autosave should fall back to campaign");
        reset();
        cardInfo["cards"][1]["files"].push_back(json{{"name","BISLPS-01787UI"},{"title","London"},{"blocks",2}});
        pick=latestSave();
        if(!pick.card||pick.slot>=0||pick.campaign)throw std::runtime_error("Memory card save not detected");
        cardInfo["enabled"]=false;
        if(latestSave().any())throw std::runtime_error("Disabled memory card offered Resume");
        std::cout<<"PASS home Resume selection (autosave/campaign newest, manual fallback, card)\n";
        if(capture){
            auto snap=[&](const char* name){
                auto* surface=SDL_RenderReadPixels(renderer,nullptr);
                if(!surface)throw std::runtime_error(SDL_GetError());
                std::error_code ec;fs::create_directories("generated",ec);
                SDL_SaveBMP(surface,name);SDL_DestroySurface(surface);
            };
            language="pt-BR";lang=locales.at("pt-BR");localeId="pt-BR";
            state=savedState;
            state["portuguese"]=true;state["english"]=true;state["ready"]=true;state["busy"]=false;
            state["active"]=false;state["ngplus"]=false;
            state["hasCampaign"]=false;state["campaignStamp"]="";state["campaignValid"]=false;
            state["slots"]=json::array({"2026-12-23  21:00","2026-12-21  18:40","","","","",""});
            state["slotsValid"]=json::array({true,true,false,false,false,false,false});
            cardInfo=json{{"enabled",true},{"cards",json::array({json{{"files",json::array()}},json{{"files",json::array()}}})}};
            page="home";lastPage.clear();notice.clear();error.clear();
            menu();
            if(!homeResumeDrawn||!homeNewGameDrawn)
                throw std::runtime_error("Resume button missing with saved progress");
            snap("generated/ui-home-resume-pt-BR.bmp");
            state["slots"]=json::array({"","","","","","",""});
            state["slotsValid"]=json::array({false,false,false,false,false,false,false});
            lastPage.clear();
            menu();
            if(homeResumeDrawn||!homeNewGameDrawn)
                throw std::runtime_error("Resume button shown without saved progress");
            snap("generated/ui-home-new-pt-BR.bmp");
            state=savedState;cardInfo=savedCards;page=savedPage;
            language=savedLanguage;localeId=savedLocaleId;lang=savedLang;
            lastPage.clear();
        }else{
            state=savedState;cardInfo=savedCards;page=savedPage;
            language=savedLanguage;localeId=savedLocaleId;lang=savedLang;
            lastPage.clear();
        }
    }
    void verifyPad(bool returning=false){
        SDL_VirtualJoystickDesc desc;
        SDL_INIT_INTERFACE(&desc);
        desc.type=SDL_JOYSTICK_TYPE_GAMEPAD;
        desc.naxes=SDL_GAMEPAD_AXIS_COUNT;
        desc.nbuttons=SDL_GAMEPAD_BUTTON_COUNT;
        desc.name="London input test";
        auto id=SDL_AttachVirtualJoystick(&desc);
        if(returning){
            pause();menu();menu();
            events(); // Reconnect through the same SDL events as a real pad.
        }else pad=SDL_OpenGamepad(id);
        if(!pad||SDL_GetGamepadID(pad)!=id)throw std::runtime_error("Virtual gamepad unavailable");
        bool oldTouchOn=touchOn;touchOn=true;
        if(touchVisible())throw std::runtime_error("Touch visible with pad");
        auto stick=SDL_GetGamepadJoystick(pad);
        // Exercise real ImGui frames before any mouse or keyboard event.
        auto tick=[&]{SDL_UpdateJoysticks();menu();};
        auto press=[&](SDL_GamepadButton button){
            SDL_SetJoystickVirtualButton(stick,button,true);tick();
            SDL_SetJoystickVirtualButton(stick,button,false);tick();tick();
        };
        tick();tick();
        if(!GetIO().NavVisible)throw std::runtime_error("No initial gamepad focus: "+Str(GetIO().NavActive?"active ":"inactive ")+lastPage+Str(IsAnyItemFocused()?" focused":" unfocused")+Str(IsAnyItemActive()?" activeitem":""));
        if(returning){
            press(SDL_GAMEPAD_BUTTON_SOUTH);
            if(!playing)throw std::runtime_error("Pad Resume failed");
            SDL_DetachVirtualJoystick(id);events();
            if(pad)throw std::runtime_error("Pad removal failed");
            std::cout<<"PASS hotplug, pause and gamepad Resume\n";
            return;
        }
        int steps=hasSavedProgress()?2:1;
        for(auto target:{"import","settings","controls","music","language","chapters","guide","saves","about"}){
#ifdef LONDON_PORTABLE
            if(std::string_view(target)=="import")continue;
#endif
            SDL_SetJoystickVirtualAxis(stick,SDL_GAMEPAD_AXIS_LEFTY,30000);tick();tick();
            SDL_SetJoystickVirtualAxis(stick,SDL_GAMEPAD_AXIS_LEFTY,0);tick();
            for(int i=1;i<steps;i++)press(SDL_GAMEPAD_BUTTON_DPAD_DOWN);
            press(SDL_GAMEPAD_BUTTON_SOUTH);
            if(page!=target)throw std::runtime_error(Str("Pad open failed: ")+target+" ("+page+")");
            if(!GetIO().NavVisible)throw std::runtime_error(Str("No page focus: ")+target);
            if(page=="saves"){
                press(SDL_GAMEPAD_BUTTON_DPAD_DOWN);press(SDL_GAMEPAD_BUTTON_DPAD_DOWN);
                press(SDL_GAMEPAD_BUTTON_SOUTH);
                if(slot!=1)throw std::runtime_error("Pad slot selection failed");
            }
            press(SDL_GAMEPAD_BUTTON_EAST);
            if(page!="home")throw std::runtime_error(Str("Pad Back failed: ")+target);
            ++steps;
        }
        std::cout<<"PASS gamepad-only launcher from boot, A and B on all pages\n";
        SDL_SetJoystickVirtualButton(stick,SDL_GAMEPAD_BUTTON_EAST,true);
        SDL_SetJoystickVirtualAxis(stick,SDL_GAMEPAD_AXIS_LEFTX,-30000);
        SDL_UpdateJoysticks();
        if((input()&0x8020)!=0x8020)throw std::runtime_error("Gamepad mapping failed");
        SDL_SetJoystickVirtualButton(stick,SDL_GAMEPAD_BUTTON_EAST,false);
        SDL_SetJoystickVirtualAxis(stick,SDL_GAMEPAD_AXIS_LEFTX,400);
        SDL_UpdateJoysticks();
        if(input()&0x8020)throw std::runtime_error("Gamepad dead zone failed");
        navArmed=false;
        SDL_SetJoystickVirtualAxis(stick,SDL_GAMEPAD_AXIS_LEFTY,30000);
        SDL_UpdateJoysticks();
        if(navStep()!=ImGuiKey_None)throw std::runtime_error("Unarmed menu movement");
        SDL_SetJoystickVirtualAxis(stick,SDL_GAMEPAD_AXIS_LEFTY,0);
        SDL_UpdateJoysticks();navStep();
        SDL_SetJoystickVirtualButton(stick,SDL_GAMEPAD_BUTTON_DPAD_DOWN,true);
        SDL_UpdateJoysticks();
        if(navStep()!=ImGuiKey_GamepadDpadDown)throw std::runtime_error("Missing menu step");
        for(int i=0;i<90;i++)if(navStep()!=ImGuiKey_None)throw std::runtime_error("Repeated menu movement");
        SDL_CloseGamepad(pad);pad=nullptr;
        if(!touchVisible())throw std::runtime_error("Touch hidden without pad");
        SDL_DetachVirtualJoystick(id);
        touchOn=oldTouchOn;
        std::cout<<"PASS virtual gamepad, dead zone and single-step menu navigation\n";
    }
    void verifyGuide(bool capture){
        json savedLang=lang;
        const Str savedLanguage=language;
        const Str savedLocaleId=localeId;
        const Str savedPage=page;
        const int savedSel=guideSel,savedFilter=guideFilter;
        language="pt-BR";lang=locales.at("pt-BR");localeId="pt-BR";
        for(auto key:{"guide","guideHint","guideSearchHint","guideFilterAll","guideFilterSeen",
                      "guideFilterUnseen","guideFilterDefeated","guideCount","guideEmpty","guideNoMatch",
                      "guideSelect","guideUnseenTitle","guideUnseenHint","guideUnseenShort",
                      "guideStatusDefeated","guideStatusNotDefeated","guideFirstSeen","guideFirstDefeat",
                      "guideStatsTitle","guideStatsLocked","guideHp","guideSp","guideAtk","guideDef",
                      "guideSpd","guideNotAvailable","guideSpriteMissing","guideProfileNote","guideChapterUnknown"})
            if(!locales["pt-BR"].contains(key)||!locales["en-US"].contains(key))
                throw std::runtime_error(Str("Guide locale key: ")+key);
        if(Str(tr("guide"))!="Guia de Londres")throw std::runtime_error("Guide title pt-BR");
        loadGuide();
        int seen=guideData.value("seen",0);
        if(seen>0){
            const json* pick=nullptr;const json* seenOnly=nullptr;
            for(const auto& e:guideData["entries"]){
                if(!e.is_object()||!e.value("seen",false))continue;
                if(!e.value("defeated",false)&&!seenOnly)seenOnly=&e;
                if(e.value("defeated",false)){pick=&e;break;}
            }
            if(!pick)pick=seenOnly;
            if(!pick)throw std::runtime_error("Guide entries unreadable");
            int id=pick->value("id",0);
            int sw=0,sh=0;
            if(pick->contains("sprite")&&(*pick)["sprite"].is_object()){
                sw=(*pick)["sprite"].value("w",0);sh=(*pick)["sprite"].value("h",0);
            }
            if(sw<=0||sh<=0)throw std::runtime_error("Guide entry without sprite");
            if(pick->value("defeated",false)){
                if(!pick->contains("stats")||(*pick)["stats"].value("hp",-1)<0||
                   (*pick)["stats"].value("atk",-1)<0||(*pick)["stats"].value("def",-1)<0)
                    throw std::runtime_error("Guide stats missing after defeat");
            }
            guideSel=id;guideFilter=0;guideSearch[0]=0;
            page="guide";lastPage.clear();menu();menu();
            if(!guideTex||guideTexId!=id)throw std::runtime_error("Guide sprite did not load");
            if(capture){
                auto snap=[&](const char* name){
                    auto* surface=SDL_RenderReadPixels(renderer,nullptr);
                    if(!surface)throw std::runtime_error(SDL_GetError());
                    std::error_code ec;fs::create_directories("generated",ec);
                    SDL_SaveBMP(surface,name);SDL_DestroySurface(surface);
                };
                snap("generated/ui-guide-pt-BR.bmp");
                probeScrollY=childScrollMax;menu();menu();
                snap("generated/ui-guide-detail-pt-BR.bmp");
                probeScrollY=-1;
                std::snprintf(guideSearch,sizeof guideSearch,"a");
                guideFilter=1;menu();menu();snap("generated/ui-guide-seen-pt-BR.bmp");
                guideFilter=3;menu();menu();snap("generated/ui-guide-defeated-pt-BR.bmp");
                std::snprintf(guideSearch,sizeof guideSearch,"x");
                menu();menu();snap("generated/ui-guide-nomatch-pt-BR.bmp");
                guideSearch[0]=0;guideFilter=2;menu();menu();snap("generated/ui-guide-unseen-pt-BR.bmp");
                guideSearch[0]=0;guideFilter=0;menu();menu();
            }
        }else if(capture){
            page="guide";lastPage.clear();menu();menu();
            auto* surface=SDL_RenderReadPixels(renderer,nullptr);
            if(surface){
                std::error_code ec;fs::create_directories("generated",ec);
                SDL_SaveBMP(surface,"generated/ui-guide-empty-pt-BR.bmp");SDL_DestroySurface(surface);
            }
        }
        page=savedPage;lastPage.clear();
        guideSel=savedSel;guideFilter=savedFilter;
        language=savedLanguage;localeId=savedLocaleId;lang=std::move(savedLang);
        std::cout<<"PASS London Guide page ("<<seen<<" entries in profile)\n";
    }
    void verifyCoverage(){
        auto sample=json::parse(R"({
          "schema":"london-ptbr-coverage-v1",
          "groups":{
            "dialogos":{"ids":4,"translated_ids":3,"conflict_ids":0,"percent":75.0},
            "menus-ui":{"ids":0,"translated_ids":0,"conflict_ids":0,"percent":0.0},
            "itens-habilidades":{"ids":0,"translated_ids":0,"conflict_ids":0,"percent":0.0},
            "imagens-cenas":{"ids":2,"inspection":true}
          },
          "overall_text":{"ids":4,"translated_ids":3,"conflict_ids":0,"percent":75.0}
        })");
        PtCoverage parsed=parsePtCoverage(sample);
        if(!parsed.valid || parsed.percent!=75 || parsed.dialogues.percent!=75 ||
           parsed.textIds!=4 || parsed.textTranslated!=3 || parsed.scenes!=2)
            throw std::runtime_error("Coverage parser");
        auto badSchema=json::parse(R"({"schema":"other"})");
        if(parsePtCoverage(badSchema).valid)throw std::runtime_error("Coverage schema validation");
        auto mismatch=sample;
        mismatch["overall_text"]["translated_ids"]=4;
        if(parsePtCoverage(mismatch).valid)throw std::runtime_error("Coverage totals validation");
        auto missingGroup=sample;
        missingGroup["groups"].erase("itens-habilidades");
        if(parsePtCoverage(missingGroup).valid)throw std::runtime_error("Coverage group validation");
        if(loadPtCoverage("translations/pt-BR/__missing_coverage__.json").valid)
            throw std::runtime_error("Coverage missing-file fallback");
        PtCoverage saved=coverage;
        coverage=PtCoverage{};
        if(ptCoverageLabel()!="Português (Brasil)")
            throw std::runtime_error("Coverage fallback label");
        coverage=parsed;
        if(ptCoverageLabel()!="Português (Brasil) — 75%")
            throw std::runtime_error("Coverage label");
        coverage=saved;
        for(auto& [id,item]:locales)for(auto key:{"ptDemoHint","aiTranslationNotice","ptCoverageTitle",
            "ptCoverageCount","ptCoverageHint","ptCoverageGroupDialogues",
            "ptCoverageGroupMenus","ptCoverageGroupItems","ptCoverageGroupScenes",
            "ptCoverageScenesNote"}){
            if(!item.contains(key) || !item[key].is_string() || item[key].get_ref<const Str&>().empty())
                throw std::runtime_error("Missing locale key "+Str(key)+" in "+id);
        }
        if(locales.at("pt-BR")["aiTranslationNotice"]!=
           "A tradução para português do Brasil foi feita por inteligência artificial (IA).")
            throw std::runtime_error("pt-BR AI translation notice text");
        if(state.value("ptCount",0)>0){
            if(!coverage.valid)throw std::runtime_error("Missing pt-BR coverage data in package");
            std::cout<<"PASS pt-BR coverage "<<coverage.textTranslated<<"/"<<coverage.textIds
                     <<" text IDs ("<<coverage.percent<<"%): "<<coverage.dialogues.percent
                     <<"% dialogues, "<<coverage.menus.percent<<"% menus, "
                     <<coverage.items.percent<<"% items, "<<coverage.scenes
                     <<" scene resources in review; fallback and locale keys OK\n";
        }else{
            std::cout<<"PASS pt-BR coverage parser, fallback label and locale keys\n";
        }
    }
    void verifyAudio(){
        const Str savedPage=page;
        const json savedLang=lang;
        const auto savedDevice=device;
        const bool savedEnhanced=enhancedAudio;
        const int savedGame=gameVolume,savedMusic=musicVolume;
        if(locales.size()!=10)throw std::runtime_error("Expected ten launcher locales");
        for(const auto& [id,dict]:locales)
            for(const auto* key:{"audioGameVolume","audioPlayerVolume","audioEnhanced","audioEnhancedHint"})
                if(dict.value(key,Str{}).empty())throw std::runtime_error(id+": missing "+key);
        SDL_AudioSpec format{};
        for(bool enhanced:{false,true}){
            enhancedAudio=enhanced;
            audio(savedDevice);
            if(!sound||!SDL_GetAudioStreamFormat(sound,&format,nullptr)||
               format.freq!=(enhanced?48000:44100)||format.format!=(enhanced?SDL_AUDIO_F32:SDL_AUDIO_S16))
                throw std::runtime_error("Wrong audio output format");
            // Pause the consumer to count precisely what was submitted.
            SDL_PauseAudioStreamDevice(sound);
            pcm.fill(0);
            queueAudio(london::audio::tickFrames,100,true);
            const int prime=enhanced?audioPrimeFrames*2*int(sizeof(float)):audioBlockBytes();
            if(SDL_GetAudioStreamQueued(sound)!=audioBlockBytes()+prime)
                throw std::runtime_error("Unexpected audio priming size");
        }
        gameVolume=67;musicVolume=45;store();
        if(!command("init")||state["config"]["enhancedAudio"]!=true||
           state["config"]["gameVolume"]!=67||state["config"]["musicVolume"]!=45)
            throw std::runtime_error("Audio settings did not persist");
        page="settings";probeTab=1;lastPage.clear();
        fs::create_directories("generated");
        for(const auto* id:{"pt-BR","en-US","ja-JP"}){
            lang=locales.at(id);
            menu();menu();
            auto* surface=SDL_RenderReadPixels(renderer,nullptr);
            if(!surface)throw std::runtime_error(SDL_GetError());
            const bool saved=SDL_SaveBMP(surface,(Str("generated/ui-audio-")+id+".bmp").c_str());
            SDL_DestroySurface(surface);
            if(!saved)throw std::runtime_error(SDL_GetError());
        }
        probeTab=-1;page=savedPage;lang=savedLang;lastPage.clear();
        enhancedAudio=savedEnhanced;gameVolume=savedGame;musicVolume=savedMusic;
        audio(savedDevice);store();
        std::cout<<"PASS audio modes, queue priming, separate volumes and ten locales\n";
    }
    void verifyBattleSpeed(){
        const json savedLang=lang;
        const Str savedPage=page;
        const int savedSpeed=battleSpeed,savedTab=probeTab;
        const bool savedAuto=autobattle;
        if(locales.size()!=10)throw std::runtime_error("Expected ten launcher locales");
        for(const auto& [id,dict]:locales)
            for(const auto* key:{"battleSpeed","battleNormal","battleInstant","battleSpeedHint","autobattle","autobattleHint"})
                if(dict.value(key,Str{}).empty())throw std::runtime_error(id+": missing "+key);
        // Persistence of every battle speed and the autobattle toggle.
        for(int speed=0;speed<=3;++speed)for(int on=0;on<=1;++on){
            battleSpeed=speed;autobattle=on!=0;store();
            if(!command("init")||state["config"].value("battleSpeed",-1)!=speed||
               state["config"].value("autobattle",on==0)!=bool(on))
                throw std::runtime_error("Battle speed settings persistence");
        }
        // Absent keys keep the faithful defaults (normal speed, no autobattle).
        {
            cfg.erase("battleSpeed");cfg.erase("autobattle");
            if(!command("settings",cfg.dump()))throw std::runtime_error(error);
            if(!command("init"))throw std::runtime_error(error);
            cfg=state["config"];
            if(cfg.contains("battleSpeed")||cfg.contains("autobattle"))
                throw std::runtime_error("Battle speed absent keys");
            loadBattleOptions(cfg);
            if(battleSpeed!=0||autobattle)throw std::runtime_error("Battle speed defaults");
        }
        battleSpeed=savedSpeed;autobattle=savedAuto;store();
        if(!command("init")||state["config"].value("battleSpeed",-1)!=savedSpeed||
           state["config"].value("autobattle",false)!=savedAuto)
            throw std::runtime_error("Battle speed restore");
        page="settings";probeTab=2;lastPage.clear();
        fs::create_directories("generated");
        for(const auto* id:{"pt-BR","en-US","ja-JP"}){
            lang=locales.at(id);
            menu();menu();
            auto* surface=SDL_RenderReadPixels(renderer,nullptr);
            if(!surface)throw std::runtime_error(SDL_GetError());
            const bool saved=SDL_SaveBMP(surface,(Str("generated/ui-gameplay-")+id+".bmp").c_str());
            SDL_DestroySurface(surface);
            if(!saved)throw std::runtime_error(SDL_GetError());
        }
        probeTab=savedTab;page=savedPage;lang=savedLang;lastPage.clear();
        battleSpeed=savedSpeed;autobattle=savedAuto;store();
        std::cout<<"PASS battle speed and autobattle options, ten locales and persistence\n";
    }
    void verifyWidgetIds(){
        auto& io=GetIO();
        const bool previousDebug=io.ConfigDebugHighlightIdConflicts;
        io.ConfigDebugHighlightIdConflicts=true;
        const Str savedPage=page,savedLanguage=language;
        const json savedState=state,savedLang=lang;
        const ImVec2 savedHover=probeHover,savedPos=childPos,savedSize=childSize;
        const float savedScroll=probeScrollY,savedChildMax=childScrollMax;
        const int savedTab=probeTab;
        int probes=0,views=0;
        auto check=[&](const Str& where,float x,float y,float scroll){
            ImGuiContext* g=GetCurrentContext();
            if(g->HoveredIdPreviousFrameItemCount<=1)return;
            char msg[256];
            std::snprintf(msg,sizeof msg,
                "ImGui ID conflict on %s at (%.0f, %.0f) scroll %.0f: ID 0x%08X used by %d visible items",
                where.c_str(),x,y,scroll,g->HoveredIdPreviousFrame,g->HoveredIdPreviousFrameItemCount);
            throw std::runtime_error(msg);
        };
        try{
            struct Pass{const char* page;int tab;};
            std::vector<Pass> passes;
            for(auto name:{"home","import","settings","controls","music","language","chapters","guide","saves","about"}){
#ifdef LONDON_PORTABLE
                if(std::string_view(name)=="import")continue;
#endif
                if(std::string_view(name)=="settings"){
                    for(int tab=0;tab<4;++tab)passes.push_back({name,tab});
                }else passes.push_back({name,-1});
            }
            for(const auto& pass:passes){
                const Str where=pass.tab>=0?Str(pass.page)+"/tab"+std::to_string(pass.tab):Str(pass.page);
                page=pass.page;probeTab=pass.tab;
                probeHover={1.f,1.f};probeScrollY=-1;
                lastPage.clear();
                menu();menu();
                std::vector<float> offsets{0.f};
                if(childScrollMax>1.f){
                    const float view=std::max(80.f,childSize.y-40.f);
                    offsets.push_back(childScrollMax);
                    for(float s=view*0.55f;s<childScrollMax-1.f;s+=view*0.55f)offsets.push_back(s);
                    std::sort(offsets.begin(),offsets.end());
                    offsets.erase(std::unique(offsets.begin(),offsets.end()),offsets.end());
                }
                for(float scroll:offsets){
                    probeHover={1.f,1.f};
                    probeScrollY=scroll;
                    menu();menu();
                    const float x0=childPos.x+10.f,x1=childPos.x+childSize.x-18.f;
                    const float y0=childPos.y+6.f,y1=childPos.y+childSize.y-8.f;
                    if(x1<=x0||y1<=y0)continue;
                    // The conflict counter for the ID hovered in frame N is
                    // consumed by frame N+1, so one frame per sample is enough.
                    const Str* pending=nullptr;
                    float pendingX=0,pendingY=0,pendingScroll=0;
                    auto sample=[&](float x,float y){
                        probeHover={x,y};
                        menu();
                        if(pending)check(*pending,pendingX,pendingY,pendingScroll);
                        pending=&where;pendingX=x;pendingY=y;pendingScroll=scroll;
                        ++probes;
                    };
                    for(float f:{0.02f,0.16f,0.30f,0.44f,0.58f,0.72f,0.86f}){
                        const float x=x0+(x1-x0)*f;
                        for(float y=y0;y<=y1;y+=12.f)sample(x,y);
                    }
                    probeHover={1.f,1.f};
                    menu();
                    check(*pending,pendingX,pendingY,pendingScroll);
                    pending=nullptr;
                    ++views;
                }
                // Leave the page at the top for later checks.
                probeHover={1.f,1.f};probeScrollY=0.f;lastPage.clear();
                menu();menu();
            }
            // Evidence capture: Japanese UI with the locale list at the bottom
            // and no hover, so the page can be inspected without a popup.
            page="language";probeTab=-1;lastPage.clear();
            language="ja-JP";lang=locales.at("ja-JP");
            probeHover={1.f,1.f};probeScrollY=-1;
            menu();menu();
            probeScrollY=childScrollMax+1.f;
            menu();
            probeHover={-1,-1};
            menu();
            if(auto* surface=SDL_RenderReadPixels(renderer,nullptr)){
                std::error_code ec;
                fs::create_directories("generated",ec);
                SDL_SaveBMP(surface,"generated/ui-language-ja-JP.bmp");
                SDL_DestroySurface(surface);
            }
            probeHover={1.f,1.f};probeScrollY=0.f;lastPage.clear();
            menu();menu();
            page="settings";probeTab=0;probeHover={1.f,1.f};probeScrollY=0.f;lastPage.clear();
            menu();menu();
            if(GetCurrentContext()->DebugDrawIdConflictsId!=0)
                throw std::runtime_error("ImGui ID conflict popup active after launcher sweep");
        }catch(...){
            probeHover={-1,-1};probeScrollY=-1;probeTab=-1;
            page=savedPage;language=savedLanguage;lang=savedLang;state=savedState;
            lastPage.clear();io.ConfigDebugHighlightIdConflicts=previousDebug;
            throw;
        }
        probeHover=savedHover;probeScrollY=savedScroll;probeTab=savedTab;
        childPos=savedPos;childSize=savedSize;childScrollMax=savedChildMax;
        page=savedPage;language=savedLanguage;lang=savedLang;state=savedState;
        lastPage.clear();io.ConfigDebugHighlightIdConflicts=previousDebug;
        std::cout<<"PASS launcher widget IDs unique across "<<views
                 <<" page views ("<<probes<<" hover probes, no conflict popup)\n";
    }
    static bool heroColors(SDL_Surface* frame,const Str& party){
        // Check the rendered dial, not the source texture: a saved party can
        // replace the default protagonist with the roster in party order. The
        // protagonist shows the traced field palette: slate-blue cap, orange
        // fringe, purple coat and yellow trousers; HRN and AIB keep their own
        // palette so the party members are confirmed on the dial too.
        int cap=0,fringe=0,coat=0,trousers=0,hrn=0,aib=0;
        for(int y=frame->h/4;y<frame->h*3/4;y++)for(int x=0;x<frame->w/3;x++){
            Uint8 r,g,b,a;
            if(!SDL_ReadSurfacePixel(frame,x,y,&r,&g,&b,&a))return false;
            if((r==98&&g==131&&b==139)||(r==57&&g==90&&b==139))++cap;
            if(r==205&&g==65&&b==41)++fringe;
            if(r==123&&g==65&&b==106)++coat;
            if(r==255&&g==230&&b==123)++trousers;
            if(r==106&&g==57&&b==164)++hrn;
            if(r==90&&g==41&&b==16)++aib;
        }
        return cap>=16 && fringe>=6 && coat>=10 && trousers>=10 &&
            (party.find('1')==Str::npos||hrn>=16) && (party.find('2')==Str::npos||aib>=16);
    }
    // Frame pacing. The game clock is a fixed 60 Hz grid (idle menus 30 Hz
    // with "eco"), so recorded input and replay never depend on the display.
    // The low-latency option only moves work inside that grid:
    //  * menus wake the idle wait as soon as an input event is queued, so the
    //    response frame is drawn immediately instead of at the next slot;
    //  * when SDL_RenderPresent blocks on a display refresh that is a multiple
    //    of 60 Hz (vsync), the gameplay tick starts late enough that present
    //    is queued just before the next vblank: input is sampled as late as
    //    possible and the frame shows at that refresh instead of one later.
    struct FrameClock {
        static constexpr Uint64 tick=1000000000ull/60;
        static constexpr Uint64 idle=1000000000ull/30;
        Uint64 next=0;
        Uint64 busy[16]{};      // frame start -> present call
        int busyN=0,busyI=0;
        int blocked=0;          // consecutive presents blocked on a refresh
        bool late=false;        // vsync block detected: late ticks are safe
        bool wasLate=false;
        void reset(){next=SDL_GetTicksNS();busyN=busyI=blocked=0;late=false;wasLate=false;}
        void observe(Uint64 frameStart,Uint64 presentCall,Uint64 presentReturn){
            busy[busyI]=presentCall-frameStart;busyI=(busyI+1)%16;
            if(busyN<16)++busyN;
            if(presentReturn-presentCall>=1000000ull){if(blocked<1000)++blocked;}
            else blocked=0;
            late=blocked>=8;
        }
        // Time to keep free before the predicted vblank for the next frame:
        // the slowest recent frame plus a margin, capped so the sample point
        // still stays as late as possible.
        Uint64 lead(Uint64 period)const{
            Uint64 high=0;
            for(int i=0;i<busyN;i++)if(busy[i]>high)high=busy[i];
            Uint64 value=high+1500000ull;
            if(value<3000000ull)value=3000000ull;
            if(value>12000000ull)value=12000000ull;
            if(value+1500000ull>period)value=period>3000000ull?period-1500000ull:period/2;
            return value;
        }
        // Deadline for the next frame; call right after present returned.
        // allowLate is false for menus and for displays that are not paced by
        // a 60 Hz-multiple refresh. early marks a frame woken by an input
        // event inside the wait: it must not push the scheduled slot.
        Uint64 frameDeadline(Uint64 presentReturn,Uint64 period,bool allowLate,bool early){
            if(allowLate && late){
                Uint64 deadline=presentReturn+period-lead(period);
                if(deadline<presentReturn)deadline=presentReturn;
                wasLate=true;
                return next=deadline;
            }
            if(wasLate){wasLate=false;next=presentReturn;}
            if(!early)next+=period;
            Uint64 deadline=next;
            if(deadline<presentReturn && presentReturn-deadline>33333334ull)next=deadline=presentReturn;
            return deadline;
        }
        // Menu wait: return as soon as any SDL event is queued (a key, button,
        // mouse move or window event) and leave it queued for events().
        static bool waitInput(Uint64 deadline){
            for(;;){
                Uint64 now=SDL_GetTicksNS();
                if(now>=deadline)return false;
                SDL_PumpEvents();
                if(SDL_HasEvents(SDL_EVENT_FIRST,SDL_EVENT_LAST))return true;
                Uint64 remain=deadline-SDL_GetTicksNS();
                if(remain>2000000ull)remain=2000000ull;
                if(remain)SDL_DelayNS(remain);
            }
        }
    };
    // A 60 Hz tick can only land on vblanks when the refresh is a multiple of
    // 60 Hz (60, 120, 180, 240...). Other panels (144, 165, 75 Hz) keep the
    // plain grid so the clock never quantises to their refresh.
    bool displayVblank60()const{
#ifndef __ANDROID__
        const SDL_DisplayMode* mode=SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(win));
        if(!mode)return false;
        double hz=mode->refresh_rate_denominator>0
            ?double(mode->refresh_rate_numerator)/double(mode->refresh_rate_denominator)
            :double(mode->refresh_rate);
        if(hz<30)return false;
        return std::abs(hz-std::round(hz/60.0)*60.0)<0.75;
#else
        return false;
#endif
    }
    void verifyLatency(){
        // 1. Plain grid: 60 Hz frames and 30 Hz eco slots never drift, whatever
        //    the display does (present returns instantly or blocks).
        FrameClock grid;grid.reset();grid.next=0;
        Uint64 start=0;
        for(int i=0;i<180;i++){
            const Uint64 presentReturn=start+4000000ull+(i%3)*1000000ull;
            start=grid.frameDeadline(presentReturn,FrameClock::tick,false,false);
        }
        if(start!=180*FrameClock::tick)throw std::runtime_error("Frame clock drift");
        FrameClock ecoClock;ecoClock.reset();ecoClock.next=0;
        start=0;
        for(int i=0;i<90;i++)start=ecoClock.frameDeadline(start+2000000ull,FrameClock::idle,false,false);
        if(start!=90*FrameClock::idle)throw std::runtime_error("Menu clock drift");
        // An early menu frame must not push the scheduled slot.
        FrameClock menuClock;menuClock.reset();menuClock.next=0;
        Uint64 slot=menuClock.frameDeadline(2000000ull,FrameClock::idle,false,false);
        if(slot!=FrameClock::idle)throw std::runtime_error("Menu slot");
        Uint64 after=menuClock.frameDeadline(slot-20000000ull,FrameClock::idle,false,true);
        if(after!=slot)throw std::runtime_error("Early frame moved the schedule");
        // 2. Model a 60 Hz display: present blocks to the next vblank and the
        //    frame is shown there. Compare displayed latency of a press in the
        //    middle of each frame (average and worst case) with late ticks.
        auto simulated=[&](bool allowLate,double& mean,double& worst){
            FrameClock c;c.reset();c.next=0;
            const Uint64 work=5000000ull;
            Uint64 frameStart=0,prevStart=0,settledGap=0;
            mean=worst=0;int counts=0;
            for(int i=0;i<600;i++){
                const Uint64 presentCall=frameStart+work;
                const Uint64 vblank=((presentCall/FrameClock::tick)+1)*FrameClock::tick;
                c.observe(frameStart,presentCall,vblank);
                const Uint64 next=c.frameDeadline(vblank,FrameClock::tick,allowLate,false);
                if(i>=300){
                    // Presses inside the interval sampled at frameStart; the
                    // frame they change is displayed at this frame's vblank.
                    for(int k=1;k<8;k++){
                        const Uint64 press=prevStart+(frameStart-prevStart)*Uint64(k)/8;
                        const double lat=double(vblank-press)/1e6;
                        mean+=lat;worst=std::max(worst,lat);counts++;
                    }
                    settledGap=vblank-frameStart;
                }
                prevStart=frameStart;frameStart=next;
            }
            mean/=std::max(1,counts);
            if(!allowLate)return;
            if(!c.late)throw std::runtime_error("Late ticks not engaged");
            // Sampling happens `lead` before the refresh the frame lands on,
            // never a whole frame, and the frame is queued before the vblank.
            if(settledGap>c.lead(FrameClock::tick)+1000000ull||
               settledGap+work>FrameClock::tick)
                throw std::runtime_error("Late tick missed the vblank");
        };
        double legacyMean=0,legacyWorst=0,lateMean=0,lateWorst=0;
        simulated(false,legacyMean,legacyWorst);
        simulated(true,lateMean,lateWorst);
        if(!(lateMean+3.0<legacyMean)||!(lateWorst+3.0<legacyWorst))
            throw std::runtime_error("Late ticks did not cut displayed latency");
        // 3. Menu wait wakes on a queued key before its deadline and leaves
        //    the event for events().
        SDL_Event key{};
        key.type=SDL_EVENT_KEY_DOWN;
        key.key.scancode=SDL_SCANCODE_F13;key.key.key=SDLK_F13;key.key.down=true;
        key.key.windowID=SDL_GetWindowID(win);
        SDL_PushEvent(&key);
        const Uint64 wakeAt=SDL_GetTicksNS();
        const bool woke=FrameClock::waitInput(wakeAt+100000000ull);
        const double wakeMs=double(SDL_GetTicksNS()-wakeAt)/1e6;
        if(!woke||wakeMs>25||!SDL_HasEvent(SDL_EVENT_KEY_DOWN))
            throw std::runtime_error("Menu input wake");
        SDL_Event drain;
        while(SDL_PollEvent(&drain)){}
        if(FrameClock::waitInput(SDL_GetTicksNS()+12000000ull))
            throw std::runtime_error("Menu wait without input");
        // 4. Option persistence.
        const bool saved=lowLatency;
        lowLatency=false;store();
        if(!command("init")||state["config"].value("lowLatency",true)!=false)
            throw std::runtime_error("Low latency option persistence");
        lowLatency=saved;store();
        std::cout<<"PASS input latency: frame grid, early menu wake, late vsync ticks "
                 <<"(60 Hz model mean "<<legacyMean<<" -> "<<lateMean<<" ms, worst "
                 <<legacyWorst<<" -> "<<lateWorst<<" ms) and option persistence\n";
    }
    void verify60fps(){
        using namespace london60;
        auto px=[](int x,int y,int c)->unsigned char{
            uint32_t v=uint32_t(x)*73856093u ^ uint32_t(y)*19349663u ^ uint32_t(c+1)*83492791u;
            v^=v>>13; v*=0x5bd1e995u; v^=v>>15;
            return static_cast<unsigned char>(v>>24);
        };
        auto makeFrame=[&](int w,int dx,int dy){
            std::vector<unsigned char> f(size_t(w)*240*3);
            for(int y=0;y<240;y++)for(int x=0;x<w;x++){
                const int sx=std::clamp(x-dx,0,w-1), sy=std::clamp(y-dy,0,239);
                unsigned char* p=&f[(size_t(y)*w+size_t(x))*3];
                for(int c=0;c<3;c++)p[c]=px(sx,sy,c);
            }
            return f;
        };
        constexpr int w=320;
        auto A=makeFrame(w,0,0);
        struct Vec{int dx,dy;};
        for(Vec v: {Vec{4,0},Vec{-1,0},Vec{0,3},Vec{0,-1},Vec{3,2}}){
            auto B=makeFrame(w,v.dx,v.dy);
            Smooth60 d; Motion m=d.detect(A.data(),B.data(),w);
            if(!m.ok || m.dx!=v.dx || m.dy!=v.dy || m.best>10)
                throw std::runtime_error("60 fps pan detect ("+std::to_string(v.dx)+","+
                    std::to_string(v.dy)+") got ("+std::to_string(m.dx)+","+std::to_string(m.dy)+") ok="+
                    std::to_string(m.ok)+" best="+std::to_string(m.best));
        }
        {
            Smooth60 d; Motion m=d.detect(A.data(),A.data(),w);
            if(m.ok)throw std::runtime_error("60 fps static frame treated as pan");
            auto noise=makeFrame(w,0,0);
            for(size_t i=0;i<noise.size();i++)noise[i]=px(int(i)*7,int(i/7),int(i));
            m=d.detect(A.data(),noise.data(),w);
            if(m.ok)throw std::runtime_error("60 fps scene cut treated as pan");
        }
        // 30 Hz cadence A A B B C C -> shown A A mid(A,B) B mid(B,C) C.
        const auto rawA=A;
        auto B=makeFrame(w,4,0), C=makeFrame(w,8,0);
        {
            Smooth60 s; s.prepare(w);
            std::vector<std::vector<unsigned char>> out;
            const unsigned char* frames[6]={A.data(),A.data(),B.data(),B.data(),C.data(),C.data()};
            for(auto* f:frames){
                const unsigned char* o=s.push(f,w);
                out.emplace_back(o,o+size_t(w)*240*3);
            }
            if(A!=rawA)throw std::runtime_error("60 fps push mutated host RGB");
            if(out[0]!=A || out[1]!=A || out[3]!=B || out[5]!=C)
                throw std::runtime_error("60 fps real frames out of place");
            if(out[2]==A || out[2]==B || out[4]==B || out[4]==C)
                throw std::runtime_error("60 fps midpoint missing");
            const std::vector<unsigned char> midAB=makeFrame(w,2,0), midBC=makeFrame(w,6,0);
            for(int y=0;y<240;y++)for(int x=2;x<w-2;x++)
                if(memcmp(&out[2][(size_t(y)*w+x)*3],&midAB[(size_t(y)*w+x)*3],3))
                    throw std::runtime_error("60 fps midpoint pixels");
            for(int y=0;y<240;y++)for(int x=6;x<w-6;x++)
                if(memcmp(&out[4][(size_t(y)*w+x)*3],&midBC[(size_t(y)*w+x)*3],3))
                    throw std::runtime_error("60 fps second midpoint pixels");
        }
        // Static scene: output is the raw stream.
        {
            Smooth60 s; s.prepare(w);
            for(int i=0;i<4;i++){
                const unsigned char* o=s.push(A.data(),w);
                if(o!=A.data() && memcmp(o,A.data(),size_t(w)*240*3))
                    throw std::runtime_error("60 fps static frame changed");
            }
        }
        // Native 60 Hz stream (a new picture every tick) is never blended or delayed.
        {
            std::vector<std::vector<unsigned char>> f;
            for(int i=0;i<4;i++)f.push_back(makeFrame(w,i*2,0));
            Smooth60 s; s.prepare(w);
            for(int i=0;i<4;i++){
                const unsigned char* o=s.push(f[i].data(),w);
                if(memcmp(o,f[i].data(),size_t(w)*240*3))
                    throw std::runtime_error("60 fps native 60 Hz stream changed");
            }
        }
        // 15 Hz cadence (four ticks per picture) keeps passthrough without lag.
        {
            Smooth60 s; s.prepare(w);
            const unsigned char* frames[8]={A.data(),A.data(),A.data(),A.data(),
                                            B.data(),B.data(),B.data(),B.data()};
            for(int i=0;i<8;i++){
                const unsigned char* o=s.push(frames[i],w);
                if(memcmp(o,frames[i],size_t(w)*240*3))
                    throw std::runtime_error("60 fps 15 Hz cadence changed");
            }
        }
        // Widescreen frames (560 px) use the same path.
        {
            constexpr int wide=560;
            auto WA=makeFrame(wide,0,0), WB=makeFrame(wide,4,0);
            Smooth60 s; s.prepare(wide);
            const unsigned char* f[4]={WA.data(),WA.data(),WB.data(),WB.data()};
            const unsigned char* o0=s.push(f[0],wide);
            const unsigned char* o1=s.push(f[1],wide);
            const unsigned char* o2=s.push(f[2],wide);
            // Smooth60::push returns its shared internal output buffer; copy
            // the midpoint before the next push overwrites it.
            const std::vector<unsigned char> mid(o2,o2+size_t(wide)*240*3);
            const unsigned char* o3=s.push(f[3],wide);
            if(memcmp(o0,WA.data(),size_t(wide)*240*3)||memcmp(o1,WA.data(),size_t(wide)*240*3)||
               memcmp(o3,WB.data(),size_t(wide)*240*3)||
               mid==WA||mid==WB)
                throw std::runtime_error("60 fps widescreen interpolation");
            const std::vector<unsigned char> expect=makeFrame(wide,2,0);
            for(int y=0;y<240;y++)for(int x=2;x<wide-2;x++)
                if(memcmp(&mid[(size_t(y)*wide+x)*3],&expect[(size_t(y)*wide+x)*3],3))
                    throw std::runtime_error("60 fps widescreen midpoint pixels");
        }
        // Option persistence (default off, stored in launcher.json).
        {
            const bool saved=fps60;
            fps60=true;store();
            if(!command("init")||state["config"].value("fps60",false)!=true)
                throw std::runtime_error("60 fps option persistence on");
            fps60=false;store();
            if(!command("init")||state["config"].value("fps60",true)!=false)
                throw std::runtime_error("60 fps option persistence off");
            fps60=saved;store();
            if(!command("init")||state["config"].value("fps60",false)!=saved)
                throw std::runtime_error("60 fps option persistence restore");
        }
        std::cout<<"PASS 60 fps interpolation: pan detect, midpoint, cadence passthrough, "
                   "widescreen and option persistence\n";
    }
    void run(bool smoke){
        smokeRun=smoke;
        if(smoke){
#ifndef __ANDROID__
            if(!cover||std::find(cast.begin(),cast.end(),nullptr)!=cast.end())throw std::runtime_error("Missing launcher artwork");
            if(!memberArtOk())throw std::runtime_error("Embedded member art");
            // The embedded fallback must be pixel-identical to what the disc
            // extraction hands the dial once the runtime exists.
            for(int id=0;id<4;id++){
                std::vector<unsigned char> disc(40*64*4), embedded(40*64*4);
                if(host("art",("member"+std::to_string(id)).c_str(),0,disc.data(),nullptr,output)!=0)
                    throw std::runtime_error("Disc member art "+std::to_string(id));
                memberSprite(embedded.data(),id);
                if(disc!=embedded)throw std::runtime_error("Embedded member art differs from disc "+std::to_string(id));
            }
            std::cout<<"PASS original TIM title, party art and embedded protagonist\n";
#endif
            if(viewWidth(4,1920,1080)!=427 || viewWidth(4,1920,1200)!=384 ||
               viewWidth(4,2520,1080)!=560 || viewWidth(4,400,900)!=320)
                throw std::runtime_error("Adaptive aspect");
            verifyPad();
            verifyControls();
            verifyChapterUi(true);
            verifySaves(true);
            verifyNgplus();
            verifyResume(true);
            verifyCoverage();
            verifyWidgetIds();
            verifyGuide(false);
            if(state.value("ptCount",0)>0){
                Str previous=state.value("portuguese",false)?"pt-BR":state["english"].get<bool>()?"en":"ja";
                if(!command("edition","pt-BR")||!state.value("portuguese",false)||!state["english"].get<bool>())
                    throw std::runtime_error("pt-BR selection");
                std::cout<<"ptCount="<<state.value("ptCount",0)<<"\n";
                auto snapshot=[&](const char* name){
                    auto* surface=SDL_RenderReadPixels(renderer,nullptr);
                    if(!surface)throw std::runtime_error(SDL_GetError());
                    std::error_code ec;
                    fs::create_directories("generated",ec);
                    SDL_SaveBMP(surface,name);
                    SDL_DestroySurface(surface);
                };
                page="language";menu();
                if(!aiNoticeShown)throw std::runtime_error("Missing pt-BR AI translation notice");
                snapshot("generated/ui-language-pt-BR.bmp");
                page="home";menu();snapshot("generated/ui-home-pt-BR.bmp");
                verifyGuide(true);
                if(!command("edition","ja")||state.value("portuguese",false)||!command("edition",previous))
                    throw std::runtime_error("Language restore");
                std::cout<<"PASS partial pt-BR selection and return to Japanese\n";
            }
            verifyModes();verifyDisplay();verifyTouch();verifyLatency();
            verifyAudio();verifyBattleSpeed();verifyMusic();verify60fps();page="home";
            for(int bonus=0;bonus<=3;++bonus)for(int rate=0;rate<=2;++rate){
                xpBonus=bonus;encounterRate=rate;store();
                if(!command("init")||state["config"]["xpBonus"]!=bonus||state["config"]["encounterRate"]!=rate)
                    throw std::runtime_error("Gameplay settings persistence");
            }
            xpBonus=encounterRate=0;
            debugSurvival=true;store();
            if(!command("init")||state["config"]["debugSurvival"]!=true)throw std::runtime_error("Debug settings");
            debugSurvival=false;store();
            if(!command("init")||state["config"]["debugSurvival"]!=false)throw std::runtime_error("Debug reset");
            std::cout<<"PASS Debugging toggle persistence\n";
            std::cout<<"PASS gameplay settings persistence\n";
            volume=63;
            store();
            page="settings";menu();menu();
            auto manual=picture();
            for(int i=0;i<3;i++){
                int up=2*(i+1);
                menu(up);menu(up+1);menu(up);menu();
                if(viewMode!=std::array{Classic,Modern,Manual}[i])
                    throw std::runtime_error("Quick setup button "+std::to_string(i));
            }
            if(picture()!=manual)throw std::runtime_error("Custom view lost");
            std::cout<<"PASS quick setup buttons and manual restore\n";
            page="home";menu();menu();
            int click=8;
            for(auto target:{"import","settings","controls","music","language","chapters","guide","saves","about"}){
#ifdef LONDON_PORTABLE
                if(std::string_view(target)=="import")continue;
#endif
                menu(click);menu(click+1);menu(click);
                if(page!=target)throw std::runtime_error(Str("Open failed: ")+target);
                click+=2;
                menu();menu(0);menu(1);menu(0);
                if(page!="home" || !running)throw std::runtime_error(Str("Back failed: ")+target);
                menu();menu();
                if(quitFocused||!running)throw std::runtime_error("Focus jumped to Quit");
            }
            if(!command("init") || state["config"]["volume"]!=63)
                throw std::runtime_error("Settings did not persist");
            std::cout<<"PASS clicks and Back on seven menus without focusing Quit, saved volume\n";
        }
        FrameClock clock;
        clock.reset();
        if(smoke)refreshStatus();
        bool early=false;
        for(int n=0;running;n++){
            const Uint64 frameStart=SDL_GetTicksNS();
            events();
            SDL_SetRenderDrawColor(renderer,0,0,0,255);
            SDL_RenderClear(renderer);
            if(smoke){
#ifndef __ANDROID__
                if(n==1)roster="012";
                if(n==2)roster="3";
                if(n==3)roster.clear();
                if(n==6)roster="0";
#endif
                if(n<6)page=std::array{"home","settings","language","controls","saves","import"}[n];
                if(n==6){
                    page="about";
                    if(!command("toggle","pt-BR") || !command("toggle","pt-BR"))throw std::runtime_error(error);
                    store();
                }
                if(n==7 && !start(false,0))throw std::runtime_error(error);
#ifdef _WIN32
                if(n==8 || n==9){
                    SDL_Event event{};
                    event.type=n==8?SDL_EVENT_WINDOW_FOCUS_LOST:SDL_EVENT_WINDOW_MINIMIZED;
                    event.window.windowID=SDL_GetWindowID(win);
                    if(!SDL_PushEvent(&event))throw std::runtime_error(SDL_GetError());
                }
                if((n==9 || n==10) && !playing)
                    throw std::runtime_error("Window event paused gameplay");
                if(n==10)std::cout<<"PASS focus loss and minimize keep gameplay active\n";
#endif
                if(n==100){slot=2;save(slot);thumbnail();if(!hasPreview||!start(true,2))throw std::runtime_error(error);}
                if(n==160){
                    if(!sound||!playing||!error.empty()||std::all_of(rgb.begin(),rgb.end(),[](auto x){return x==0;}))
                        throw std::runtime_error("Smoke failed: "+error);
                    if(!pad)verifyPad(true);
                    std::cout<<"PASS SDL renderer, audio stream, speed controls, slot and preview\n";break;
                }
            }
            if(playing)frame(smoke?(n>=40&&n<50?2:n>=50&&n<59?-1:1):0);else menu();
            if(smoke && n==0){
                if(homeResumeDrawn!=hasSavedProgress()||!homeNewGameDrawn)
                    throw std::runtime_error("Home Resume visibility does not match saved progress");
                std::cout<<"PASS home Retomar visibility ("<<(homeResumeDrawn?"save found":"no save")<<")\n";
            }
            if(smoke && (n==0 || n==1 || n==2 || n==3 || n==6 || n==159)){
                auto surf=SDL_RenderReadPixels(renderer,nullptr);
                if(!surf)throw std::runtime_error(SDL_GetError());
                SDL_SaveBMP(surf,("generated/ui-"+std::to_string(n)+".bmp").c_str());
#ifndef __ANDROID__
                bool check=n==1||n==3||n==6;
                if(check&&!heroColors(surf,roster)){
                    SDL_DestroySurface(surf);
                    throw std::runtime_error("Wrong protagonist colors in launcher dial: "+roster);
                }
                if(check)std::cout<<"PASS rendered protagonist hat, coat, trousers and party: "<<roster<<"\n";
#endif
                SDL_DestroySurface(surf);
            }
            const Uint64 presentCall=SDL_GetTicksNS();
            SDL_RenderPresent(renderer);
            const Uint64 presentReturn=SDL_GetTicksNS();
            clock.observe(frameStart,presentCall,presentReturn);
            // Only idle UI frames are throttled. Preserve the game tick rate.
            const Uint64 period=(playing||smoke||!eco)?FrameClock::tick:FrameClock::idle;
            const bool allowLate=lowLatency&&playing&&!smoke&&vsync&&displayVblank60();
            const Uint64 deadline=clock.frameDeadline(presentReturn,period,allowLate,early);
            early=false;
            if(deadline>presentReturn){
                if(lowLatency&&!playing&&!smoke)early=FrameClock::waitInput(deadline);
                else SDL_DelayPrecise(deadline-presentReturn);
            }
        }
    }
    ~App(){
        if(GetCurrentContext()){
            if(GetIO().BackendRendererUserData)ImGui_ImplSDLRenderer3_Shutdown();
            if(GetIO().BackendPlatformUserData)ImGui_ImplSDL3_Shutdown();
            DestroyContext();
        }
        if(pad)SDL_CloseGamepad(pad);
        if(sound)SDL_DestroyAudioStream(sound);
        if(chapterArt)SDL_DestroyTexture(chapterArt);
        for(auto t:cast)if(t)SDL_DestroyTexture(t);
        if(cover)SDL_DestroyTexture(cover);
        if(landscape)SDL_DestroyTexture(landscape);
        if(screen)SDL_DestroyTexture(screen);
        if(preview)SDL_DestroyTexture(preview);
        if(renderer)SDL_DestroyRenderer(renderer);
        if(win)SDL_DestroyWindow(win);
        SDL_Quit();
    }
};
#ifdef LONDON_PORTABLE
static json prepReadJson(const fs::path& file){
    std::ifstream in(file);
    if(!in)return json::object();
    auto parsed=json::parse(in,nullptr,false);
    return parsed.is_object()?parsed:json::object();
}
static json prepLoadLocale(const fs::path& base,const fs::path& data,json& english){
    auto locales=base/"locales";
    english=prepReadJson(locales/"en-US.json");
    Str preferred;
    auto cfg=prepReadJson(data/"profile"/"launcher.json");
    if(cfg.contains("language")&&cfg["language"].is_string())preferred=cfg["language"].get<Str>();
    if(preferred.empty()){
        int count=0;
        auto list=SDL_GetPreferredLocales(&count);
        if(list&&count>0){
            Str code=list[0]->language?list[0]->language:"";
            Str country=list[0]->country?list[0]->country:"";
            Str full=country.empty()?code:code+"-"+country;
            std::error_code ec;
            if(!code.empty()&&fs::exists(locales/(full+".json"),ec))preferred=full;
            else if(code=="pt"&&fs::exists(locales/"pt-BR.json",ec))preferred="pt-BR";
            else if(!code.empty()){
                for(auto& entry:fs::directory_iterator(locales,ec)){
                    const auto stem=entry.path().stem().string();
                    if(entry.path().extension()==".json"&&stem.starts_with(code+"-")){preferred=stem;break;}
                }
            }
        }
        SDL_free(list);
    }
    if(preferred.empty())preferred="en-US";
    auto chosen=prepReadJson(locales/(preferred+".json"));
    return chosen.empty()?english:chosen;
}
static const char* prepText(const json& lang,const json& english,const char* key){
    if(lang.contains(key)&&lang[key].is_string())return lang[key].get_ref<const Str&>().c_str();
    if(english.contains(key)&&english[key].is_string())return english[key].get_ref<const Str&>().c_str();
    return key;
}
static const char* prepPhaseKey(int phase,const Str& detail){
    switch(phase){
    case 1:return "setupStepBin";
    case 2:return detail=="download"?"setupStepDownload":"setupStepPatch";
    case 3:return "setupStepJp";
    case 4:return "setupStepEn";
    case 5:return "setupStepCompile";
    case 6:return "setupStepCompileEn";
    case 7:return "setupStepReady";
    case 8:return "setupStepMusic";
    default:return "setupStarting";
    }
}
static const char* prepDetailKey(const Str& detail){
    if(detail=="iso")return "setupDetailImage";
    if(detail=="hash")return "setupDetailHash";
    if(detail=="save")return "setupDetailSave";
    if(detail=="manifest")return "setupDetailManifest";
    if(detail=="analyze")return "setupDetailAnalyze";
    if(detail=="source")return "setupDetailSource";
    if(detail=="translate")return "setupDetailTranslate";
    if(detail=="music")return "setupDetailMusic";
    return "";
}
// Friendly migration warning shown before the first-run disc dialog when
// recompdata/runtime-v3 was generated by an incompatible version. The player
// can accept rebuilding it (profile and saves are never touched) or quit.
bool confirmRuntimeMigration(const RuntimeCheck& check,const fs::path& data,const fs::path& base){
    json english,lang=prepLoadLocale(base,data,english);
    auto T=[&](const char* key){return prepText(lang,english,key);};
    SDL_Window* win=nullptr;
    SDL_Renderer* renderer=nullptr;
    auto cleanup=[&](){
        if(GetCurrentContext()){
            if(GetIO().BackendRendererUserData)ImGui_ImplSDLRenderer3_Shutdown();
            if(GetIO().BackendPlatformUserData)ImGui_ImplSDL3_Shutdown();
            DestroyContext();
        }
        if(renderer)SDL_DestroyRenderer(renderer);
        if(win)SDL_DestroyWindow(win);
        renderer=nullptr;win=nullptr;
        SDL_Quit();
    };
    try{
        if(!SDL_Init(SDL_INIT_VIDEO))throw std::runtime_error(SDL_GetError());
        win=SDL_CreateWindow("London Seirei Tanteidan Recompiled",800,540,SDL_WINDOW_RESIZABLE);
        if(!win)throw std::runtime_error(SDL_GetError());
        SDL_SetWindowMinimumSize(win,560,400);
        SDL_SetWindowPosition(win,SDL_WINDOWPOS_CENTERED,SDL_WINDOWPOS_CENTERED);
        renderer=SDL_CreateRenderer(win,nullptr);
        if(!renderer)throw std::runtime_error(SDL_GetError());
        SDL_SetRenderVSync(renderer,1);
        CreateContext();
        auto& io=GetIO();
        io.IniFilename=nullptr;
        io.ConfigFlags|=ImGuiConfigFlags_NavEnableKeyboard;
        bool first=true;
        std::vector<fs::path> fonts;
        fonts.push_back(base/"assets/fonts/ui.ttf");
        for(const char* name:{"C:/Windows/Fonts/segoeui.ttf",
                               "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
                               "/usr/share/fonts/TTF/DejaVuSans.ttf",
                               "C:/Windows/Fonts/msyh.ttc","C:/Windows/Fonts/msgothic.ttc",
                               "C:/Windows/Fonts/malgun.ttf","/system/fonts/Roboto-Regular.ttf",
                               "/usr/share/fonts/NotoSansCJK-Regular.ttc",
                               "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
                               "/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc"})fonts.emplace_back(name);
        for(const auto& font:fonts){
            std::error_code ec;
            if(!fs::exists(font,ec))continue;
            ImFontConfig fc;fc.MergeMode=!first;
            auto name=font.u8string();
            if(io.Fonts->AddFontFromFileTTF((const char*)name.c_str(),20,&fc))first=false;
        }
        auto& style=GetStyle();
        style.FrameRounding=6;style.WindowRounding=0;style.FramePadding={12,8};style.ItemSpacing={10,9};
        auto c=style.Colors;
        c[ImGuiCol_WindowBg]=c[ImGuiCol_PopupBg]={.06f,.13f,.11f,1};
        c[ImGuiCol_Text]={.98f,.93f,.81f,1};
        c[ImGuiCol_TextDisabled]={.69f,.73f,.65f,1};
        c[ImGuiCol_Button]=c[ImGuiCol_FrameBg]={.12f,.235f,.19f,1};
        c[ImGuiCol_ButtonHovered]=c[ImGuiCol_FrameBgHovered]={.2f,.38f,.295f,1};
        c[ImGuiCol_ButtonActive]=c[ImGuiCol_FrameBgActive]={.17f,.32f,.25f,1};
        c[ImGuiCol_Separator]=c[ImGuiCol_Border]={.64f,.51f,.32f,.46f};
        if(!ImGui_ImplSDL3_InitForSDLRenderer(win,renderer)||!ImGui_ImplSDLRenderer3_Init(renderer))
            throw std::runtime_error("ImGui initialization failed");
    }catch(...){
        cleanup();
        throw;
    }
    const char* capture=SDL_getenv("LONDON_MIGRATION_CAPTURE");
    const char* acceptEnv=SDL_getenv("LONDON_MIGRATION_ACCEPT");
    const bool autoAccept=acceptEnv&&*acceptEnv=='1';
    bool running=true,accepted=false;
    int frames=0;
    Uint64 next=SDL_GetTicksNS();
    while(running){
        SDL_Event event;
        while(SDL_PollEvent(&event)){
            ImGui_ImplSDL3_ProcessEvent(&event);
            if(event.type==SDL_EVENT_QUIT)running=false;
            if(event.type==SDL_EVENT_KEY_DOWN&&!event.key.repeat&&event.key.key==SDLK_ESCAPE)running=false;
        }
        ImGui_ImplSDLRenderer3_NewFrame();ImGui_ImplSDL3_NewFrame();NewFrame();
        auto dim=GetIO().DisplaySize;
        SDL_SetRenderDrawColor(renderer,0,0,0,255);
        SDL_RenderClear(renderer);
        SetNextWindowPos({0,0});
        SetNextWindowSize(dim);
        Begin("##migration",nullptr,ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoSavedSettings|ImGuiWindowFlags_NoMove);
        const float width=std::min(640.f,std::max(360.f,dim.x-56.f));
        SetCursorPos({(dim.x-width)/2.f,std::max(28.f,dim.y*0.09f)});
        BeginChild("##migrationContent",{width,std::max(260.f,dim.y-56.f)});
        const ImVec4 gold{1,.77f,.44f,1};
        const ImVec4 red{1,.55f,.45f,1};
        PushFont(nullptr,25);TextColored(gold,"London Seirei Tanteidan");PopFont();
        TextDisabled("R E C O M P I L E D");
        Separator();
        PushFont(nullptr,22);TextColored(red,"%s",T("migrationTitle"));PopFont();
        Spacing();
        TextWrapped("%s",T("migrationBody"));
        Spacing();
        TextColored(gold,"%s",T("migrationKeepTitle"));
        TextWrapped("%s",T("migrationKeep"));
        if(!check.reason.empty()){
            Spacing();
            TextDisabled("%s",T("migrationReason"));
            TextWrapped("%s",check.reason.c_str());
        }
        Spacing();Separator();Spacing();
        if(Button(T("migrationAction"),{-1,38})){accepted=true;running=false;}
        if(Button(T("migrationCancel"),{-1,34})){accepted=false;running=false;}
        EndChild();End();Render();
        ImGui_ImplSDLRenderer3_RenderDrawData(GetDrawData(),renderer);
        SDL_RenderPresent(renderer);
        ++frames;
        if(capture&&*capture&&frames>=4){
            if(auto* surface=SDL_RenderReadPixels(renderer,nullptr)){
                Str file=Str(capture)+".bmp";
                SDL_SaveBMP(surface,file.c_str());
                SDL_DestroySurface(surface);
            }
            accepted=autoAccept;
            running=false;
        }else if(autoAccept&&frames>=4){
            accepted=true;running=false;
        }
        next+=1000000000ull/60;
        auto now=SDL_GetTicksNS();
        if(next>now)SDL_DelayPrecise(next-now);
        else if(now-next>33333334)next=now;
    }
    cleanup();
    return accepted;
}

// Runs the first-run preparation while showing a responsive progress window.
// Called from host.cpp before setup(); returns an empty path if the setup failed
// (the error screen stays until the player closes it) or no game was chosen.
fs::path launchPreparation(InstallRequest request,const fs::path& base,InstallProgress& progress){
    json english,prepLang=prepLoadLocale(base,request.data,english);
    auto T=[&](const char* key){return prepText(prepLang,english,key);};
    SDL_Window* win=nullptr;
    SDL_Renderer* renderer=nullptr;
    auto cleanup=[&](){
        if(GetCurrentContext()){
            if(GetIO().BackendRendererUserData)ImGui_ImplSDLRenderer3_Shutdown();
            if(GetIO().BackendPlatformUserData)ImGui_ImplSDL3_Shutdown();
            DestroyContext();
        }
        if(renderer)SDL_DestroyRenderer(renderer);
        if(win)SDL_DestroyWindow(win);
        renderer=nullptr;win=nullptr;
        SDL_Quit();
    };
    try{
        if(!SDL_Init(SDL_INIT_VIDEO))throw std::runtime_error(SDL_GetError());
        win=SDL_CreateWindow("London Seirei Tanteidan Recompiled",800,540,SDL_WINDOW_RESIZABLE);
        if(!win)throw std::runtime_error(SDL_GetError());
        SDL_SetWindowMinimumSize(win,560,400);
        SDL_SetWindowPosition(win,SDL_WINDOWPOS_CENTERED,SDL_WINDOWPOS_CENTERED);
        renderer=SDL_CreateRenderer(win,nullptr);
        if(!renderer)throw std::runtime_error(SDL_GetError());
        SDL_SetRenderVSync(renderer,1);
        CreateContext();
        auto& io=GetIO();
        io.IniFilename=nullptr;
        io.ConfigFlags|=ImGuiConfigFlags_NavEnableKeyboard;
        bool first=true;
        std::vector<fs::path> fonts;
        fonts.push_back(base/"assets/fonts/ui.ttf");
        for(const char* name:{"C:/Windows/Fonts/segoeui.ttf",
                               "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
                               "/usr/share/fonts/TTF/DejaVuSans.ttf",
                               "C:/Windows/Fonts/msyh.ttc","C:/Windows/Fonts/msgothic.ttc",
                               "C:/Windows/Fonts/malgun.ttf","/system/fonts/Roboto-Regular.ttf",
                               "/system/fonts/NotoSansCJK-Regular.ttc",
                               "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
                               "/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc"}){
            fonts.emplace_back(name);
        }
        for(const auto& font:fonts){
            std::error_code ec;
            if(!fs::exists(font,ec))continue;
            ImFontConfig fc;fc.MergeMode=!first;
            auto name=font.u8string();
            if(io.Fonts->AddFontFromFileTTF((const char*)name.c_str(),20,&fc))first=false;
        }
        auto& style=GetStyle();
        style.FrameRounding=6;style.WindowRounding=0;style.FramePadding={12,8};style.ItemSpacing={10,9};
        auto c=style.Colors;
        c[ImGuiCol_WindowBg]=c[ImGuiCol_PopupBg]={.06f,.13f,.11f,1};
        c[ImGuiCol_Text]={.98f,.93f,.81f,1};
        c[ImGuiCol_TextDisabled]={.69f,.73f,.65f,1};
        c[ImGuiCol_Button]=c[ImGuiCol_FrameBg]={.12f,.235f,.19f,1};
        c[ImGuiCol_ButtonHovered]=c[ImGuiCol_FrameBgHovered]={.2f,.38f,.295f,1};
        c[ImGuiCol_ButtonActive]=c[ImGuiCol_FrameBgActive]={.17f,.32f,.25f,1};
        c[ImGuiCol_Separator]=c[ImGuiCol_Border]={.64f,.51f,.32f,.46f};
        if(!ImGui_ImplSDL3_InitForSDLRenderer(win,renderer)||!ImGui_ImplSDLRenderer3_Init(renderer))
            throw std::runtime_error("ImGui initialization failed");
    }catch(...){
        cleanup();
        throw;
    }
    std::atomic<bool> done{false};
    std::exception_ptr failure;
    fs::path result;
    std::thread worker([&]{
        try{result=runInstall(request,base,&progress);}
        catch(...){failure=std::current_exception();}
        done.store(true,std::memory_order_release);
    });
    Str capturePrefix;
    if(const char* env=SDL_getenv("LONDON_SETUP_CAPTURE"))capturePrefix=env;
    bool running=true,joined=false,failed=false,errorReady=false,capturedError=false;
    bool capturedPhase[9]{};
    Str errorMessage;
    double successAt=-1.0,closeNoticeUntil=0.0;
    const auto started=std::chrono::steady_clock::now();
    auto capture=[&](const Str& suffix){
        if(capturePrefix.empty())return;
        auto* surface=SDL_RenderReadPixels(renderer,nullptr);
        if(surface){
            SDL_SaveBMP(surface,(capturePrefix+suffix+".bmp").c_str());
            SDL_DestroySurface(surface);
        }
    };
    Uint64 next=SDL_GetTicksNS();
    while(running){
        SDL_Event event;
        while(SDL_PollEvent(&event)){
            ImGui_ImplSDL3_ProcessEvent(&event);
            if(event.type==SDL_EVENT_QUIT){
                if(errorReady)running=false;
                else closeNoticeUntil=GetTime()+3.0;
            }
            if(errorReady&&event.type==SDL_EVENT_KEY_DOWN&&!event.key.repeat&&
               (event.key.key==SDLK_ESCAPE||event.key.key==SDLK_RETURN||event.key.key==SDLK_KP_ENTER))
                running=false;
        }
        if(done.load(std::memory_order_acquire)&&!joined){
            worker.join();joined=true;
            if(failure){
                try{std::rethrow_exception(failure);}
                catch(const std::exception& ex){errorMessage=ex.what();}
                catch(...){errorMessage="Unknown error";}
                std::cerr<<errorMessage<<"\n";
                failed=true;errorReady=true;
            }
        }
        float value=0.0f;int phase=0;Str detail,logPath;
        progress.snapshot(value,phase,detail,logPath);
        value=std::clamp(value,0.0f,1.0f);
        double elapsed=std::chrono::duration<double>(std::chrono::steady_clock::now()-started).count();
        if(!failed&&done.load(std::memory_order_acquire)&&successAt<0.0)successAt=elapsed;
        if(!failed&&successAt>=0.0&&elapsed-successAt>0.45)running=false;

        ImGui_ImplSDLRenderer3_NewFrame();ImGui_ImplSDL3_NewFrame();NewFrame();
        auto dim=GetIO().DisplaySize;
        SetNextWindowPos({0,0});
        SetNextWindowSize(dim);
        Begin("##preparation",nullptr,ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoSavedSettings|
              ImGuiWindowFlags_NoMove);
        const float width=std::min(620.f,std::max(380.f,dim.x-64.f));
        SetCursorPos({(dim.x-width)/2.f,std::max(28.f,dim.y*0.12f)});
        BeginChild("##prepContent",{width,std::max(220.f,dim.y-56.f)});
        const ImVec4 gold{1,.77f,.44f,1};
        const ImVec4 red{1,.55f,.45f,1};
        PushFont(nullptr,26);TextColored(gold,"London Seirei Tanteidan");PopFont();
        TextDisabled("R E C O M P I L E D");
        Separator();
        if(!errorReady){
            TextWrapped("%s",T("setupSubtitle"));
            Spacing();
            Str label=T(prepPhaseKey(phase,detail));
            if(!done.load(std::memory_order_acquire)&&phase<8){
                while(!label.empty()&&label.back()=='.')label.pop_back();
                int dots=1+int(fmod(float(GetTime())*2.0f,3.0f));
                label.append(size_t(dots),'.');
            }
            PushFont(nullptr,22);
            TextColored(gold,"%s",label.c_str());
            PopFont();
            const char* detailKey=prepDetailKey(detail);
            if(phase<7){
                int step=std::clamp(phase,1,6);
                TextDisabled(T("setupStepCounter"),step);
                if(detailKey[0]){SameLine();TextDisabled("  \xC2\xB7  ");SameLine();}
            }
            if(detailKey[0])TextDisabled("%s",T(detailKey));
            Spacing();
            {
                auto* draw=GetWindowDrawList();
                ImVec2 p=GetCursorScreenPos();
                float w=GetContentRegionAvail().x,h=28.f;
                draw->AddRectFilled(p,{p.x+w,p.y+h},IM_COL32(22,44,36,255),7.f);
                float fill=w*value;
                if(fill>0)draw->AddRectFilled(p,{p.x+fill,p.y+h},IM_COL32(232,186,110,255),7.f);
                if(!done.load(std::memory_order_acquire)||phase<7){
                    float t=float(fmod(GetTime()*0.55,1.0));
                    float shimmer=std::max(52.f,w*0.12f);
                    float x=p.x+t*(w+shimmer)-shimmer;
                    draw->PushClipRect(p,{p.x+w,p.y+h},true);
                    draw->AddRectFilled({std::max(p.x,x),p.y+4.f},{std::min(p.x+w,x+shimmer),p.y+h-4.f},
                        IM_COL32(255,255,255,48),4.f);
                    draw->PopClipRect();
                }
                draw->AddRect(p,{p.x+w,p.y+h},IM_COL32(163,130,82,140),7.f);
                char pct[32];
                snprintf(pct,sizeof(pct),"%.0f%%",value*100.f);
                ImVec2 ts=CalcTextSize(pct);
                draw->AddText({p.x+(w-ts.x)/2.f,p.y+(h-ts.y)/2.f},IM_COL32(255,252,240,255),pct);
                Dummy({w,h});
            }
            Spacing();
            int seconds=int(elapsed);
            TextDisabled("%s  %02d:%02d",T("setupElapsed"),seconds/60,seconds%60);
            if(phase>=5&&phase<=6){
                Spacing();
                TextWrapped("%s",T("setupCompileHint"));
            }
            if(GetTime()<closeNoticeUntil){
                Spacing();
                TextColored(gold,"%s",T("setupWaitClose"));
            }
        }else{
            PushFont(nullptr,22);
            TextColored(red,"%s",T("setupErrorTitle"));
            PopFont();
            Spacing();
            Str friendly;
            if(errorMessage.find("Native build failed")!=Str::npos)friendly=T("setupErrorBuild");
            else if(errorMessage.starts_with("chdman "))friendly=T("setupErrorChdman");
            else if(errorMessage.starts_with("Falha ao extrair CHD"))friendly=T("setupErrorChd");
            else if(errorMessage.find("Invalid Japanese BIN")!=Str::npos)friendly=T("setupErrorBin");
            else if(errorMessage.find("Cabal")!=Str::npos)friendly=T("setupErrorPatch");
            else if(errorMessage.find("compiler")!=Str::npos||errorMessage.find("Zig")!=Str::npos)
                friendly=T("setupErrorCompiler");
            else if(errorMessage.find("runtime source")!=Str::npos||errorMessage.find("archive")!=Str::npos)
                friendly=T("setupErrorPackage");
            else friendly=T("setupErrorGeneric");
            TextWrapped("%s",friendly.c_str());
            Spacing();
            if(!logPath.empty()){
                TextColored(gold,"%s",T("setupErrorLog"));
                TextWrapped("%s",logPath.c_str());
                if(SmallButton(T("setupErrorCopy")))SDL_SetClipboardText(logPath.c_str());
            }
            Spacing();
            TextDisabled("%s",T("setupErrorDetails"));
            TextWrapped("%s",errorMessage.c_str());
            Spacing();
            if(Button(T("setupErrorClose"),{-1,36}))running=false;
        }
        EndChild();End();Render();
        ImGui_ImplSDLRenderer3_RenderDrawData(GetDrawData(),renderer);
        if(!capturePrefix.empty()){
            if(!errorReady&&phase>=1&&phase<=8&&!capturedPhase[phase]){
                capturedPhase[phase]=true;
                capture("-phase"+std::to_string(phase));
            }
            if(errorReady&&!capturedError){
                capturedError=true;
                capture("-error");
            }
        }
        SDL_RenderPresent(renderer);
        if(errorReady&&capturedError&&!capturePrefix.empty())running=false;
        next+=1000000000ull/60;
        auto now=SDL_GetTicksNS();
        if(next>now)SDL_DelayPrecise(next-now);
        else if(now-next>33333334)next=now;
    }
    if(worker.joinable())worker.join();
    cleanup();
    return failed?fs::path{}:result;
}
#endif
#ifdef _WIN32
#define LONDON_EXPORT __declspec(dllexport)
#else
#define LONDON_EXPORT __attribute__((visibility("default")))
#endif
extern "C" LONDON_EXPORT int launch(Host host,int smoke){
    try{
        const bool direct=smoke==2;
        if(direct)smoke=0;
        App app{host};
        if(smoke)SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS,"1");
        if(!SDL_Init(SDL_INIT_VIDEO|SDL_INIT_AUDIO|SDL_INIT_GAMEPAD))throw std::runtime_error(SDL_GetError());
        app.init(smoke);
        if(direct&&!app.start(false,0))throw std::runtime_error("Unable to start game");
        app.run(smoke);
        return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}
