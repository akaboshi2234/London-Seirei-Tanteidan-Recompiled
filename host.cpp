#include <deque>
#include <chrono>
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include "json.hpp"
#include "picosha2.h"
#include "install.h"
#include "src/music/music.hpp"
#include "src/launcher/audio_output.hpp"
#include "src/runtime/module_api.hpp"
#include <array>
#include <future>
#include <atomic>
#include <bit>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>
#ifdef __linux__
#include <sched.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/syscall.h>
#endif
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <memory>
#include <random>
#include <set>
#include <sstream>
#include <string>
#include <optional>
#include <algorithm>
#include <limits>
#include <vector>
#include <cstdlib>
namespace fs=std::filesystem;
using J=nlohmann::json;
using S=std::string;
using U=uint32_t;
using B=unsigned char;
using Host=int(*)(const char*,const char*,int,void*,void*,char*);
extern "C" int launch(Host,int);
static_assert(std::endian::native==std::endian::little);
static void require(bool ok,const S& msg){if(!ok)throw std::runtime_error(msg);}
static S utf(const fs::path& path){auto u=path.u8string();return S((const char*)u.data(),u.size());}
static S readFile(const fs::path& file,size_t limit=4000000){
    auto size=fs::file_size(file);
    require(size<=limit,"File too large: "+utf(file));
    S bytes(size,0);
    std::ifstream in(file,std::ios::binary);
    require(bool(in.read(bytes.data(),size)),"Read failed: "+utf(file));
    return bytes;
}
static J readJson(const fs::path& p){return fs::exists(p)?J::parse(readFile(p)):J::object();}
static void writeFile(const fs::path& file,const S& data){
    fs::create_directories(file.parent_path());
    auto tmp=file; tmp+=".partial";
    std::ofstream out(tmp,std::ios::binary|std::ios::trunc);
    out.write(data.data(),data.size());out.close();
    require(bool(out),"Write failed: "+utf(tmp));
    fs::rename(tmp,file);
}
static S hexDigest(const S& bytes){return picosha2::hash256_hex_string(bytes);}
static S digest(const S& bytes){
    S out(32,0);
    picosha2::hash256(bytes.begin(),bytes.end(),out.begin(),out.end());
    return out;
}
static S mac(S key,const S& data){
    require(key.size()==32,"Invalid profile key");
    key.resize(64,0);
    S outer=key;
    for(char& c:key)c^=0x36;
    for(char& c:outer)c^=0x5c;
    return digest(outer+digest(key+data));
}
static const S binHash="c0924299959a03393bab8d0aa986456135a098d9b3a402ba8a9347cdcc1eab5f";
static const S isoHash[]={"69618b95c3cf4d0fbdb4dc0d153566e50a5984873722c04cdbdb50d2b4d9146c",
"c549b8e0f509eb72b8f341777c68a31a0b75067d1f2bb8af2518279ae18d03e3"};
static const S exeHash[]={"c70ea26073b099d11469ef49ce88538d687e97ddaf8f8abd11627acd3fc1812d",
"f7825e61bccd8218f838ef6f15a15d95386bb04a50dc1468fc2c692b2b7b72a4"};
static const S abi="79855959f9879327facaf24985b64773806234bd955f11c1f48ed8ffa11ae697";
static const S magic="LSTR\1SLPS01787";
static constexpr size_t sectors=116378;
static fs::path root,base,local,runtimeDir;
// A missing or corrupted launcher.json must not stop the launcher: fall back
// to defaults so the opt-in update preference stays OFF.
static J readLauncherConfig(){
    try{return readJson(root/"launcher.json");}catch(...){return J::object();}
}
#ifdef LONDON_PORTABLE
static fs::path portableData;
static fs::path japanDisc(){return runtimeDir/"original.iso";}
#else
static fs::path japanDisc(){return root/"disc.iso";}
#endif
static bool smoke=false;
static U word(const void* p){U n;memcpy(&n,p,4);return n;}
static void put(void* p,U n){memcpy(p,&n,4);}
static B bcd(U v){return B(v/10*16+v%10);}
static U decimal(B v){return v/16*10+v%16;}

// Opening a game module used to hash the whole 238 MB disc image on every
// launch (2-10 s of disk I/O). The SHA-256 result is cached in the profile
// keyed by the image path, size, mtime and content samples from five spots;
// a mismatch or a missing entry falls back to the full hash. `--verify` (and
// LONDON_FULL_VERIFY=1) always re-hashes the complete image.
static bool fullDiscVerify=false;
static S discIdentity(const fs::path& image){
    std::error_code ec;
    auto size=fs::file_size(image,ec);
    require(!ec&&size==sectors*2048,"Unexpected disc size");
    auto mtime=fs::last_write_time(image,ec);
    require(!ec,"Unexpected disc size");
    S key=utf(image)+"|"+std::to_string(size)+"|"+
        std::to_string(int64_t(mtime.time_since_epoch().count()))+"|";
    std::ifstream in(image,std::ios::binary);
    require(bool(in),"Disc unavailable");
    constexpr size_t chunk=16384;
    std::vector<B> buf(chunk);
    picosha2::hash256_one_by_one sample;
    for(int i=0;i<5;i++){
        uint64_t off=i==0?0:i==1?size/4:i==2?size/2:i==3?size*3/4:size-chunk;
        in.clear();
        in.seekg(std::streamoff(off));
        require(bool(in.read((char*)buf.data(),chunk)),"Disc sample read failed");
        sample.process(buf.begin(),buf.end());
    }
    sample.finish();
    return key+picosha2::get_hash_hex_string(sample);
}
static bool discCacheHit(const S& identity,const S& expected){
    try{
        auto doc=readJson(root/"disc-verified.json");
        if(!doc.is_object()||!doc.contains("entries")||!doc["entries"].is_object())return false;
        auto it=doc["entries"].find(hexDigest(identity));
        return it!=doc["entries"].end()&&it->is_string()&&it->get<S>()==expected;
    }catch(...){return false;}
}
static void discCacheStore(const S& identity,const S& expected){
    try{
        auto file=root/"disc-verified.json";
        auto doc=fs::exists(file)?readJson(file):J::object();
        if(!doc.is_object())doc=J::object();
        if(!doc.contains("entries")||!doc["entries"].is_object())doc["entries"]=J::object();
        doc["entries"][hexDigest(identity)]=expected;
        writeFile(file,doc.dump());
    }catch(...){} // The cache is only an optimization; the image was just verified.
}

// Background disc preload: once the hash cache is populated, the first
// map/battle of a session still waits on cold ISO reads. While the launcher
// is idle, read the active edition image sequentially into the OS page cache
// at idle I/O priority so later sector reads hit RAM. Disabled in
// deterministic smoke/verify runs; LONDON_PRELOAD=1 forces it on and
// LONDON_NO_PRELOAD=1 forces it off.
static fs::path moduleImage(bool en){
    auto folder=runtimeDir/"generated";
    if(en)folder/="english";
    return en?folder/"disc.iso":japanDisc();
}
static bool discPreloadAllowed(){
    static const bool allowed=[](){
        if(const char* off=SDL_getenv("LONDON_NO_PRELOAD");off&&*off)return false;
        if(const char* on=SDL_getenv("LONDON_PRELOAD");on&&*on)return true;
        return !smoke;
    }();
    return allowed;
}
struct DiscPreload{
    std::thread worker;
    std::atomic<bool> stop{false};
    S path;
    ~DiscPreload(){cancel();}
    void cancel(){
        stop.store(true,std::memory_order_relaxed);
        if(worker.joinable())worker.join();
        path.clear();
    }
    void start(const fs::path& image){
        if(!discPreloadAllowed())return;
        S name=utf(image);
        if(worker.joinable()&&path==name&&!stop.load(std::memory_order_relaxed))return;
        cancel();
        path=name;
        stop.store(false,std::memory_order_relaxed);
        worker=std::thread([this,name]{
#ifdef __linux__
            struct sched_param sp{};
            sched_setscheduler(0,SCHED_IDLE,&sp);
#ifdef SYS_ioprio_set
            // Best-effort, lowest level: background bandwidth with low weight
            // so the game's own reads always win on a busy disk.
            syscall(SYS_ioprio_set,1,0,(2u<<13)|7u);
#endif
            int fd=open(name.c_str(),O_RDONLY|O_CLOEXEC);
            if(fd<0)return;
            posix_fadvise(fd,0,0,POSIX_FADV_SEQUENTIAL);
            const bool log=SDL_getenv("LONDON_PRELOAD_LOG")!=nullptr;
            auto t0=std::chrono::steady_clock::now();
            long long total=0;
            std::vector<char> buf(1u<<20);
            while(!stop.load(std::memory_order_relaxed)){
                ssize_t got=read(fd,buf.data(),buf.size());
                if(got<=0)break;
                total+=got;
            }
            close(fd);
            if(log)SDL_Log("disc preload %s: %lld bytes in %.0f ms%s",name.c_str(),total,
                std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-t0).count(),
                stop.load()?" (stopped)":"");
#else
            std::ifstream in(fs::u8path(name),std::ios::binary);
            if(!in)return;
            std::vector<char> buf(1u<<20);
            while(!stop.load(std::memory_order_relaxed)&&in.read(buf.data(),buf.size()));
#endif
        });
    }
};
static DiscPreload discPreload;

// Stable little-endian runtime ABI shared with both translated modules.
struct Cpu{
    U r[32],hi,lo,pc,next,pending,value,bad,count;
    B ram[0x200000],scratch[1024];
    U internal[6],heap,heapSize,hook,enabled,mask,irq,dpcr,dicr;
    B rest[3148164-2098392];
    U pad;
    B tail[3676196-3148168];
    B* at(U addr,size_t n=4){
        size_t idx=addr&0x1fffff;
        require(idx+n<=sizeof ram,"RAM range");
        return ram+idx;
    }
    void resume(U result){r[2]=result;pc=r[31];next=pc+4;}
};
static_assert(sizeof(Cpu)==3676196 && offsetof(Cpu,pad)==3148164 && offsetof(Cpu,hook)==2098368);
static_assert(sizeof(Cpu)==LONDON_MODULE_LAYOUT_SIZE);
static_assert(offsetof(Cpu,ram)==160 && alignof(Cpu)>=4 && alignof(U)==4);
#include "src/runtime/memcard.hpp"
static U xpOption=0,encounterOption=0,survivalOption=0;
// Battle speed (Settings -> Gameplay): 0 normal, 1 2x, 2 4x, 3 instant.
// Applied only to battle frames (mode 6); music/sound keep their 1x clock.
static int battleSpeedOption=0;
static bool autoBattleOption=false;
// Subtick game frames per displayed frame for 1x/2x/4x/instant. 2x/4x run
// 2/4 game frames per displayed frame; instant runs up to 16 game frames,
// capped by a wall-clock budget so turn and result animations finish in a few
// displayed frames while the launcher still handles input between them.
static constexpr int kBattleSpeedSubticks[]={0,1,3,15};
static constexpr double kBattleInstantBudgetMs=80.0;
static unsigned long long battleKeyFrame=0;
static bool battleAutoWindow=false;
static void resetBattleState(){battleKeyFrame=0;battleAutoWindow=false;}
static bool legacyRuntime=false;
static unsigned runtimeApi=1;
struct Module{
    void (*survival)(U)=nullptr;
    void (*gameplayOptions)(U,U)=nullptr;
    void (*battleHold)(U)=nullptr;
    SDL_SharedObject* obj=nullptr;
    int (*execute)(Cpu*,U,U)=nullptr;
    unsigned (*takeEvents)()=nullptr;
    void (*audio)(Cpu*,short*)=nullptr;
    void (*rgb)(Cpu*,B*)=nullptr;
    void (*viewBegin)(Cpu*,int,int)=nullptr;
    int (*viewRgb)(Cpu*,B*,int,int)=nullptr;
    void (*ptbrConfigureCodes)(const B*,const B*)=nullptr;
    void (*ptbrConfigureRanges)(const U*,const U*,int)=nullptr;
    void (*ptbrConfigureGlyphs)(const U*,const unsigned short*,int)=nullptr;
    int (*ptbrTakeMisses)(U*,B*,int)=nullptr;
    void (*ptbrConfigureTexts)(const B*,int)=nullptr;
    unsigned apiVersion=1;
    bool legacy=true;
    S exe;
    J files;
    std::ifstream disc;
    void open(bool en){
        if(execute)return;
        auto folder=runtimeDir/"generated";
        if(en)folder/="english";
        exe=readFile(folder/(exeHash[en]+".exe"));
        require(hexDigest(exe)==exeHash[en],"Invalid game executable");
        files=readJson(folder/"disc.json").at("files");
        fs::path image=moduleImage(en);
        require(fs::file_size(image)==sectors*2048,"Unexpected disc size");
        disc.open(image,std::ios::binary);
        require(bool(disc),"Disc unavailable");
        const S identity=discIdentity(image);
        const bool verifyHash=fullDiscVerify||!discCacheHit(identity,isoHash[en]);
        if(verifyHash){
            // The full hash already streams the whole image into the page
            // cache; stop any background preload so the two don't compete.
            discPreload.cancel();
            picosha2::hash256_one_by_one hash;
            std::vector<B> chunk(1024*1024);
            while(disc.read((char*)chunk.data(),chunk.size())||disc.gcount())
                hash.process(chunk.begin(),chunk.begin()+disc.gcount());
            hash.finish();
            require(picosha2::get_hash_hex_string(hash)==isoHash[en],"Invalid disc SHA-256");
            discCacheStore(identity,isoHash[en]);
            disc.clear();
        }else discPreload.start(image);
#ifdef _WIN32
        S lib=utf(runtimeDir/(en?"program_en.dll":"program.dll"));
#elif defined(__ANDROID__)
        S lib=en?"libprogram_en.so":"libprogram.so";
#elif defined(LONDON_PORTABLE)
        S lib=utf(runtimeDir/(en?"libprogram_en.so":"libprogram.so"));
#else
        S lib=utf(base/(en?"libprogram_en.so":"libprogram.so"));
#endif
        obj=SDL_LoadObject(lib.c_str());
        if(!obj)throw std::runtime_error(SDL_GetError());
        auto version=(unsigned(*)())SDL_LoadFunction(obj,"module_api_version");
        apiVersion=version?version():1;
        legacy=!version;
        require(apiVersion>=1&&apiVersion<=LONDON_MODULE_API_VERSION,
            "Incompatible game module API version; rebuild the game runtime from your original disc");
        auto size=(U(*)())SDL_LoadFunction(obj,"machine_size");
        require(size && size()==sizeof(Cpu),"Runtime layout mismatch");
        audio=(decltype(audio))SDL_LoadFunction(obj,"audio_frame");
        rgb=(decltype(rgb))SDL_LoadFunction(obj,"rgb");
        viewBegin=(decltype(viewBegin))SDL_LoadFunction(obj,"view_begin");
        viewRgb=(decltype(viewRgb))SDL_LoadFunction(obj,"view_rgb");
        if(!viewBegin||!viewRgb){viewBegin=nullptr;viewRgb=nullptr;}
        ptbrConfigureCodes=(decltype(ptbrConfigureCodes))SDL_LoadFunction(obj,"ptbr_configure_codes");
        ptbrConfigureRanges=(decltype(ptbrConfigureRanges))SDL_LoadFunction(obj,"ptbr_configure_ranges");
        ptbrConfigureGlyphs=(decltype(ptbrConfigureGlyphs))SDL_LoadFunction(obj,"ptbr_configure_glyphs");
        ptbrTakeMisses=(decltype(ptbrTakeMisses))SDL_LoadFunction(obj,"ptbr_take_misses");
        ptbrConfigureTexts=(decltype(ptbrConfigureTexts))SDL_LoadFunction(obj,"ptbr_configure_texts");
        execute=(decltype(execute))SDL_LoadFunction(obj,"execute");
        require(audio&&rgb&&execute,"Missing runtime exports");
        // Optional capabilities added after the original module ABI. Older
        // modules keep running with the feature disabled instead of failing.
        takeEvents=(decltype(takeEvents))SDL_LoadFunction(obj,"take_game_events");
        gameplayOptions=(decltype(gameplayOptions))SDL_LoadFunction(obj,"gameplay_options");
        survival=(decltype(survival))SDL_LoadFunction(obj,"debug_survival");
        battleHold=(decltype(battleHold))SDL_LoadFunction(obj,"battle_hold_audio");
        if(survival)survival(survivalOption);
        if(gameplayOptions)gameplayOptions(xpOption,encounterOption);
    }
    S read(U sector,U n){
        require(n<=1024 && uint64_t(sector)+n<=sectors,"CD range");
        S data(n*2048,0);
        disc.seekg(sector*2048ull);
        require(bool(disc.read(data.data(),data.size())),"CD read failed");
        return data;
    }
    ~Module(){if(obj)SDL_UnloadObject(obj);}
};
static std::unique_ptr<Module> modules[2];
static void applyGameplayOptions(const J& settings){
    auto option=[&](const char* name,int max){
        auto it=settings.find(name);
        if(it==settings.end()||!it->is_number_integer())return 0;
        int n=it->get<int>();
        return n>=0&&n<=max?n:0;
    };
    xpOption=option("xpBonus",3);
    encounterOption=option("encounterRate",2);
    survivalOption=settings.contains("debugSurvival")&&settings["debugSurvival"]==true;
    battleSpeedOption=option("battleSpeed",3);
    const bool autoBefore=autoBattleOption;
    autoBattleOption=settings.contains("autobattle")&&settings["autobattle"]==true;
    if(autoBefore!=autoBattleOption)battleAutoWindow=false;
    for(auto& item:modules)if(item){
        if(item->gameplayOptions)item->gameplayOptions(xpOption,encounterOption);
        if(item->survival)item->survival(survivalOption);
    }
}
static Module& module(bool en){
    if(!modules[en]){
        auto item=std::make_unique<Module>();
        item->open(en);
        modules[en]=std::move(item);
    }
    return *modules[en];
}
static unsigned takeGameEvents(bool en){
    auto& source=module(en);
    return source.takeEvents?source.takeEvents():0u;
}

struct Slot{
    fs::path dir;
    bool legacy;
    fs::path main()const{return dir/"quick.lstr";}
    fs::path previous()const{return dir/"previous.lstr";}
    bool exists()const{return fs::exists(main())||fs::exists(previous());}
    S key(bool create=false)const{
        auto file=dir/"profile.key";
        if(create&&!exists()&&!fs::exists(file)){
            S seed(32,0);
            std::random_device rd;
            for(auto& c:seed)c=char(rd());
            writeFile(file,seed);
        }
        return readFile(file,32);
    }
    S verified(const fs::path& file)const{
        S bytes=readFile(file,sizeof(Cpu)+16384);
        require(bytes.starts_with(magic)&&bytes.size()>magic.size()+sizeof(Cpu)+32,"Invalid save");
        S payload=bytes.substr(0,bytes.size()-32);
        require(mac(key(),payload)==bytes.substr(payload.size()),"Invalid save signature");
        return payload;
    }
};
// Automatic saves fire right after map/battle/chapter transitions. Writing the
// 3.6 MB snapshot, hashing it twice, rotating the previous copy and storing
// the preview used to block the transition frame for 75-500 ms. The snapshot
// and signature key are captured synchronously; the file work runs in FIFO
// order on one background writer. Any op that reads saves flushes it first.
struct PendingSave{fs::path dir;bool legacy=false;S payload,key,preview;};
static std::mutex pendingSaveMutex;
static std::condition_variable pendingSaveCv;
static std::deque<PendingSave> pendingSaves;
static bool pendingSaveBusy=false,pendingSaveQuit=false,pendingSaveStarted=false;
static std::thread pendingSaveThread;
static unsigned long pendingSaveErrors=0;
static S pendingSaveLastError;
static void writeSaveJob(const PendingSave& job){
    Slot slot{job.dir,job.legacy};
    S data=job.payload;
    data+=mac(job.key,data);
    if(fs::exists(slot.main())){
        bool valid=true;
        try{slot.verified(slot.main());}
        catch(...){valid=false;slot.verified(slot.previous());}
        if(valid)writeFile(slot.previous(),readFile(slot.main()));
    }
    writeFile(slot.main(),data);
    if(!job.preview.empty())writeFile(slot.dir/"preview.rgb",job.preview);
}
static void pendingSaveWorker(){
    for(;;){
        PendingSave job;
        {
            std::unique_lock<std::mutex> lock(pendingSaveMutex);
            pendingSaveCv.wait(lock,[]{return !pendingSaves.empty()||pendingSaveQuit;});
            if(pendingSaves.empty()&&pendingSaveQuit)return;
            job=std::move(pendingSaves.front());
            pendingSaves.pop_front();
            pendingSaveBusy=true;
        }
        try{writeSaveJob(job);}
        catch(const std::exception& e){
            std::lock_guard<std::mutex> lock(pendingSaveMutex);
            pendingSaveLastError=e.what();pendingSaveErrors++;
        }
        {
            std::lock_guard<std::mutex> lock(pendingSaveMutex);
            pendingSaveBusy=false;
        }
        pendingSaveCv.notify_all();
    }
}
static void startSaveWriter(){
    if(pendingSaveStarted)return;
    pendingSaveStarted=true;
    pendingSaveThread=std::thread(pendingSaveWorker);
}
static void flushPendingSaves(){
    if(!pendingSaveStarted)return;
    S message;
    bool failed=false;
    {
        std::unique_lock<std::mutex> lock(pendingSaveMutex);
        pendingSaveCv.wait(lock,[]{return pendingSaves.empty()&&!pendingSaveBusy;});
        if(pendingSaveErrors){
            failed=true;
            message=pendingSaveLastError;
            pendingSaveLastError.clear();
            pendingSaveErrors=0;
        }
    }
    if(failed)throw std::runtime_error(message.empty()?"Save failed":message);
}
static void shutdownPendingSaves(){
    if(!pendingSaveStarted)return;
    {
        std::unique_lock<std::mutex> lock(pendingSaveMutex);
        pendingSaveCv.wait(lock,[]{return pendingSaves.empty()&&!pendingSaveBusy;});
        pendingSaveQuit=true;
    }
    pendingSaveCv.notify_all();
    if(pendingSaveThread.joinable())pendingSaveThread.join();
    pendingSaveStarted=false;
    pendingSaveQuit=false;
}
static void enqueuePendingSave(PendingSave&& job){
    startSaveWriter();
    {
        std::lock_guard<std::mutex> lock(pendingSaveMutex);
        pendingSaves.push_back(std::move(job));
    }
    pendingSaveCv.notify_all();
}
struct PendingSaveShutdown{
    ~PendingSaveShutdown(){
        if(!pendingSaveStarted)return;
        {
            std::lock_guard<std::mutex> lock(pendingSaveMutex);
            pendingSaveQuit=true;
        }
        pendingSaveCv.notify_all();
        if(pendingSaveThread.joinable())pendingSaveThread.join();
    }
};
static PendingSaveShutdown pendingSaveShutdown;
static std::vector<Slot> slots;
static constexpr int kChapterCount=20;
static std::set<int> unlockedChapters;
static int replayChapter=-1;
static Slot chapterSlot(int chapter){return Slot{root/"chapters"/std::to_string(chapter),false};}
static Slot campaignSlot(){return Slot{root/"campaign",false};}
static Slot replaySlot(){return Slot{root/"replay-autosave",false};}
static void loadChapters(){
    unlockedChapters.clear();
    try{
        auto doc=readJson(root/"chapters.json");
        if(doc.contains("unlocked")&&doc.at("unlocked").is_array())
            for(const auto& v:doc.at("unlocked"))
                if(v.is_number_integer()){
                    int c=v.get<int>();
                    if(c>=0&&c<kChapterCount)unlockedChapters.insert(c);
                }
    }catch(const std::exception& e){SDL_Log("Chapters: %s",e.what());}
}
static void saveChapters(){
    J arr=J::array();
    for(int c:unlockedChapters)arr.push_back(c);
    writeFile(root/"chapters.json",J{{"schema","london-chapters-v1"},{"unlocked",arr}}.dump(2));
}
static void unlockChapter(int chapter){
    if(chapter<0||chapter>=kChapterCount)return;
    if(unlockedChapters.insert(chapter).second)saveChapters();
}
static bool hasCampaignBackup(){return campaignSlot().exists();}
static void clearCampaignBackup(){
    std::error_code ec;
    auto slot=campaignSlot();
    fs::remove(slot.main(),ec);fs::remove(slot.previous(),ec);fs::remove(slot.dir/"profile.key",ec);
}
// ---------------------------------------------------------------------------
// Hidden New Game+ (disabled for players by default).
// The launcher only shows the option when the host reports it enabled. QA
// enables it with LONDON_NGPLUS=1 or an ngplus-test.flag file in the profile;
// a public release must not expose it until the QA task validates it.
// ---------------------------------------------------------------------------
static bool ngplusEnabled(){
#ifdef LONDON_NGPLUS_ENABLED
    return true;
#else
    if(const char* flag=std::getenv("LONDON_NGPLUS"))if(*flag && S(flag)!="0")return true;
    std::error_code ec;
    return fs::exists(root/"ngplus-test.flag",ec);
#endif
}
// Persistent player progress lives in verified guest RAM regions:
//  - four party records (0xC8 bytes each): level, EXP, HP/SP, stats, learned
//    skills and equipment;
//  - the class skill tables, so carried-over party members keep their
//    techniques even before their class is loaded by the new game;
//  - wallet, refund points and every item/equipment inventory array.
static constexpr U kNgplusPartyRam=0xB5AC0;
static constexpr size_t kNgplusPartySize=4*0xC8;
static constexpr U kNgplusSkillsRam=0xB0310;
static constexpr U kNgplusSkillsEnd=0xB46F8;
static constexpr size_t kNgplusSkillsSize=kNgplusSkillsEnd-kNgplusSkillsRam;
static constexpr U kNgplusDataRam=0xB83E8;
static constexpr size_t kNgplusDataSize=0x168;
struct NgplusSeed{
    bool pending=false;
    std::array<B,kNgplusPartySize> party{};
    std::array<B,kNgplusSkillsSize> skills{};
    std::array<B,kNgplusDataSize> data{};
    void takeFrom(const B* ram){
        memcpy(party.data(),ram+kNgplusPartyRam,kNgplusPartySize);
        memcpy(skills.data(),ram+kNgplusSkillsRam,kNgplusSkillsSize);
        memcpy(data.data(),ram+kNgplusDataRam,kNgplusDataSize);
    }
};
static NgplusSeed ngplusSeed;
static S ngplusStamp(){
    auto now=std::chrono::system_clock::now();
    auto t=std::chrono::system_clock::to_time_t(now);
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm,&t);
#else
    localtime_r(&t,&tm);
#endif
    char buf[32]{};std::strftime(buf,sizeof buf,"%Y%m%d-%H%M%S",&tm);
    auto ms=std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count()%1000;
    char tail[8]{};std::snprintf(tail,sizeof tail,"-%03d",int(ms));
    return S(buf)+tail;
}
static fs::path ngplusBackup(){
    auto stamp=ngplusStamp();
    auto dir=root/"ngplus-backup"/stamp;
    std::error_code ec;
    fs::create_directories(dir,ec);
    require(!ec,"New Game+ backup directory");
    auto copyTree=[&](const fs::path& src,const fs::path& dst){
        if(!fs::exists(src,ec))return;
        fs::create_directories(dst.parent_path(),ec);
        fs::copy(src,dst,fs::copy_options::recursive|fs::copy_options::overwrite_existing,ec);
        require(!ec,"New Game+ backup: "+utf(src));
    };
    copyTree(root/"chapters.json",dir/"chapters.json");
    copyTree(root/"chapters",dir/"chapters");
    copyTree(root/"replay-autosave",dir/"replay-autosave");
    copyTree(root/"campaign",dir/"campaign");
    copyTree(root/"autosave",dir/"autosave");
    copyTree(root/"shared-slots.txt",dir/"shared-slots.txt");
    for(size_t i=1;i<slots.size();++i){
        auto slotDir=dir/"slots"/std::to_string(i);
        fs::create_directories(slotDir,ec);
        for(const auto& name:{"quick.lstr","previous.lstr","profile.key","preview.rgb"}){
            auto src=slots[i].dir/name;
            if(fs::exists(src,ec))fs::copy_file(src,slotDir/name,fs::copy_options::overwrite_existing,ec);
            require(!ec,"New Game+ backup: "+utf(src));
        }
    }
    writeFile(dir/"backup.json",J{{"schema","london-ngplus-backup-v1"},{"created",stamp},{"slots",int(slots.size())}}.dump(2));
    return dir;
}
static void ngplusClearSelection(){
    std::error_code ec;
    unlockedChapters.clear();
    fs::remove(root/"chapters.json",ec);
    fs::remove_all(root/"chapters",ec);
    fs::remove_all(root/"replay-autosave",ec);
    fs::remove_all(root/"campaign",ec);
}
static void ngplusTakeSlot(const Slot& slot){
    S data;
    try{data=slot.verified(slot.main());}
    catch(...){data=slot.verified(slot.previous());}
    auto meta=J::parse(data.substr(magic.size(),data.size()-magic.size()-sizeof(Cpu)));
    require(meta.at("size")==sizeof(Cpu)&&meta.at("abi")==abi&&!meta.at("boot").get<bool>(),"Incompatible snapshot");
    auto ram=(const B*)data.data()+data.size()-sizeof(Cpu)+offsetof(Cpu,ram);
    ngplusSeed.takeFrom(ram);
}
static const Slot* ngplusSourceSlot(){
    if(slots.front().exists())return &slots.front();
    const Slot* best=nullptr;
    fs::file_time_type bestTime{};
    for(size_t i=1;i<slots.size();++i){
        if(!slots[i].exists())continue;
        auto path=fs::exists(slots[i].main())?slots[i].main():slots[i].previous();
        auto t=fs::last_write_time(path);
        if(!best||t>bestTime){best=&slots[i];bestTime=t;}
    }
    return best;
}
static bool requested=false,portuguese=false;
static bool englishAvailable(){
    auto dir=runtimeDir/"generated/english";
#ifdef _WIN32
    if(!fs::is_regular_file(runtimeDir/"program_en.dll"))return false;
#elif !defined(__ANDROID__)
#ifdef LONDON_PORTABLE
    if(!fs::is_regular_file(runtimeDir/"libprogram_en.so"))return false;
#else
    if(!fs::is_regular_file(base/"libprogram_en.so"))return false;
#endif
#endif
    return fs::is_regular_file(dir/"disc.json") && fs::is_regular_file(dir/(exeHash[1]+".exe"))
        && fs::is_regular_file(dir/"disc.iso") && fs::file_size(dir/"disc.iso")==sectors*2048;
}
static bool useEnglish(const S& choice,const S& system,bool hasPortuguese){
    if(choice=="en"||(choice=="pt-BR"&&hasPortuguese))return true;
    if(choice=="ja")return false;
    return system!="ja";
}
// ---------------------------------------------------------------------------
// pt-BR external translation package (manifest-driven, portable JSON package).
// The English edition is the base; the package only adds text/glyphs in RAM.
// ---------------------------------------------------------------------------
static constexpr U kPtNameRam=0xab1c0;          // 8 cells x 16-bit, EN: 0x07XX (XX=ASCII)
static constexpr U kPtWidthTableRam=0x134f20;   // 224 bytes, code 0x20..0xFF
static constexpr U kPtFntRam=0x133e20;          // 12x12 glyph atlas bands of 21
static constexpr U kPtCodeTableRam=0x131e18;    // 1830 x 16-bit code -> glyph slot
static constexpr size_t kPtCodeTableCount=1830;
static constexpr U kPtTokenBaseRam=0x135000;    // FNT offset 0x11e0: token tables p=0x10..
static constexpr U kPtDlgOpcode=0xaa82c;
static constexpr U kPtDlgEndPtr=0xaa8d8;
static constexpr U kPtParserStateRam=0x13c23c;  // overlay text-parser state byte
static constexpr size_t kPtNameCells=8;
static constexpr int kPtMaxLinesWidthDefault=280;

struct PtGlyph {
    unsigned cp=0, code=0, baseChar=0;
    int baseWidth=0, slot=0;
    unsigned short rows[12]{};
};
struct PtStaticEntry {
    S id, context, ptUtf8;
    std::vector<B> raw;
    S pt;                 // encoded + compressed bytes (may contain 0x81..0xFF tokens)
    int blockSize=0;
    B opcode=0xA2;        // 0xA2 dialogue/script UI, 0xCB document, 0xCE reward/retry prompt
    int sizeOff=4;        // record size field: +4 (A2/CE) or +6 (CB)
};
// Rebuilt M/ page archive (newspaper/cases/items/notices/dossiers/destinations):
// full file bytes overlaid on the English disc reads of that file.
struct PtPageFile {
    S name;
    std::vector<B> data;
    U lba=0;
    bool resolved=false, ok=false;
};
// One rebuilt M/ record body (accent codes + CRLF lines). Page readers copy
// record text into their own work/window buffers; these bodies validate those
// RAM copies when the renderer reports accent bytes outside a known range.
struct PtPageText {
    S id;
    std::vector<B> raw;
};
// Lines of every rebuilt page record, indexed by their first 4 bytes, used to
// keep the page work-buffer accent range alive only while page text is there.
struct PtPageRegion {
    bool active=false, seen=false;
    size_t addr=0, size=0;
    U gp=0;
    int grace=0;
};
static PtPageRegion ptPageRegion;
struct PtDynamicEntry {
    S id, enTemplate, ptbrTemplate, fallbackPt;
    std::vector<B> rawTemplate;
    S ptTemplate; // pre-wrapped PT bytes using 0x0F as the runtime name token
    int blockSize=0;
};
struct PtMenuEntry {
    S id;
    U off=0;            // file offset of the English string in SEIRE.EXE
    std::vector<B> raw; // English bytes of the resident UI string (no NUL)
    S pt;               // encoded pt-BR bytes written over it
    int slot=0;         // available bytes including the NUL terminator
    bool range=false;   // contains accent codes that need a registered range
};
// DAT table field patch (BTL/D/*.DAT: item/skill/equipment names and help).
struct PtItemEntry {
    S file;
    U off=0;            // file offset of the field inside the DAT file
    int width=0;        // 20-byte name or 64-byte help field
    std::vector<B> en;  // English bytes in the field (no NUL)
    S pt;               // encoded pt-BR bytes (no NUL, zero padded)
};
struct PtPackage {
    bool loaded=false;
    J manifest=J::object();
    S manifestVersion;
    int maxLineWidth=kPtMaxLinesWidthDefault;
    std::vector<PtGlyph> glyphs;
    std::map<unsigned,unsigned> accentByCp;
    std::set<B> reservedAccentPrintable;
    std::map<unsigned,S> ligatures;
    std::vector<std::pair<B,S>> ligTokens;
    std::vector<unsigned> baseWidths; // optional fallback from widths_134f20.json
    std::vector<PtStaticEntry> staticEntries;
    std::vector<PtDynamicEntry> dynamicEntries;
    std::vector<PtMenuEntry> menus;
    std::vector<PtPageFile> pageFiles;
    std::vector<PtPageText> pageTexts;
    std::vector<std::vector<B>> pageLines;
    std::map<U,std::vector<size_t>> pageLineIndex;
    std::vector<PtItemEntry> itemEntries;
    S textBlob; // all runtime package strings, game-code bytes, NUL separated
    int battleEntries=0;
};
static PtPackage ptPkg;
static void ptRegisterPatchedRange(size_t addr,size_t size,const S& pt,bool menu,bool raw);
static J ptLines=J::object();

static bool ptHexDecode(const S& hx,std::vector<B>& out){
    if(hx.size()%2)return false;
    out.clear(); out.reserve(hx.size()/2);
    for(size_t i=0;i<hx.size();i+=2){
        auto hv=[](char c)->int{
            if(c>='0'&&c<='9')return c-'0';
            if(c>='a'&&c<='f')return c-'a'+10;
            if(c>='A'&&c<='F')return c-'A'+10;
            return -1;
        };
        int a=hv(hx[i]),b=hv(hx[i+1]);
        if(a<0||b<0)return false;
        out.push_back(B((a<<4)|b));
    }
    return true;
}
static S ptHexEncode(const std::vector<B>& v){
    static const char* d="0123456789abcdef";
    S out; out.resize(v.size()*2);
    for(size_t i=0;i<v.size();i++){out[2*i]=d[v[i]>>4];out[2*i+1]=d[v[i]&15];}
    return out;
}
static B ptRamByte(const Cpu& cpu,size_t addr){return cpu.ram[addr&0x1fffff];}
static S ptUtf8FromCp(unsigned cp){
    S out;
    if(cp<0x80)out.push_back(char(cp));
    else if(cp<0x800){out.push_back(char(0xC0|(cp>>6)));out.push_back(char(0x80|(cp&0x3F)));}
    else if(cp<0x10000){out.push_back(char(0xE0|(cp>>12)));out.push_back(char(0x80|((cp>>6)&0x3F)));out.push_back(char(0x80|(cp&0x3F)));}
    else{out.push_back(char(0xF0|(cp>>18)));out.push_back(char(0x80|((cp>>12)&0x3F)));out.push_back(char(0x80|((cp>>6)&0x3F)));out.push_back(char(0x80|(cp&0x3F)));}
    return out;
}
static unsigned ptBaseWidth(const Cpu& cpu,unsigned baseCode,B fallback){
    if(baseCode>=0x20&&baseCode<=0xFF){
        B w=cpu.ram[kPtWidthTableRam+baseCode-0x20];
        if(w)return w;
    }
    return fallback;
}
static int ptGlyphWidth(const Cpu& cpu,B b){
    if(b==0x0A)return 0;
    if(b>=0x20)return cpu.ram[kPtWidthTableRam+b-0x20];
    for(const auto& gl:ptPkg.glyphs)
        if(gl.code==b)return ptBaseWidth(cpu,gl.baseChar,(B)gl.baseWidth);
    return 0;
}
static S ptDecodeLigatureByte(B b,const std::map<unsigned,S>& lig){
    auto it=lig.find(b);
    return it==lig.end()?S{}:it->second;
}
static unsigned ptGlyphSlotForCode(const Cpu& cpu,unsigned code){
    for(size_t i=0;i<kPtCodeTableCount;i++){
        unsigned v=cpu.ram[kPtCodeTableRam+2*i]|(unsigned(cpu.ram[kPtCodeTableRam+2*i+1])<<8);
        if(v==code)return unsigned(i);
    }
    return unsigned(kPtCodeTableCount);
}
static bool ptEncode(const S& in,S& out){
    out.clear();
    for(size_t i=0;i<in.size();){
        unsigned char c=(unsigned char)in[i];
        unsigned cp=0; size_t adv=1;
        if(c<0x80){cp=c;adv=1;}
        else if((c&0xE0)==0xC0&&i+1<in.size()){cp=((c&0x1F)<<6)|((unsigned char)in[i+1]&0x3F);adv=2;}
        else if((c&0xF0)==0xE0&&i+2<in.size()){cp=((c&0x0F)<<12)|(((unsigned char)in[i+1]&0x3F)<<6)|((unsigned char)in[i+2]&0x3F);adv=3;}
        else if((c&0xF8)==0xF0&&i+3<in.size()){cp=((c&0x07)<<18)|(((unsigned char)in[i+1]&0x3F)<<12)|(((unsigned char)in[i+2]&0x3F)<<6)|((unsigned char)in[i+3]&0x3F);adv=4;}
        else return false;
        i+=adv;
        if(cp==0x2026){out+="...";continue;}
        if(cp<0x80){
            if(cp==0||ptPkg.reservedAccentPrintable.count((B)cp))return false;
            out.push_back((char)cp);
            continue;
        }
        auto it=ptPkg.accentByCp.find(cp);
        if(it==ptPkg.accentByCp.end())return false;
        out.push_back((char)it->second);
    }
    return true;
}
static S ptCompress(const S& enc){
    S out; out.reserve(enc.size());
    size_t i=0;
    while(i<enc.size()){
        bool found=false;
        for(const auto& [code,exp]:ptPkg.ligTokens){
            if(exp.size()<=enc.size()-i&&enc.compare(i,exp.size(),exp)==0){
                out.push_back((char)code); i+=exp.size(); found=true; break;
            }
        }
        if(!found){out.push_back(enc[i]);i++;}
    }
    return out;
}
static S ptDecompressForTest(const S& data){
    S out;
    for(unsigned char b:data){
        if(b==0x0A){out.push_back('\n');continue;}
        bool mapped=false;
        for(const auto& g:ptPkg.glyphs)if(g.code==b){out+=ptUtf8FromCp(g.cp);mapped=true;break;}
        if(mapped)continue;
        if(b>=0x81||b==0x7F||b==0x80||b==0x60){
            auto it=ptPkg.ligatures.find(b);
            if(it!=ptPkg.ligatures.end()){out+=it->second;continue;}
        }
        if(b>=0x20)out.push_back((char)b);
    }
    return out;
}
static S ptReplaceName(const S& tmpl,const S& name){
    S out; size_t pos=0;
    while(true){
        size_t at=tmpl.find("{name}",pos);
        if(at==S::npos){out+=tmpl.substr(pos);break;}
        out+=tmpl.substr(pos,at-pos);out+=name;pos=at+6;
    }
    return out;
}
static S ptSanitizeName(const S& raw){
    S out;
    for(unsigned char c:raw){
        if(out.size()>=kPtNameCells)break;
        if(c>=0x20&&c<=0x7E&&!strchr("%+;=>\\^{|",c))out.push_back((char)c);
        else out.push_back('?');
    }
    while(!out.empty()&&out.front()==' ')out.erase(out.begin());
    while(!out.empty()&&out.back()==' ')out.pop_back();
    return out;
}
static S decodePlayerName(const Cpu& cpu){
    S out;
    for(size_t i=0;i<kPtNameCells;i++){
        size_t a=kPtNameRam+2*i;
        unsigned lo=cpu.ram[a],hi=cpu.ram[a+1];
        unsigned cell=lo|(hi<<8);
        if(cell==0)break;
        // Typed English name table: each cell is 0x07XX, XX = printable ASCII.
        // (The renderer treats 0x07 as zero-width padding; other encodings are
        // outside the English edition name entry alphabet.)
        if(hi<0x20&&lo>=0x20&&lo<=0x7E)out.push_back((char)lo);
        else out.push_back('?');
    }
    return out;
}
static int ptTextWidth(const Cpu& cpu,const S& text,bool* ok=nullptr){
    S enc; bool good=ptEncode(text,enc);
    if(ok)*ok=good;
    if(!good)return std::numeric_limits<int>::max();
    S data=ptCompress(enc);
    int best=0,cur=0;
    for(unsigned char b:data){
        if(b==0x0A){best=std::max(best,cur);cur=0;}
        else cur+=ptGlyphWidth(cpu,b);
    }
    return std::max(best,cur);
}
static int ptTextWidthNoCpu(const std::vector<unsigned>& widths,const S& text){
    S enc;if(!ptEncode(text,enc))return std::numeric_limits<int>::max();
    S data=ptCompress(enc);
    int best=0,cur=0;
    for(unsigned char b:data){
        if(b==0x0A){best=std::max(best,cur);cur=0;continue;}
        int w=0;
        if(b>=0x20)w=widths[b-0x20];
        else for(const auto& gl:ptPkg.glyphs)if(gl.code==b){w=widths[gl.baseChar-0x20];break;}
        cur+=w;
    }
    return std::max(best,cur);
}
static std::vector<S> ptUtf8Chars(const S& s){
    std::vector<S> out;
    for(size_t i=0;i<s.size();){
        unsigned char c=(unsigned char)s[i]; size_t n=1;
        if((c&0xE0)==0xC0)n=2; else if((c&0xF0)==0xE0)n=3; else if((c&0xF8)==0xF0)n=4;
        if(i+n>s.size())n=1;
        out.push_back(s.substr(i,n)); i+=n;
    }
    return out;
}
static S ptWrapText(const Cpu& cpu,const S& text,int limit){
    struct Line{std::vector<S> lines;};
    std::vector<S> out;
    size_t start=0;
    while(true){
        size_t nl=text.find('\n',start);
        S para=(nl==S::npos)?text.substr(start):text.substr(start,nl-start);
        std::vector<S> words; size_t p=0;
        while(p<=para.size()){
            size_t sp=para.find(' ',p);
            S w=(sp==S::npos)?para.substr(p):para.substr(p,sp-p);
            if(!w.empty())words.push_back(w);
            if(sp==S::npos)break;
            p=sp+1;
        }
        S line;
        for(const S& word:words){
            S cand=line.empty()?word:line+" "+word;
            if(ptTextWidth(cpu,cand)<=limit){line=cand;continue;}
            if(!line.empty()){out.push_back(line);line.clear();}
            S chunk;
            for(const S& ch:ptUtf8Chars(word)){
                S c2=chunk+ch;
                if(!chunk.empty()&&ptTextWidth(cpu,c2)>limit){out.push_back(chunk);chunk=ch;}
                else chunk=c2;
            }
            line=chunk;
        }
        out.push_back(line);
        if(nl==S::npos)break;
        start=nl+1;
    }
    S result;
    for(size_t i=0;i<out.size();i++){
        if(i)result.push_back('\n');
        result+=out[i];
    }
    return result;
}
static bool ptFitDynamic(const Cpu& cpu,const PtDynamicEntry& e,const S& rawName,S& outText,S& outData,bool* usedFallback=nullptr,bool* ok=nullptr){
    if(ok)*ok=false;
    if(e.blockSize<2)return false;
    S clean=ptSanitizeName(rawName);
    std::vector<std::pair<S,bool>> attempts;
    if(!clean.empty()){
        attempts.push_back({clean,false});
        if(clean.size()>6)attempts.push_back({clean.substr(0,6),false});
        if(clean.size()>4)attempts.push_back({clean.substr(0,4),false});
        if(clean.size()>2)attempts.push_back({clean.substr(0,2),false});
    }
    S fb=e.fallbackPt.empty()?ptReplaceName(e.ptbrTemplate,S{}):e.fallbackPt;
    attempts.push_back({fb,true});
    for(const auto& [name,fallback]:attempts){
        S raw=ptReplaceName(e.ptbrTemplate,name);
        S wrapped=ptWrapText(cpu,raw,ptPkg.maxLineWidth);
        S enc; if(!ptEncode(wrapped,enc))continue;
        S data=ptCompress(enc);
        if(int(data.size())+1>e.blockSize)continue;
        if(enc.find('\0')!=S::npos)continue;
        bool tokOk=true;
        for(unsigned char b:data){
            if(b==0xDA){tokOk=false;break;}
            if(b>=0x81&&!ptPkg.ligatures.count(b)){tokOk=false;break;}
        }
        if(!tokOk)continue;
        bool widthOk=true;
        size_t ls=0;
        while(ls<=wrapped.size()){
            size_t nl=wrapped.find('\n',ls);
            S line=(nl==S::npos)?wrapped.substr(ls):wrapped.substr(ls,nl-ls);
            if(ptTextWidth(cpu,line)>ptPkg.maxLineWidth){widthOk=false;break;}
            if(nl==S::npos)break;
            ls=nl+1;
        }
        if(!widthOk)continue;
        outText=wrapped;outData=data;
        if(usedFallback)*usedFallback=fallback;
        if(ok)*ok=true;
        return true;
    }
    return false;
}
static S ptDecodeEnglish(const Cpu& cpu,U start,U maxLen,int depth=0){
    S out;
    if(depth>12)return out;
    for(U i=0;i<maxLen;i++){
        B b=cpu.ram[(start+i)&0x1fffff];
        if(b==0)break;
        if(b>=0x10&&b<=0x15&&i+1<maxLen){
            B idx=cpu.ram[(start+i+1)&0x1fffff];
            U rec=kPtTokenBaseRam+U(b-0x10)*0x800+U(idx)*8;
            S part=ptDecodeEnglish(cpu,rec,8,depth+1);
            out+=part; ++i; continue;
        }
        if(b==0x0F){out+="{name}";continue;}
        if(b==0x0A||b==0x0D){out.push_back('\n');continue;}
        if(b<0x20)continue;
        if(b==0x60||b==0x7F||b==0x80||b>=0x81){
            auto it=ptPkg.ligatures.find(b);
            if(it!=ptPkg.ligatures.end()){out+=it->second;continue;}
            if(b>=0x81){out.push_back('?');continue;}
        }
        if(b>=0x20&&b<=0x7E){out.push_back((char)b);continue;}
        out.push_back('?');
    }
    return out;
}
static void loadPtPackage(const fs::path& dir){
    PtPackage pkg;
    auto safe=[&](const S& rel)->fs::path{
        require(!rel.empty()&&rel.find('\\')==S::npos&&rel[0]!='/'&&rel.find("..")==S::npos,"Unsafe package path");
        fs::path p=dir/fs::u8path(rel);
        auto norm=p.lexically_normal();
        auto baseNorm=(dir/"").lexically_normal();
        require(utf(norm).starts_with(utf(baseNorm)),"Package path escape");
        return norm;
    };
    J m=readJson(dir/"manifest.json");
    require(m.is_object()&&m.value("schema",S{})=="london-ptbr-manifest-v2","Unsupported pt-BR manifest");
    for(const char* k:{"name","description","version","author"})
        require(m.contains(k)&&m[k].is_string()&&!m[k].get<S>().empty(),S("Manifest metadata: ")+k);
    require(m.contains("compatible")&&m["compatible"].is_array(),"Manifest compatible");
    bool compat=false;
    for(const auto& v:m["compatible"])if(v.is_string()&&v.get<S>()=="SLPS01787")compat=true;
    require(compat,"Manifest lacks SLPS01787");
    require(m.contains("dependencies")&&m["dependencies"].is_array(),"Manifest dependencies");
    require(m.contains("chapters")&&m["chapters"].is_array(),"Manifest chapters");
    require(m.contains("codec")&&m["codec"].is_object(),"Manifest codec");
    const J& codec=m["codec"];
    require(codec.value("schema",S{})=="london-en-codec-v1","Codec schema");
    pkg.manifest=m;
    pkg.manifestVersion=m.value("version",S{});
    pkg.maxLineWidth=codec.value("max_line_width_px",kPtMaxLinesWidthDefault);
    require(pkg.maxLineWidth>=80&&pkg.maxLineWidth<=320,"Invalid max_line_width_px");
    auto glyphDoc=readJson(safe(codec.at("glyphs").get<S>()));
    require(glyphDoc.value("schema",S{})=="london-ptbr-glyph-pack-v1","Glyph pack schema");
    std::set<int> usedSlots;
    for(const auto& g:glyphDoc.at("glyphs")){
        PtGlyph gl;
        S cp=g.at("codepoint").get<S>();
        require(cp.size()>2&&cp[0]=='U'&&cp[1]=='+',"Bad glyph codepoint");
        gl.cp=unsigned(std::stoul(cp.substr(2),nullptr,16));
        gl.code=unsigned(g.at("code").get<int>());
        require(gl.code<=0x7E&&!(gl.code>=0x7F&&gl.code<=0xFF),"Accent code collides with high token range");
        S base=g.at("base").get<S>();
        require(!base.empty(),"Glyph base letter");
        gl.baseChar=(unsigned char)base[0];
        gl.baseWidth=g.value("base_width",0);
        gl.slot=g.at("slot").get<int>();
        int band=gl.slot/21;
        int off=384*band;
        require(off>=0x4200&&off<0x4500,"Glyph slot outside reserved FNT slab");
        require(usedSlots.insert(gl.slot).second,"Duplicate glyph slot");
        const auto& rows=g.at("rows");
        require(rows.is_array()&&rows.size()==12,"Glyph rows must be 12");
        for(int r=0;r<12;r++){
            unsigned v=rows[r].get<unsigned>();
            require(v<=0xFFF,"Glyph row out of range");
            gl.rows[r]=(unsigned short)v;
        }
        pkg.glyphs.push_back(gl);
        pkg.accentByCp[gl.cp]=gl.code;
        if(gl.code>=0x20)pkg.reservedAccentPrintable.insert((B)gl.code);
    }
    require(pkg.glyphs.size()>=26,"Glyph pack too small");
    auto lig=readJson(safe(codec.at("ligatures").get<S>()));
    require(lig.is_object(),"Ligature table");
    for(auto& [k,v]:lig.items()){
        unsigned code=unsigned(std::stoul(k,nullptr,16));
        require(v.is_string(),"Ligature expansion");
        require(code<=0xFF,"Ligature code range");
        pkg.ligatures[code]=v.get<S>();
    }
    pkg.ligatures.emplace(0x60,"...");
    pkg.ligatures.emplace(0x7F,". ");
    pkg.ligatures.emplace(0x80,", ");
    for(const auto& [code,exp]:pkg.ligatures)
        if(code>=0x81&&code!=0xDA&&exp.size()>=2)
            pkg.ligTokens.push_back({(B)code,exp});
    std::sort(pkg.ligTokens.begin(),pkg.ligTokens.end(),[](const auto& a,const auto& b){
        if(a.second.size()!=b.second.size())return a.second.size()>b.second.size();
        return a.first<b.first;
    });
    auto widthsDoc=readJson(safe(codec.at("widths").get<S>()));
    require(widthsDoc.value("schema",S{})=="london-ptbr-width-table-v1","widths_134f20 schema");
    require(widthsDoc.value("ram_address",S{})=="0x134f20","widths_134f20 address");
    const auto& widths=widthsDoc.at("widths");
    require(widths.is_array()&&widths.size()==224,"Widths must have 224 entries");
    for(const auto& w:widths)pkg.baseWidths.push_back(w.get<unsigned>());
    // Publish codec tables to the encoder/compressor while static entries are built;
    // ptPkg.loaded only becomes true once the whole package validates.
    ptPkg=pkg;
    auto chapterKeys=m.at("chapters");
    for(const auto& ch:chapterKeys){
        S rel=ch.at("file").get<S>();
        J doc=readJson(safe(rel));
        require(doc.value("schema",S{})=="london-ptbr-chapter-v1","Chapter schema");
        for(const auto& e:doc.at("dialogues")){
            S id=e.at("id").get<S>();
            S status=e.value("status",S("release"));
            if(status=="pending_glyph")continue;
            if(status=="dynamic_name"){
                PtDynamicEntry d;
                d.id=id;
                d.enTemplate=e.at("en_template").get<S>();
                d.ptbrTemplate=e.at("ptbr").get<S>();
                d.fallbackPt=e.at("fallback_pt").get<S>();
                d.blockSize=e.at("block_size").get<int>();
                if(e.contains("en_raw_template_hex")){
                    require(ptHexDecode(e["en_raw_template_hex"].get<S>(),d.rawTemplate),"Bad dynamic raw template hex");
                }
                size_t occurrences=0; size_t p=0;
                while((p=d.ptbrTemplate.find("{name}",p))!=S::npos){occurrences++;p+=6;}
                require(occurrences==1,"Dynamic template needs one {name}");
                require(d.fallbackPt.find("{name}")==S::npos,"Dynamic fallback must not contain {name}");
                require(d.blockSize>=2,"Dynamic block size");
                require(!d.rawTemplate.empty(),"Dynamic raw template hex required");
                // Pre-build the block template with the English game's 0x0F player-name
                // token: the game's own text formatter substitutes the typed name from
                // the player-name table and computes its real width. Line breaks were
                // chosen at build time from width table 0x134f20 for every legal name.
                S token(1,'\x0F');
                S withToken=ptReplaceName(d.ptbrTemplate,token);
                S encT;
                require(ptEncode(withToken,encT),"Cannot encode dynamic template "+id);
                d.ptTemplate=ptCompress(encT);
                require(d.ptTemplate.find('\0')==S::npos,"Dynamic template contains NUL "+id);
                for(unsigned char b:d.ptTemplate){
                    require(b!=0xDA,"Excluded token 0xDA in "+id);
                    require(b<0x81||pkg.ligatures.count(b),"Undefined high token in "+id);
                }
                require(int(d.ptTemplate.size())+1<=d.blockSize,"Dynamic template overflows block: "+id);
                // Conservative layout audit: every line with the widest legal 8-char
                // name must stay within the bubble budget; otherwise the template
                // must carry explicit breaks independent of name length.
                S wideName("WWWWWWWW");
                S wideText=ptReplaceName(d.ptbrTemplate,wideName);
                size_t ls=0;
                while(ls<=wideText.size()){
                    size_t nl=wideText.find('\n',ls);
                    S line=(nl==S::npos)?wideText.substr(ls):wideText.substr(ls,nl-ls);
                    require(ptTextWidthNoCpu(pkg.baseWidths,line)<=pkg.maxLineWidth,
                            "Dynamic template line exceeds bubble width: "+id);
                    if(nl==S::npos)break;
                    ls=nl+1;
                }
                pkg.dynamicEntries.push_back(d);
                continue;
            }
            if(!e.contains("en_raw_hex"))continue;
            PtStaticEntry s;
            s.id=id; s.context=e.value("context",S{});
            s.ptUtf8=e.at("ptbr").get<S>();
            s.blockSize=e.at("block_size").get<int>();
            s.opcode=e.value("opcode",0xA2);
            s.sizeOff=e.value("size_off",4);
            require(s.opcode==0xA2||s.opcode==0xCB||s.opcode==0xCE,"Static block opcode: "+id);
            require(s.sizeOff==(s.opcode==0xCB?6:4),"Static block size offset: "+id);
            require(ptHexDecode(e.at("en_raw_hex").get<S>(),s.raw),"Bad en_raw_hex");
            require(!s.raw.empty()&&s.blockSize>=2,"Static block data");
            S enc;
            require(ptEncode(s.ptUtf8,enc),"Cannot encode pt-BR entry "+id);
            s.pt=ptCompress(enc);
            require(int(s.pt.size())+1<=s.blockSize,"pt-BR entry overflows block: "+id);
            require(s.pt.find('\0')==S::npos,"pt-BR entry contains NUL: "+id);
            for(unsigned char b:s.pt){
                require(b!=0xDA,"Excluded ligature token 0xDA in "+id);
                require(b<0x81||pkg.ligatures.count(b),"Undefined high token in "+id);
            }
            {
                size_t ls=0;
                while(ls<=s.ptUtf8.size()){
                    size_t nl=s.ptUtf8.find('\n',ls);
                    S line=(nl==S::npos)?s.ptUtf8.substr(ls):s.ptUtf8.substr(ls,nl-ls);
                    require(ptTextWidthNoCpu(pkg.baseWidths,line)<=pkg.maxLineWidth,
                            "pt-BR line exceeds bubble width: "+id);
                    if(nl==S::npos)break;
                    ls=nl+1;
                }
            }
            pkg.staticEntries.push_back(std::move(s));
        }
    }
    auto loadVariant=[&](const char* key,const char* schema)->int{
        if(!m.contains(key))return 0;
        J doc=readJson(safe(m[key].get<S>()));
        require(doc.value("schema",S{})==schema,S("Variant schema: ")+key);
        require(doc.contains("entries")&&doc["entries"].is_array(),S("Variant entries: ")+key);
        return int(doc["entries"].size());
    };
    if(m.contains("menus")){
        J doc=readJson(safe(m["menus"].get<S>()));
        require(doc.value("schema",S{})==S("london-ptbr-menu-v1"),"Variant schema: menus");
        require(doc.contains("entries")&&doc["entries"].is_array(),"Variant entries: menus");
        for(const auto& e:doc["entries"]){
            PtMenuEntry me;
            me.id=e.at("id").get<S>();
            require(!me.id.empty(),"Menu id");
            me.off=e.at("off").get<U>();
            require(me.off>=0x800,"Menu file offset: "+me.id);
            require(ptHexDecode(e.at("en_raw_hex").get<S>(),me.raw),"Bad menu raw hex: "+me.id);
            require(!me.raw.empty(),"Empty menu pattern: "+me.id);
            {
                std::vector<B> dec;
                require(ptHexDecode(e.at("pt_raw_hex").get<S>(),dec),"Bad menu pt hex: "+me.id);
                me.pt.assign(dec.begin(),dec.end());
            }
            me.slot=e.at("slot").get<int>();
            me.range=e.value("range",false);
            require(me.slot>int(me.raw.size())&&me.slot<=2048,"Menu slot size: "+me.id);
            require(!me.pt.empty()&&int(me.pt.size())+1<=me.slot,"Menu entry overflows slot: "+me.id);
            size_t cursor=0;
            for(size_t pos=0;pos<me.pt.size();++pos){
                B b=me.pt[pos];
                // Unaccented menu strings use 05/06 + a pixel coordinate.
                // The argument is not a dictionary token; preserve it exactly.
                if(!me.range&&(b==5||b==6)){
                    while(cursor<me.raw.size()&&me.raw[cursor]!=b)++cursor;
                    require(cursor+1<me.raw.size()&&pos+1<me.pt.size()&&
                            me.raw[cursor+1]==B(me.pt[pos+1]),"Menu column: "+me.id);
                    cursor+=2;
                    ++pos;
                    continue;
                }
                require(b!=0xDA,"Excluded token 0xDA in menu "+me.id);
                require(b<0x81||pkg.ligatures.count(b),"Undefined high token in menu "+me.id);
            }
            pkg.menus.push_back(std::move(me));
        }
    }
    if(m.contains("pages")){
        J doc=readJson(safe(m["pages"].get<S>()));
        require(doc.value("schema",S{})==S("london-ptbr-page-v1"),"Variant schema: pages");
        require(doc.contains("files")&&doc["files"].is_array(),"Variant files: pages");
        require(doc.contains("entries")&&doc["entries"].is_array(),"Variant entries: pages");
        for(const auto& f:doc["files"]){
            PtPageFile pf;
            pf.name=f.at("name").get<S>();
            require(pf.name.starts_with("M/")&&pf.name.size()<=8&&pf.name.find("..")==S::npos,
                    "Page file name: "+pf.name);
            std::vector<B> dec;
            require(ptHexDecode(f.at("data_hex").get<S>(),dec),"Bad page data hex: "+pf.name);
            require(dec.size()>=64&&dec.size()<=18432,"Page file size: "+pf.name);
            require(dec.front()=='=',S("Page file header: ")+pf.name);
            pf.data.assign(dec.begin(),dec.end());
            pkg.pageFiles.push_back(std::move(pf));
        }
        std::set<S> names;
        for(const auto& pf:pkg.pageFiles)require(names.insert(pf.name).second,"Duplicate page file");
        for(const auto& e:doc["entries"]){
            if(!e.contains("pt_raw_hex"))continue;
            PtPageText t;
            t.id=e.value("id",S{});
            require(ptHexDecode(e.at("pt_raw_hex").get<S>(),t.raw),"Bad page text hex: "+t.id);
            require(!t.raw.empty()&&t.raw.size()<=4096,"Page text size: "+t.id);
            pkg.pageTexts.push_back(std::move(t));
        }
        for(const auto& t:pkg.pageTexts){
            size_t s=0;
            while(s<t.raw.size()){
                size_t e=s;
                while(e<t.raw.size()&&t.raw[e]!=0x0d&&t.raw[e]!=0x0a)e++;
                if(e-s>=6){
                    std::vector<B> line(t.raw.begin()+s,t.raw.begin()+e);
                    U key=U(line[0])|(U(line[1])<<8)|(U(line[2])<<16)|(U(line[3])<<24);
                    pkg.pageLineIndex[key].push_back(pkg.pageLines.size());
                    pkg.pageLines.push_back(std::move(line));
                }
                s=e;
                while(s<t.raw.size()&&(t.raw[s]==0x0d||t.raw[s]==0x0a))s++;
            }
        }
    }
    // "items" (item/equipment tables) and "skills" (skill/monster tables) share
    // the same per-field DAT patch layout.
    for(const char* vkey:{"items","skills"}){
        if(!m.contains(vkey))continue;
        J doc=readJson(safe(m[vkey].get<S>()));
        require(doc.value("schema",S{})==S("london-ptbr-item-v1"),S("Variant schema: ")+vkey);
        require(doc.contains("entries")&&doc["entries"].is_array(),S("Variant entries: ")+vkey);
        for(const auto& e:doc["entries"]){
            PtItemEntry it;
            it.file=e.at("file").get<S>();
            require(it.file.starts_with("BTL/D/")&&it.file.size()<64&&
                    it.file.find("..")==S::npos,"Item file: "+it.file);
            it.off=e.at("off").get<U>();
            it.width=e.at("width").get<int>();
            require(it.width==20||it.width==64,"Item width: "+it.file);
            require(ptHexDecode(e.at("en_raw_hex").get<S>(),it.en),"Bad item en hex");
            require(!it.en.empty()&&int(it.en.size())<=it.width,"Item en size: "+it.file);
            std::vector<B> ptv;
            require(ptHexDecode(e.at("pt_raw_hex").get<S>(),ptv),"Bad item pt hex");
            require(!ptv.empty()&&int(ptv.size())+1<=it.width,"Item pt overflows field: "+it.file);
            it.pt.assign(ptv.begin(),ptv.end());
            require(it.pt.find('\0')==S::npos,"Item pt NUL: "+it.file);
            for(unsigned char b:it.pt){
                require(b!=0xDA,"Excluded token 0xDA in item "+it.file);
                require(b<0x81||pkg.ligatures.count(b),"Undefined high token in item "+it.file);
            }
            pkg.itemEntries.push_back(std::move(it));
        }
    }
    // If both variants carry the same DAT slot (the items table used to also
    // include the skill/monster tables), keep it once, preferring the later
    // "skills" variant so its reviewed text wins.
    {
        std::map<std::pair<S,U>,size_t> last;
        for(size_t i=0;i<pkg.itemEntries.size();i++)
            last[{pkg.itemEntries[i].file,pkg.itemEntries[i].off}]=i;
        std::vector<PtItemEntry> merged;
        merged.reserve(last.size());
        for(size_t i=0;i<pkg.itemEntries.size();i++)
            if(last[{pkg.itemEntries[i].file,pkg.itemEntries[i].off}]==i)
                merged.push_back(std::move(pkg.itemEntries[i]));
        pkg.itemEntries=std::move(merged);
    }
    pkg.battleEntries=loadVariant("battles","london-ptbr-battle-v1");
    // Every runtime string the guest may copy into its own work buffers, in
    // game-code bytes separated by NUL, so the module can recognise copied
    // accent bytes on the first parse.
    pkg.textBlob.clear();
    {
        std::array<bool,256> accentCode{};
        for(const auto& gl:pkg.glyphs)if(gl.code<256)accentCode[gl.code]=true;
        // Only strings carrying real accent codes help the renderer recognise
        // copied accents. Unaccented menu strings hold layout control bytes
        // 0x05/0x06, which share the ã/é accent codes: adding them here makes
        // the guest parser draw those controls as glyphs (garbage before menu
        // titles that start with 05/06 + position).
        auto hasAccent=[&](const S& t){
            for(unsigned char c:t)if(accentCode[c])return true;
            return false;
        };
        auto addBlob=[&](const S& t,bool accented){
            if(t.empty()||!accented)return;
            pkg.textBlob.append(t);
            pkg.textBlob.push_back('\0');
        };
        for(const auto& s:pkg.staticEntries)addBlob(s.pt,hasAccent(s.pt));
        for(const auto& d:pkg.dynamicEntries)addBlob(d.ptTemplate,hasAccent(d.ptTemplate));
        for(const auto& me:pkg.menus)addBlob(me.pt,me.range);
        for(const auto& it:pkg.itemEntries)addBlob(it.pt,hasAccent(it.pt));
        for(const auto& p:pkg.pageTexts){S t((const char*)p.raw.data(),p.raw.size());addBlob(t,hasAccent(t));}
        for(const auto& l:pkg.pageLines){S t((const char*)l.data(),l.size());addBlob(t,hasAccent(t));}
    }
    pkg.loaded=true;
    ptPkg=std::move(pkg);
}
static void loadPortuguese(){
    ptLines=J::object();
    try{
        auto rows=readJson(base/"translations/pt-BR/lines.json");
        if(rows.is_object())for(auto& [key,value]:rows.items()){
            if(key.size()!=64||key.find_first_not_of("0123456789abcdef")!=S::npos||!value.is_string())continue;
            const auto& text=value.get_ref<const S&>();
            if(!text.empty()&&text.size()<=2048&&text.find(char(0))==S::npos)ptLines[key]=text;
        }
    }catch(const std::exception& e){SDL_Log("pt-BR lines: %s",e.what());}
    try{
        if(!ptLines.empty())loadPtPackage(base/"translations/pt-BR");
    }catch(const std::exception& e){
        SDL_Log("pt-BR package: %s",e.what());
        ptPkg=PtPackage{};
        if(portuguese)require(false,S("pt-BR package: ")+e.what());
    }
}
static void indexSlots(){
    // Slot 0 is the game's automatic save, kept in its own directory. The
    // manual save command refuses it; slots 1..6 (plus legacy mirrors) follow.
    slots={{root/"autosave",false}};
    auto owners=root/"shared-slots.txt";
    S old=fs::exists(owners)?readFile(owners,64):"",mapping;
    std::vector<Slot> extra;
    for(int i=0;i<6;i++){
        S name=i==0?"":i==1?"reserve":"slot"+std::to_string(i+1);
        Slot jp{root/name,false},en{root/"cabal-1.2.2"/name,true};
        bool first=en.exists()&&(!jp.exists()||(old.size()==6?old[i]=='E':requested));
        mapping+=first?'E':'J';
        slots.push_back(first?en:jp);
        if(jp.exists()&&en.exists())extra.push_back(first?jp:en);
    }
    if(old.empty()&&!extra.empty())writeFile(owners,mapping);
    slots.insert(slots.end(),extra.begin(),extra.end());
}
static std::map<U,S> overrides;
static unsigned debugReadCalls=0;
// Instant loads: once a map/battle/chapter transition starts fading, the
// remaining fade frames run back-to-back in the same host tick without
// rendering the intermediate frames. Game logic still executes every tick
// (with neutral input) so saves, unlocks and CD reads stay in order. Only
// changing fades are fast-forwarded: static dark overlays (battle result
// screen at fade 32, menus waiting for input) keep their own pacing.
// LONDON_NO_FAST_LOAD=1 restores the original frame-by-frame pacing.
static const bool fastLoad=[](){const char* e=SDL_getenv("LONDON_NO_FAST_LOAD");return !(e&&*e);}();
static bool fastLoadResume=false;
static int fastLoadLastFade=0;
static constexpr int kFastLoadMaxFrames=240;
// pt-BR runtime patching timers (enabled with LONDON_PT_PERF=1). Used by
// tools/dev/bench_menus.cpp to profile the host-side menu cost per frame.
static const bool ptPerfEnabled=[](){const char* e=SDL_getenv("LONDON_PT_PERF");return e&&*e;}();
static double ptPerfPatchMenuMs=0,ptPerfScanBlocksMs=0,ptPerfScanItemsMs=0,ptPerfSyncMs=0;
static unsigned long ptPerfPatchMenuCalls=0,ptPerfScanBlocksCalls=0,ptPerfScanItemsCalls=0,ptPerfSyncCalls=0;
static inline double ptPerfMs(){return std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();}
struct PtPerfTimer{
    double& acc;unsigned long& calls;double t0;bool on;
    PtPerfTimer(double& a,unsigned long& c):acc(a),calls(c),t0(ptPerfEnabled?ptPerfMs():0.0),on(ptPerfEnabled){if(on)calls++;}
    ~PtPerfTimer(){if(on)acc+=ptPerfMs()-t0;}
};
// Overlay the rebuilt pt-BR M/ page archive on English disc reads. The page
// handlers load the whole file into their own work buffer via the CD read
// HLE, so replacing the sectors is enough for every page screen to parse the
// pt-BR records. The English file LBA comes from the loaded module table.
static S ptOverlayPageRead(U sector,S data){
    if(!ptPkg.loaded||ptPkg.pageFiles.empty())return data;
    size_t total=data.size();
    size_t count=(total+2047)/2048;
    for(auto& pf:ptPkg.pageFiles){
        if(!pf.resolved){
            pf.resolved=true;pf.ok=false;
            auto& files=module(true).files;
            auto it=files.find(pf.name);
            if(it!=files.end()){pf.lba=it->at(0).get<U>();pf.ok=true;}
        }
        if(!pf.ok)continue;
        size_t pages=(pf.data.size()+2047)/2048;
        U first=std::max(sector,pf.lba);
        U last=std::min<U>(U(sector+count),U(pf.lba+pages));
        for(U sec=first;sec<last;sec++){
            size_t off=size_t(sec-pf.lba)*2048;
            size_t dst=size_t(sec-sector)*2048;
            size_t lim=std::min<size_t>(2048,total>dst?total-dst:0);
            for(size_t i=0;i<lim;i++){
                size_t k=off+i;
                data[dst+i]=k<pf.data.size()?(char)pf.data[k]:0;
            }
        }
    }
    return data;
}
static void ptInvalidateScanSnapshot();
#include "src/runtime/guide.inc"
struct Game{
    Cpu cpu{};
    bool english;
    bool refreshView=true;
    int lba=-1;
    bool fresh=true;
    int lastChapter=-1, pendingChapterStart=-1, lastMapId=-1;
    bool armed=false, inBattle=false, pendingArea=false, pendingBattle=false;
    bool ptMenusPatched=false;
    // pt-BR runtime patching is incremental: scan RAM only after a disc read,
    // load or rewind may have introduced new script/dialogue blocks.
    bool ptDirty=true;
    uint64_t ptActiveSig=0;
    std::map<U,std::array<U,4>> events;
    std::set<U> enabled,pending;
    Game(bool en):english(en){
        ptInvalidateScanSnapshot();
        auto& exe=module(en).exe;
        auto& m=cpu;
        m.pc=word(exe.data()+16);m.next=m.pc+4;
        U size=word(exe.data()+28);
        require(size+2048<=exe.size(),"Bad executable length");
        memset(m.ram,0xa5,sizeof m.ram);
        memcpy(m.at(word(exe.data()+24),size),exe.data()+2048,size);
        put((B*)&m+2098932,0x14802000);
        m.r[29]=0x801fff00;
        memCards.installKernel(m);
    }
    int run(U budget,U stop=0xffffffff){return module(english).execute(&cpu,budget,stop);}
    void deliverEvent(U dev,U spec){
        std::vector<U> keys(enabled.begin(),enabled.end());
        bool log=std::getenv("LONDON_LOG_CARD")!=nullptr;
        if(log)fprintf(stderr,"CARD deliver dev=%x spec=%x enabled=%zu\n",dev,spec,keys.size());
        for(U k:keys){
            auto it=events.find(k);
            if(it==events.end())continue;
            auto [d,s,mode,handler]=it->second;
            if(d!=dev||s!=spec)continue;
            if(mode==0x1000){if(handler)interrupt(handler,true);}
            else pending.insert(k);
        }
        if(log){
            U base=0x800e8920;
            fprintf(stderr,"CARD flags after:");
            for(U i=0;i<8;i++)fprintf(stderr," %x",word(cpu.ram+((base+4*i)&0x1fffff)));
            fprintf(stderr,"\n");
        }
    }
    bool service(){
        auto& m=cpu;
        U a=m.r[4],fn=m.r[9];
        if(m.pc==0xb0&&fn==8&&(a==0xf4000001||a==0xf0000011)){
            U i=0xf1000001;
            while(events.contains(i))++i;
            require(i<=0xf1000020,"Event capacity");
            events[i]={a,m.r[5],m.r[6],m.r[7]};m.resume(i);
        }else if(m.pc==0xb0&&events.contains(a)&&(fn==9||fn==11||fn==12||fn==13)){
            U v=1;
            if(fn==12)enabled.insert(a);
            else{
                if(fn==11)v=pending.count(a);else enabled.erase(a);
                pending.erase(a);
                if(fn==9)events.erase(a);
            }
            m.resume(v);
        }else if(memCards.service(m,[&](U dev,U spec){deliverEvent(dev,spec);})){
        }else return false;
        return true;
    }
    void interrupt(U handler,bool card=false){
        auto& m=cpu;
        const bool ilog=std::getenv("LONDON_LOG_CARD")!=nullptr;
        if(ilog)fprintf(stderr,"CARD interrupt handler=%08x card=%d pc=%08x ra=%08x\n",handler,int(card),m.pc,m.r[31]);
        if(!card&&!m.hook)return;
        U before[39];memcpy(before,&m,sizeof before);
        U old=m.enabled;
        m.pc=handler;m.next=handler+4;m.pending=0;m.r[31]=0xfffffff0;
        if(!card){m.r[29]=word(m.at(m.hook+4));m.enabled=0;}
        int rc=0;
        for(int i=0;i<8192;i++){
            rc=run(300000,0xfffffff0);
            if(rc==8)break;
            if(rc!=1){
                if(ilog)fprintf(stderr,"CARD interrupt iter=%d rc=%d pc=%08x ra=%08x fn=%x\n",i,rc,m.pc,m.r[31],m.r[9]);
                break;
            }
            if(!service())break;
        }
        m.enabled=old;
        if(ilog&&rc!=8)fprintf(stderr,"CARD interrupt failed rc=%d pc=%08x ra=%08x enabled_old=%x\n",rc,m.pc,m.r[31],old);
        require(rc==8,"Interrupt failed");
        memcpy(&m,before,sizeof before);
    }
    S read(U sector,U n){
        debugReadCalls++;
        ptDirty=true;
        S data=module(english).read(sector,n);
        if(english!=requested&&data.starts_with("##SSX No=")){
            auto& target=module(requested);
            auto next=target.read(sector,n);
            require(next.compare(0,16,data,0,16)==0,"Scene mismatch");
            auto table=target.read(1306,2),font=target.read(1308,17);
            const auto& src=module(english).exe;
            for(size_t i=2048;i<src.size();i++){
                B& b=cpu.ram[0x10000+i-2048];
                if(b==B(src[i]))b=B(target.exe[i]);
            }
            memcpy(cpu.at(0x131e18),table.data(),3660);
            memcpy(cpu.at(0x133e20),font.data(),33824);
            refreshView=true;
            english=requested;
            ptMenusPatched=false;
            data=std::move(next);
        }
        if(!english)for(U i=0;i<n;i++)
            if(overrides.contains(sector+i))memcpy(data.data()+i*2048,overrides.at(sector+i).data(),2048);
        if(english)data=ptOverlayPageRead(sector,std::move(data));
        return data;
    }
    void cd(){
        auto& m=cpu;
        U a=m.r[4],b=m.r[5],n=m.r[6];
        switch(m.pc){
        case 0x8007b1dc:lba=-1;break;
        case 0x8007d23c:{
            auto p=(const char*)m.at(b,128);
            S name(p,std::find(p,p+128,0)),key=name;
            std::replace(key.begin(),key.end(),'\\','/');
            key.erase(0,key.find_first_not_of('/'));
            if(key.ends_with(";1"))key.resize(key.size()-2);
            guideNoteDiscOpen(key);
            auto& files=module(english).files;
            if(!files.contains(key)){m.resume(0);return;}
            U pos=files[key][0].get<U>()+150;
            auto out=m.at(a,24);
            out[0]=bcd(pos/4500);out[1]=bcd(pos/75%60);out[2]=bcd(pos%75);out[3]=0;
            put(out+4,files[key][1]);
            if(english&&ptPkg.loaded)for(const auto& pf:ptPkg.pageFiles)
                if(pf.name==key&&pf.data.size()>size_t(files[key][1].get<U>()))
                    put(out+4,U(pf.data.size()));
            name=name.substr(name.find_last_of('\\')+1);name.resize(16,0);
            memcpy(out+8,name.data(),16);m.resume(a);return;
        }
        case 0x8007b5d4:case 0x8007b498:{
            auto p=m.at(b,3);require(a==2,"CD command");
            lba=(decimal(p[0])*60+decimal(p[1]))*75+decimal(p[2])-150;break;
        }
        case 0x8007b430:if(b)*m.at(b,1)=2;m.resume(2);return;
        case 0x8007e1dc:{
            require(lba>=0&&(n==0||n==128),"CD mode");
            U startLba=U(lba);
            auto data=read(lba,a);
            guideNoteDiscRead(startLba,data,english);
            memcpy(m.at(b,data.size()),data.data(),data.size());
            if(english&&ptPkg.loaded)for(const auto& pf:ptPkg.pageFiles)
                if(pf.ok&&startLba==pf.lba&&pf.data.size()<=data.size()){
                    ptRegisterPatchedRange(size_t(b&0x1fffff),pf.data.size(),
                        S((const char*)pf.data.data(),pf.data.size()),false,true);
                    // The page handler loaded its archive at work+6292; register
                    // the scratch/text half of that work buffer (body text at
                    // work+148, titles above) before the first text sprite is
                    // drawn, so accent codes are active immediately.
                    size_t dest=size_t(b&0x1fffff);
                    if(dest>=6292&&dest-6292+6292<=0x200000){
                        U gpReg=m.r[28]&0x1fffff;
                        ptPageRegion={true,false,dest-6292,6292,gpReg,180};
                    }
                }
            lba+=a;break;
        }
        case 0x8007e2dc:m.resume(0);return;
        default:throw std::runtime_error("CD callback");
        }
        m.resume(1);
    }
    void save(const Slot& slot){
        flushPendingSaves();
        S data=savePayload();
        data+=mac(slot.key(true),data);
        if(fs::exists(slot.main())){
            bool valid=true;
            try{slot.verified(slot.main());}
            catch(...){valid=false;slot.verified(slot.previous());}
            if(valid)writeFile(slot.previous(),readFile(slot.main()));
        }
        writeFile(slot.main(),data);
    }
    S savePayload(){
        J ev=J::object();
        for(auto& [id,v]:events)ev[std::to_string(id)]=v;
        J meta={{"abi",abi},{"size",sizeof cpu},{"boot",false},{"english",english},
                {"events",ev},{"enabled",enabled},{"pending",pending},{"lba",lba<0?J(nullptr):J(lba)}};
        S data=magic+meta.dump();
        data.append((const char*)&cpu,sizeof cpu);
        return data;
    }
    void saveInBackground(const Slot& slot,const std::vector<B>* preview=nullptr){
        PendingSave job;
        job.dir=slot.dir;job.legacy=slot.legacy;
        job.payload=savePayload();
        job.key=slot.key(true);
        if(preview)job.preview=S((const char*)preview->data(),preview->size());
        enqueuePendingSave(std::move(job));
    }
    void load(const Slot& slot){
        flushPendingSaves();
        refreshView=true;
        S data;
        try{data=slot.verified(slot.main());}
        catch(...){data=slot.verified(slot.previous());}
        auto meta=J::parse(data.substr(magic.size(),data.size()-magic.size()-sizeof cpu));
        require(meta.at("size")==sizeof cpu&&meta.at("abi")==abi&&!meta.at("boot").get<bool>(),"Incompatible snapshot");
        bool en=meta.value("english",slot.legacy);
        module(en);
        std::map<U,std::array<U,4>> ev;
        for(auto& [id,v]:meta.at("events").items())ev[std::stoul(id)]=v.get<std::array<U,4>>();
        auto active=meta.at("enabled").get<std::set<U>>();
        auto queue=meta.at("pending").get<std::set<U>>();
        lba=meta.at("lba").is_null()?-1:meta.at("lba").get<int>();
        events=std::move(ev);enabled=std::move(active);pending=std::move(queue);
        memcpy(&cpu,data.data()+data.size()-sizeof cpu,sizeof cpu);
        memCards.installKernel(cpu);
        english=en;
        resetTracking();
    }
    void resetTracking(){
        ptInvalidateScanSnapshot();
        fresh=false;lastChapter=-1;pendingChapterStart=-1;lastMapId=-1;
        armed=false;inBattle=false;pendingArea=false;pendingBattle=false;
        ptMenusPatched=false;
        ptDirty=true;ptActiveSig=0;
    }
    int modeValue()const{return int(word(cpu.ram+0xaa85c));}
    int chapterValue()const{return int(word(cpu.ram+0xaa840));}
    int mapValue()const{return int(cpu.ram[0xba71a]|(U(cpu.ram[0xba71b])<<8));}
    int fadeValue()const{return int(cpu.ram[0xaa60b]);}
    void saveAutomatic(){
        // The automatic save only ever writes slot 0 (or the separate replay
        // autosave during a chapter replay), never a manual slot. The frame
        // and preview are captured now; the files are written in background.
        const Slot target=replayChapter>=0?replaySlot():slots.front();
        std::vector<B> shot(230400,0);
        module(english).rgb(&cpu,shot.data());
        saveInBackground(target,&shot);
    }
    void saveChapterStart(int chapter){
        if(chapter<0||chapter>=kChapterCount)return;
        auto slot=chapterSlot(chapter);
        if(replayChapter>=0&&slot.exists())return;
        saveInBackground(slot);
    }
    // New Game+ carries the player's progression into the freshly started
    // campaign once the Prologue reaches its stable opening frame.
    void applyNgplusSeed(){
        if(!ngplusSeed.pending)return;
        memcpy(cpu.ram+kNgplusPartyRam,ngplusSeed.party.data(),kNgplusPartySize);
        memcpy(cpu.ram+kNgplusSkillsRam,ngplusSeed.skills.data(),kNgplusSkillsSize);
        memcpy(cpu.ram+kNgplusDataRam,ngplusSeed.data.data(),kNgplusDataSize);
        ngplusSeed.pending=false;
        ptDirty=true;ptActiveSig=0;refreshView=true;
    }
    void advanceProgress(unsigned events){
        const bool replaying=replayChapter>=0;
        int mode=modeValue();
        int chapter=chapterValue();
        if(chapter<0||chapter>=kChapterCount)chapter=-1;
        int fade=int(cpu.ram[0xaa60b]);
        int map=mapValue();
        guideObserve(cpu.ram,mode,chapter);
        bool stable=(mode==1&&fade<32);
        if(events&1u)pendingArea=true;
        if(events&2u){pendingBattle=true;inBattle=false;}
        if(mode==6)inBattle=true;
        else if(inBattle){
            inBattle=false;
            if(mode!=7&&mode!=9&&mode!=10)pendingBattle=true;
        }
        if(mode==10&&chapter>=0)unlockChapter(chapter);
        if(!armed){
            if(!stable)return;
            armed=true;
            lastMapId=map;
            pendingArea=false;
            if(lastChapter<0)lastChapter=chapter;
            if(fresh){
                fresh=false;
                if(chapter>=0)pendingChapterStart=chapter;
            }else if(chapter>=0&&!chapterSlot(chapter).exists()){
                pendingChapterStart=chapter;
            }
            return;
        }
        if(map!=lastMapId){lastMapId=map;pendingArea=true;}
        if(chapter>=0&&chapter!=lastChapter){
            int old=lastChapter;
            if(old>=0&&chapter>old)unlockChapter(old);
            lastChapter=chapter;
            if(!replaying)pendingChapterStart=chapter;
            else if(!chapterSlot(chapter).exists())pendingChapterStart=chapter;
        }
        if(stable&&pendingChapterStart>=0){
            int c=pendingChapterStart;pendingChapterStart=-1;
            if(c==chapter){
                if(c==0&&ngplusSeed.pending){
                    applyNgplusSeed();
                    saveChapterStart(0);
                    saveAutomatic();
                }else saveChapterStart(c);
            }
        }
        bool automatic=false;
        if(stable&&pendingArea){pendingArea=false;automatic=true;}
        if(pendingBattle&&!inBattle&&mode!=6&&mode!=7&&mode!=9&&mode!=10&&(mode==1||mode==0)){
            pendingBattle=false;automatic=true;
        }
        if(automatic)saveAutomatic();
    }
    bool tick(U keys,B* rgb,short* pcm,bool present=true,bool mix=true){
        auto& m=cpu;
        if(m.pad)put(m.at(m.pad),~keys);
        U stop=0x8007070c;
        (void)takeGameEvents(english);
        memCards.flush(m,[&](U dev,U spec){deliverEvent(dev,spec);});
        unsigned events=0;
        for(int i=0;i<4096;i++){
            int rc=run(100000,stop);
            events|=takeGameEvents(english);
            if(rc==7){
                if(m.enabled&&(m.mask&1)&&m.hook){
                    U handler=word(m.at(m.hook-0x34));
                    if(handler)interrupt(handler);
                }
                if(mix)module(english).audio(&m,pcm);
                if(present)module(english).rgb(&m,rgb);
                advanceProgress(events);
                return false;
            }
            if(rc==8){
                if(slots[0].exists()){
                    load(slots[0]);memset(pcm,0,2940);
                    module(english).rgb(&m,rgb);
                    return true;
                }
                stop=0xffffffff;
            }else if(rc==10){
                U ch=(m.dicr&(1<<25))?1:4;
                m.dicr&=~(1u<<(24+ch));
                U handler=word(m.at(0xa9b70+4*ch));
                require(handler!=0,"Unregistered DMA");
                interrupt(handler);
            }else if(rc==9)cd();
            else if(rc!=1||!service()){
                char msg[128];snprintf(msg,sizeof msg,"Runtime %d PC %08X RA %08X",rc,m.pc,m.r[31]);
                throw std::runtime_error(msg);
            }
        }
        throw std::runtime_error("Callback budget exceeded");
    }
};

static std::unique_ptr<Game> game;
// Own complete machine snapshots, never a save file. The expanded view
// also needs its pixels because the renderer caches geometry outside Cpu.
struct PastFrame {
    Game machine;
    int width,height;
    std::vector<B> pixels;
    S caption;
    PastFrame(const Game& g,int w,int h,const B* rgb,const S& text):
        machine(g),width(w),height(h),pixels(rgb,rgb+size_t(w)*h*3),caption(text){}
};
// Ten snapshots per second, at most ~234 MiB including wide frames.
static constexpr size_t kHistoryLimit=60;
static std::deque<PastFrame> history;
static unsigned elapsedTicks=0, rewindWait=0;
static void clearHistory(){
    history.clear();
    elapsedTicks=rewindWait=0;
}
static J lines,packages=J::array(),warnings=J::array();
static std::vector<S> selected;
static std::map<S,fs::path> folders;
static void scan(){
    folders.clear();
    fs::create_directories(root/"mods");
    folders["pt-BR"]=base/"translations/pt-BR";
    for(auto& e:fs::directory_iterator(root/"mods")){
        auto id=utf(e.path().filename());
        if(e.is_directory()&&!e.is_symlink()&&id!="pt-BR"&&id!="en-US")folders[id]=e.path();
    }
}
static void packagesLoad(){
    J list=J::array(),errors=J::array(),subs=J::object();
    std::map<S,J> meta;
    std::map<U,S> sectorsOut;
    auto has=[](const S& id){return std::find(selected.begin(),selected.end(),id)!=selected.end();};
    for(auto& [id,dir]:folders){
        try{
            auto obj=readJson(dir/"manifest.json");
            auto valid=obj.at("compatible").get<std::vector<S>>();
            require(std::find(valid.begin(),valid.end(),"SLPS01787")!=valid.end(),"SLPS01787");
            for(auto k:{"name","description","version","author"})require(obj.at(k).is_string(),"metadata");
            require(obj.at("dependencies").is_array(),"dependencies");
            list.push_back({{"id",id},{"name",obj["name"]},{"description",obj["description"]},
                            {"enabled",has(id)},{"priority",obj.value("priority",0)}});
            meta[id]=obj;
        }catch(...){errors.push_back(id);}
    }
    auto ordered=selected;
    for(auto& id:ordered)require(meta.contains(id),"Unknown package: "+id);
    std::sort(ordered.begin(),ordered.end(),[&](const S& a,const S& b){
        return std::pair(meta[a].value("priority",0),a)<std::pair(meta[b].value("priority",0),b);
    });
    std::set<S> active,done;
    auto apply=[&](auto& self,const S& id)->void{
        if(done.contains(id))return;
        require(has(id)&&active.insert(id).second,"Dependency: "+id);
        auto& obj=meta.at(id);
        for(auto& dep:obj["dependencies"])self(self,dep.get<S>());
        auto safe=[&](const S& name,const S& suffix){
            auto path=folders.at(id)/fs::u8path(name);
            require(!name.empty()&&name.ends_with(suffix)&&name.find_first_of("/\\:")==S::npos
                &&fs::is_regular_file(path)&&!fs::is_symlink(path),"Invalid package file");
            return path;
        };
        if(obj.contains("subtitles")){
            auto rows=readJson(safe(obj["subtitles"],".json"));
            for(auto& [key,value]:rows.items()){
                require(key.size()==64&&value.is_string()&&value.template get_ref<const S&>().size()<=2048,"Subtitle");
                if(value=="")continue;
                if(subs.contains(key))errors.push_back(key.substr(0,16)+" / "+id);
                subs[key]=value;
            }
        }
        if(obj.contains("textures"))for(auto& [name,file]:obj["textures"].items()){
            require(name.ends_with(".TIM"),"TIM only");
            auto& jp=module(false);
            auto info=jp.files.at(name);
            U l=info[0],size=info[1];
            auto raw=jp.read(l,(size+2047)/2048);
            S data=readFile(safe(file,".tim"),1048576);
            require(data.size()==size&&size>=20&&word(data.data())==16&&data.compare(0,8,raw,0,8)==0,"TIM header");
            size_t off=8;
            for(int i=0;i<((data[4]&8)?2:1);i++){
                require(off+12<=size&&data.compare(off,12,raw,off,12)==0,"TIM layout");
                U length=word(data.data()+off);
                require(length>=12&&length<=size-off,"TIM length");
                off+=length;
            }
            require(data.compare(off,size-off,raw,off,size-off)==0,"TIM padding");
            raw.replace(0,size,data);
            if(sectorsOut.contains(l))errors.push_back(name+" / "+id);
            for(size_t j=0;j<raw.size();j+=2048)sectorsOut[l++]=raw.substr(j,2048);
        }
        done.insert(id);
    };
    for(auto& id:ordered)apply(apply,id);
    lines=std::move(subs);packages=std::move(list);warnings=std::move(errors);overrides=std::move(sectorsOut);
}
// Match the existing JP-keyed subtitles to Cabal records without switching
// the game's font, executable or resident menu data at a scene boundary.
static bool ptRecord(const B* p){return p[0]==0xa2 && p[1]<=4;}
// CB document blocks (size at +6) and CE prompt blocks (size at +4) carry the
// same 10-byte header + text + 00 0a trailer layout as A2 dialogue.
static bool ptBlockAt(const B* ram,size_t h,B opcode,int sizeOff,size_t size){
    if(h+12+size>0x200000)return false;
    if(ram[h]!=opcode)return false;
    if(opcode==0xa2||opcode==0xce){if(ram[h+1]>4)return false;}
    else if(ram[h+1]!=0)return false;
    return size_t(word(ram+h+sizeOff)&0xffff)==size;
}
static bool ptRangeHeaderOk(const B* ram,size_t h,size_t size){
    B op=ram[h];
    if(op==0xa2||op==0xce)return ram[h+1]<=4&&size_t(word(ram+h+4)&0xffff)==size;
    if(op==0xcb)return ram[h+1]==0&&size_t(word(ram+h+6)&0xffff)==size;
    return false;
}
static const std::set<std::pair<S,S>>& englishCaptionKeys(){
    static const auto keys=[]{
        std::set<std::pair<S,S>> result;
        if(ptLines.empty()||!fs::is_regular_file(japanDisc()))return result;
        auto& jp=module(false);
        auto& en=module(true);
        for(const auto& [name,entry]:jp.files.items()){
            if(!name.starts_with("S/")||!en.files.contains(name)||en.files.at(name)!=entry)continue;
            U size=entry.at(1),lba=entry.at(0);
            if(size>1024*2048)continue;
            auto a=jp.read(lba,(size+2047)/2048),b=en.read(lba,(size+2047)/2048);
            for(size_t i=0;i+12<=size;++i){
                auto src=(const B*)a.data()+i;
                if(!ptRecord(src))continue;
                U n=word(src+4)&65535;
                if(n<4||n>2048||i+n+12>size||src[10+n]||src[11+n]!=10)continue;
                if(b.compare(i,2,a,i,2)||b.compare(i+4,2,a,i+4,2))continue;
                auto id=hexDigest(a.substr(i+10,n));
                if(!ptLines.contains(id))continue;
                // Distinct JP choices can share the very same English Yes/No.
                result.emplace(hexDigest(b.substr(i+10,n)),id);
            }
        }
        return result;
    }();
    return keys;
}
static S dialogue(const Game& current){
    auto& ram=current.cpu.ram;
    if((current.english&&!portuguese)||ram[0xaa82c]!=0xa2)return "";
    int end=word(ram+0xaa8d8)&0x1fffff;
    if(end<12||(!current.english&&(ram[end-2]!=0||ram[end-1]!=10)))return "";
    for(int a=end-12;a>=std::max(0,end-2060);a-=2){
        if(ptRecord(ram+a)&&a+12+int(word(ram+a+4)&65535)==end)
            return S((char*)ram+a+10,end-a-12);
    }
    return "";
}
static S captionFor(const Game& current){
    auto raw=dialogue(current);
    if(raw.empty())return {};
    auto id=hexDigest(raw);
    if(current.english)return {}; // bubble replacement only; no lower subtitles on English base
    if(portuguese && ptLines.contains(id))return ptLines.at(id).get<S>();
    return lines.is_object()?lines.value(id,S{}):S{};
}
// ---------------------------------------------------------------------------
// Runtime text patching: accented glyph pack (from translations/pt-BR/codec),
// static blocks (manifest chapters) and the dynamic player-name builder.
// ---------------------------------------------------------------------------
struct PtPatchedRange{size_t addr=0,size=0;S pt;bool menu=false;bool raw=false;};
struct PtExtraAccent{U addr=0;B byte=0;};
static std::vector<PtPatchedRange> ptPatchedRanges;
static std::vector<PtExtraAccent> ptExtraAccents;
static void ptRegisterPatchedRange(size_t addr,size_t size,const S& pt,bool menu=false,bool raw=false){
    for(auto& r:ptPatchedRanges)if(r.addr==addr){r.size=size;r.pt=pt;r.menu=menu;r.raw=raw;return;}
    ptPatchedRanges.push_back({addr,size,pt,menu,raw});
}
static void ptConfigureRuntimeCodes(Game& g){
    if(!g.english)return;
    auto& mod=module(true);
    if(mod.ptbrConfigureTexts){
        static Module* textModule=nullptr;
        static const void* textData=nullptr;
        if(textModule!=&mod||textData!=ptPkg.textBlob.data()){
            mod.ptbrConfigureTexts(ptPkg.textBlob.empty()?nullptr:(const B*)ptPkg.textBlob.data(),
                                   int(ptPkg.textBlob.size()));
            textModule=&mod;textData=ptPkg.textBlob.data();
        }
    }
    // The glyph hook only depends on the package and on the guest width table
    // (0x134f20, 224 bytes). Reconfigure only when either actually changes
    // instead of rebuilding and pushing the tables every frame.
    uint64_t widthsHash=1469598103934665603ull;
    for(size_t i=0;i<224;i++){widthsHash^=g.cpu.ram[kPtWidthTableRam+i];widthsHash*=1099511628211ull;}
    static Module* configuredModule=nullptr;
    static uint64_t configuredWidths=0;
    static bool configured=false;
    if(configured&&configuredModule==&mod&&configuredWidths==widthsHash)return;
    std::array<B,256> glyphIndex{},widths{};
    static std::vector<U> slots; static std::vector<unsigned short> rows;
    slots.clear();rows.clear();
    slots.reserve(ptPkg.glyphs.size()); rows.reserve(ptPkg.glyphs.size()*12);
    for(size_t i=0;i<ptPkg.glyphs.size()&&i<255;i++){
        const auto& gl=ptPkg.glyphs[i];
        glyphIndex[gl.code]=(B)(i+1);
        widths[gl.code]=(B)ptBaseWidth(g.cpu,gl.baseChar,(B)gl.baseWidth);
        slots.push_back(U(gl.slot));
        for(int r=0;r<12;r++)rows.push_back(gl.rows[r]);
    }
    if(mod.ptbrConfigureCodes){
        const char* dis=SDL_getenv("LONDON_PTBR_NO_HOOKS");
        if(dis&&*dis)mod.ptbrConfigureCodes(nullptr,nullptr);
        else mod.ptbrConfigureCodes(glyphIndex.data(),widths.data());
    }
    if(mod.ptbrConfigureGlyphs)mod.ptbrConfigureGlyphs(slots.data(),rows.data(),int(slots.size()));
    configuredModule=&mod;configuredWidths=widthsHash;configured=true;
}
static void patchPtFont(Game& g){
    // The renderer hook supplies accent glyph rows/widths in program_en; guest
    // FNT, CODE.TBL, width table and overlay memory remain untouched (English
    // text and untranslated UI keep their original meaning).
    ptConfigureRuntimeCodes(g);
}
static bool ptPageRegionHasText(const B* ram){
    if(!ptPageRegion.active||ptPkg.pageLines.empty())return false;
    size_t base=ptPageRegion.addr,len=ptPageRegion.size;
    if(base+len>0x200000||len<8)return false;
    for(size_t i=0;i+4<=len;i++){
        U key=U(ram[base+i])|(U(ram[base+i+1])<<8)|(U(ram[base+i+2])<<16)|(U(ram[base+i+3])<<24);
        auto it=ptPkg.pageLineIndex.find(key);
        if(it==ptPkg.pageLineIndex.end())continue;
        for(size_t idx:it->second){
            const auto& line=ptPkg.pageLines[idx];
            if(i+line.size()>len)continue;
            bool same=true;
            for(size_t k=0;k<line.size();k++){
                B x=ram[base+i+k],y=line[k];
                if(x!=y&&!((x==0x0d||x==0x0a)&&(y==0x0d||y==0x0a))){same=false;break;}
            }
            if(same)return true;
        }
    }
    return false;
}
static void ptSyncPatchedRanges(Game& g){
    PtPerfTimer _pt(ptPerfSyncMs,ptPerfSyncCalls);
    if(!g.english)return;
    auto& ram=g.cpu.ram;
    // Resolve accent bytes the renderer saw outside any registered range:
    // guest windows copy resident UI strings and dialogue into their own
    // buffers, so the same translation can live at several RAM addresses.
    // Validate the surrounding bytes against an active package string and
    // register a one-byte range for the copy.
    auto& mod0=module(true);
    if(mod0.ptbrTakeMisses&&ptPkg.loaded){
        U missAddr[64]; B missByte[64];
        int misses=mod0.ptbrTakeMisses(missAddr,missByte,64);
        for(int i=0;i<misses;i++){
            U a=missAddr[i]&0x1fffff; B c=missByte[i];
            if(ram[a]!=c)continue;
            bool matched=false;
            for(const auto& r:ptPatchedRanges){
                if(r.addr<10||r.addr+r.size>0x200000||r.pt.empty()||r.pt.size()>r.size)continue;
                if(r.raw){
                    if(memcmp(ram+r.addr,r.pt.data(),r.pt.size())!=0)continue;
                }else if(r.menu){
                    if(memcmp(ram+r.addr,r.pt.data(),r.pt.size())!=0)continue;
                    if(ram[r.addr+r.pt.size()]!=0)continue;
                }else{
                    if(!ptRangeHeaderOk(ram,r.addr-10,r.size))continue;
                    if(memcmp(ram+r.addr,r.pt.data(),r.pt.size())!=0)continue;
                    if(ram[r.addr+r.pt.size()]!=0)continue;
                }
                auto eol=[](B x){return x==0x0a||x==0x0d||x==0x07;};
                for(size_t pos=0;pos<r.pt.size();pos++){
                    if((B)r.pt[pos]!=c)continue;
                    size_t left=std::min<size_t>(pos,6);
                    size_t right=std::min<size_t>(r.pt.size()-pos-1,6);
                    if(left+right<2&&r.pt.size()>1)continue;
                    if(a<left||a+right>=0x200000)continue;
                    bool same=true;
                    for(size_t k=0;k<left+right+1;k++){
                        B x=ram[a-left+k],y=(B)r.pt[pos-left+k];
                        if(x!=y&&!(eol(x)&&eol(y))){same=false;break;}
                    }
                    if(same){matched=true;break;}
                }
                if(matched)break;
            }
            // Page records are copied into window/work buffers that keep no
            // package header; validate the copy against the rebuilt record
            // text and register the whole line so the parser and renderer
            // treat its accent codes as glyphs.
            if(!matched && !ptPkg.pageTexts.empty()){
                for(const auto& t:ptPkg.pageTexts){
                    const auto& raw=t.raw;
                    for(size_t pos=0;pos<raw.size()&&!matched;pos++){
                        if(raw[pos]!=c)continue;
                        size_t ls=pos; while(ls>0&&raw[ls-1]!=0x0d&&raw[ls-1]!=0x0a)ls--;
                        size_t le=pos; while(le+1<raw.size()&&raw[le+1]!=0x0d&&raw[le+1]!=0x0a)le++;
                        size_t left=std::min<size_t>(pos,6),right=std::min<size_t>(raw.size()-pos-1,6);
                        if(left+right<2&&raw.size()>1)continue;
                        if(a<left||a+right>=0x200000)continue;
                        auto eol=[](B x){return x==0x0a||x==0x0d||x==0x07;};
                        bool same=true;
                        for(size_t k=0;k<left+right+1;k++){
                            B x=ram[a-left+k],y=raw[pos-left+k];
                            if(x!=y&&!(eol(x)&&eol(y))){same=false;break;}
                        }
                        if(!same||a<pos-ls)continue;
                        size_t lineLen=le-ls+1,start=a-(pos-ls);
                        if(start+lineLen>0x200000)continue;
                        bool lineSame=true;
                        for(size_t k=0;k<lineLen;k++){
                            B x=ram[start+k],y=raw[ls+k];
                            if(x!=y&&!(eol(x)&&eol(y))){lineSame=false;break;}
                        }
                        if(!lineSame)continue;
                        bool exists=false;
                        for(const auto& r:ptPatchedRanges)if(r.addr==start){exists=true;break;}
                        if(!exists)ptRegisterPatchedRange(start,lineLen,
                            S((const char*)ram+start,lineLen),false,true);
                        matched=true;
                    }
                    if(matched)break;
                }
            }
            if(matched){
                bool exists=false;
                for(const auto& e:ptExtraAccents)if(e.addr==a){exists=true;break;}
                if(!exists&&ptExtraAccents.size()<512)ptExtraAccents.push_back({a,c});
            }
        }
    }
    for(size_t i=0;i<ptExtraAccents.size();){
        const auto& e=ptExtraAccents[i];
        if(e.addr>=0x200000||ram[e.addr]!=e.byte){ptExtraAccents[i]=ptExtraAccents.back();ptExtraAccents.pop_back();}
        else i++;
    }
    if(ptPageRegion.active){
        bool pointerOk=true;
        if(ptPageRegion.gp){
            U cur=word(ram+ptPageRegion.gp+816);
            pointerOk=((cur&0x1fffff)==ptPageRegion.addr&&(cur&0xffe00000u)==0x80000000u);
        }
        if(!pointerOk){ptPageRegion.active=false;}
        else if(ptPageRegionHasText(ram)){ptPageRegion.seen=true;}
        else if(ptPageRegion.seen){ptPageRegion.active=false;}
        else if(ptPageRegion.grace>0){ptPageRegion.grace--;}
        else ptPageRegion.active=false;
    }
    size_t kept=0;
    for(size_t i=0;i<ptPatchedRanges.size();i++){
        auto& r=ptPatchedRanges[i];
        bool ok=r.addr>=10&&r.addr+r.size<=0x200000&&!r.pt.empty()&&r.pt.size()<=r.size;
        if(ok){
            if(r.raw){
                // Full rebuilt M/ page archive: kept while the patched bytes
                // still live at the buffer address the loader copied them to.
                ok=memcmp(ram+r.addr,r.pt.data(),r.pt.size())==0;
            }else if(r.menu){
                // Resident UI strings are not A2 records: keep the range only while
                // the patched bytes (and their NUL) are still in place.
                ok=memcmp(ram+r.addr,r.pt.data(),r.pt.size())==0&&ram[r.addr+r.pt.size()]==0;
            }else{
                ok=ptRangeHeaderOk(ram,r.addr-10,r.size);
                if(ok)ok=memcmp(ram+r.addr,r.pt.data(),r.pt.size())==0&&ram[r.addr+r.pt.size()]==0;
            }
        }
        if(!ok)continue;
        if(kept!=i)ptPatchedRanges[kept]=std::move(r);
        kept++;
    }
    ptPatchedRanges.resize(kept);
    static std::vector<U> starts,lens;
    starts.clear();lens.clear();
    starts.reserve(ptPatchedRanges.size()+ptExtraAccents.size());
    lens.reserve(ptPatchedRanges.size()+ptExtraAccents.size());
    for(const auto& r:ptPatchedRanges){
        starts.push_back(U(r.addr&0x1fffff));
        lens.push_back(U(r.size));
    }
    for(const auto& e:ptExtraAccents){
        starts.push_back(e.addr&0x1fffff);
        lens.push_back(1);
    }
    if(ptPageRegion.active){
        starts.push_back(U(ptPageRegion.addr&0x1fffff));
        lens.push_back(U(ptPageRegion.size));
    }
    auto& mod=module(true);
    static Module* rangeModule=nullptr;
    static std::vector<U> configuredStarts,configuredLens;
    if(rangeModule!=&mod||configuredStarts!=starts||configuredLens!=lens){
        if(mod.ptbrConfigureRanges)mod.ptbrConfigureRanges(starts.data(),lens.data(),int(starts.size()));
        configuredStarts=starts;configuredLens=lens;rangeModule=&mod;
    }
}
struct PtDialogueBlock{bool valid=false;size_t header=0,text=0,size=0;};
static PtDialogueBlock ptActiveDialogueBlock(const Game& g){
    const auto& ram=g.cpu.ram;
    if(ram[kPtDlgOpcode]!=0xa2)return {};
    U end=word(ram+kPtDlgEndPtr)&0x1fffff;
    if(end<14||end>0x200000)return {};
    size_t limit=std::min<size_t>(2060,end-12);
    for(size_t back=0;back<=limit;back+=2){
        size_t a=end-12-back;
        if(ptRecord(ram+a)){
            U size=word(ram+a+4)&0xffff;
            if(size>=2&&size<=2048&&a+12+size==end)
                return {true,a,a+10,size};
        }
        if(a<2)break;
    }
    return {};
}
static bool ptBuildDynamicActiveBlock(Game& g){
    if(ptPkg.dynamicEntries.empty())return false;
    PtDialogueBlock blk=ptActiveDialogueBlock(g);
    if(!blk.valid)return false;
    auto& ram=g.cpu.ram;
    S decoded=ptDecodeEnglish(g.cpu,U(blk.text),U(blk.size));
    const PtDynamicEntry* match=nullptr;
    for(const auto& e:ptPkg.dynamicEntries)
        if(!e.enTemplate.empty()&&e.enTemplate==decoded){match=&e;break;}
    if(!match)return false;
    S playerName=decodePlayerName(g.cpu);
    S outText,outData; bool usedFb=false,ok=false;
    if(!ptFitDynamic(g.cpu,*match,playerName,outText,outData,&usedFb,&ok)||!ok)return false;
    if(int(outData.size())+1>int(blk.size))return false;
    // Keep the 2-byte block trailer untouched; zero-pad only the text region.
    memset(ram+blk.text,0,blk.size);
    memcpy(ram+blk.text,outData.data(),outData.size());
    ptRegisterPatchedRange(blk.text,blk.size,outData);
    if(usedFb)SDL_Log("pt-BR dynamic '%s' fell back to no-name text",match->id.c_str());
    return true;
}
static void patchMenuStrings(Game& g){
    PtPerfTimer _pt(ptPerfPatchMenuMs,ptPerfPatchMenuCalls);
    // Resident UI strings (menus, save/load prompts, shop confirmations, help
    // labels) live in the loaded SEIRE.EXE image at a fixed file offset. The
    // package records the exact offset and English bytes; the original Japanese
    // slot bounds how far a replacement may extend.
    if(!ptPkg.loaded||!g.english||ptPkg.menus.empty())return;
    auto& ram=g.cpu.ram;
    const auto& exe=module(true).exe;
    size_t exeEnd=exe.size()>2048?exe.size()-2048:0;
    for(const auto& e:ptPkg.menus){
        const auto& pat=e.raw;
        size_t len=pat.size();
        if(len==0||e.pt.empty()||int(e.pt.size())+1>e.slot||e.off<0x800)continue;
        size_t ramAt=0x10000+size_t(e.off-0x800);
        if(e.off-0x800+len>=exeEnd||ramAt+e.slot>0x200000)continue;
        // A restored Portuguese snapshot already has the replacement bytes,
        // but its renderer still needs the accent range registered again.
        if(memcmp(ram+ramAt,pat.data(),len)==0&&ram[ramAt+len]==0){
            memcpy(ram+ramAt,e.pt.c_str(),e.pt.size()+1);
        }else if(memcmp(ram+ramAt,e.pt.c_str(),e.pt.size()+1)!=0)continue;
        if(e.range)ptRegisterPatchedRange(ramAt,e.slot,e.pt,true);
    }
}
// Scan RAM for untranslated English script blocks after a disc read, load or
// rewind. The static table is indexed once by its 2-byte prefix; each scan
// only walks the RAM chunks whose bytes actually changed since the previous
// scan (a disc read typically rewrites a fraction of the 2 MB), widened by the
// largest block record so a changed header/padding in the next chunk still
// revisits the text. A full scan runs on the first call and after a machine
// snapshot is restored.
static constexpr size_t kPtScanChunk=4096;
static constexpr size_t kPtScanChunks=0x200000/kPtScanChunk;
static constexpr size_t kPtScanBack=2064;
static constexpr size_t kPtScanAhead=16;
struct PtBlockScanCache {
    bool indexBuilt=false;
    std::vector<int> bucketOf;
    std::vector<int> entryBucket;
    std::vector<std::vector<size_t>> bucketEntries;
    std::vector<std::array<uint64_t,4>> bucketThird; // allowed 3rd bytes per bucket
    std::vector<B> bucketAnyThird;
    std::vector<size_t> memchrEntries;
    std::vector<size_t> usedBuckets;
    std::vector<std::vector<U>> positions;
    std::vector<B> snapshot;
    bool snapshotValid=false;
    std::vector<std::pair<size_t,size_t>> intervals;
};
static PtBlockScanCache ptBlockScan;
static void ptInvalidateScanSnapshot(){ptBlockScan.snapshotValid=false;}
static void ptBuildBlockScanIndex(){
    if(ptBlockScan.indexBuilt)return;
    ptBlockScan.indexBuilt=true;
    auto& C=ptBlockScan;
    C.bucketOf.assign(65536,-1);
    C.entryBucket.assign(ptPkg.staticEntries.size(),-1);
    C.bucketEntries.clear();C.bucketThird.clear();C.bucketAnyThird.clear();
    C.memchrEntries.clear();C.usedBuckets.clear();C.positions.clear();
    for(size_t i=0;i<ptPkg.staticEntries.size();i++){
        const auto& e=ptPkg.staticEntries[i];
        if(e.raw.empty()||e.pt.empty()||int(e.pt.size())+1>e.blockSize)continue;
        if(e.raw.size()<2){C.memchrEntries.push_back(i);continue;}
        uint16_t key=uint16_t(e.raw[0])|(uint16_t(e.raw[1])<<8);
        int b=C.bucketOf[key];
        if(b<0){
            b=int(C.bucketEntries.size());
            C.bucketOf[key]=b;
            C.bucketEntries.emplace_back();
            C.bucketThird.push_back({});
            C.bucketAnyThird.push_back(0);
            C.usedBuckets.push_back(size_t(b));
            C.positions.emplace_back();
        }
        C.entryBucket[i]=b;
        C.bucketEntries[size_t(b)].push_back(i);
        if(e.raw.size()<3)C.bucketAnyThird[size_t(b)]=1;
        else{
            B c3=e.raw[2];
            C.bucketThird[size_t(b)][c3>>6]|=uint64_t(1)<<(c3&63);
        }
    }
}
static void ptBeginDirtyScan(const B* ram){
    auto& C=ptBlockScan;
    C.intervals.clear();
    if(!C.snapshotValid||C.snapshot.size()!=0x200000){
        C.intervals.emplace_back(0,size_t(0x200000));
        return;
    }
    std::vector<B> dirty(kPtScanChunks,0);
    for(size_t c=0;c<kPtScanChunks;c++){
        size_t off=c*kPtScanChunk;
        if(memcmp(ram+off,C.snapshot.data()+off,kPtScanChunk)!=0)dirty[c]=1;
    }
    for(size_t c=0;c<kPtScanChunks;c++){
        if(!dirty[c])continue;
        size_t lo=c*kPtScanChunk;
        lo=lo>kPtScanBack?lo-kPtScanBack:0;
        size_t hi=(c+1)*kPtScanChunk+kPtScanAhead;
        if(hi>0x200000)hi=0x200000;
        if(!C.intervals.empty()&&lo<=C.intervals.back().second){
            if(hi>C.intervals.back().second)C.intervals.back().second=hi;
        }else C.intervals.emplace_back(lo,hi);
    }
}
static void ptCommitDirtyScan(const B* ram){
    auto& C=ptBlockScan;
    if(C.snapshot.size()!=0x200000)C.snapshot.resize(0x200000);
    memcpy(C.snapshot.data(),ram,0x200000);
    C.snapshotValid=true;
}
// Find the first occurrence of pat[0] at or after `p` whose start lies inside
// the dirty interval [iv.first,iv.second). The full pattern may extend past
// the interval (unchanged bytes) and is validated by the caller in RAM.
static inline const B* ptIntervalMemchr(const B* ram,size_t p,size_t ivHi,B first,size_t plen){
    if(p+plen>0x200000||p>=ivHi)return nullptr;
    size_t lim=std::min<size_t>(ivHi,0x200000-plen+1);
    if(lim<=p)return nullptr;
    return (const B*)memchr(ram+p,first,lim-p);
}
static bool ptScanEnglishBlocks(Game& g){
    PtPerfTimer _pt(ptPerfScanBlocksMs,ptPerfScanBlocksCalls);
    auto& ram=g.cpu.ram;
    bool any=false;
    ptBuildBlockScanIndex();
    auto& C=ptBlockScan;
    const auto& intervals=C.intervals;
    if(intervals.empty())return false;
    for(size_t b:C.usedBuckets)C.positions[b].clear();
    for(const auto& iv:intervals){
        size_t lo=iv.first,hi=std::min<size_t>(iv.second,0x200000);
        if(lo>=hi)continue;
        size_t end=std::min<size_t>(hi,0x1fffff);
        for(size_t i=lo;i<end;i++){
            uint16_t key=uint16_t(ram[i])|(uint16_t(ram[i+1])<<8);
            int b=C.bucketOf[key];
            if(b<0)continue;
            size_t ub=size_t(b);
            // Cheap third-byte filter: buckets whose entries share a small set
            // of third bytes reject most prefix hits before any entry pattern
            // is compared, so untouched entries are never dereferenced.
            if(i+2>0x1fffff||C.bucketAnyThird[ub]){
                C.positions[ub].push_back(U(i));
                continue;
            }
            B c3=ram[i+2];
            if(C.bucketThird[ub][c3>>6]&(uint64_t(1)<<(c3&63)))C.positions[ub].push_back(U(i));
        }
    }
    auto tryPatch=[&](const PtStaticEntry& e,size_t at)->bool{
        const auto& pat=e.raw;
        size_t plen=pat.size();
        if(at+plen>0x200000||memcmp(ram+at,pat.data(),plen)!=0)return false;
        if(at<10)return false;
        size_t h=at-10;
        if(!ptBlockAt(ram,h,e.opcode,e.sizeOff,e.blockSize))return false;
        U size=word(ram+h+e.sizeOff)&0xffff;
        if(!(size>=plen&&size>=e.pt.size()+1&&size==(U)e.blockSize&&h+12+size<=0x200000))return false;
        for(size_t k=0;k<size-plen;k++)if(ram[at+plen+k]!=0)return false;
        memset(ram+at,0,size);
        memcpy(ram+at,e.pt.data(),e.pt.size());
        ptRegisterPatchedRange(at,size,e.pt);
        return true;
    };
    // Walk only the prefix buckets that actually collected candidates; every
    // other entry stays untouched (their pattern bytes live in separate heap
    // strings, so scanning all 12k entries per read costs cache misses).
    for(size_t b:C.usedBuckets){
        const auto& pos=C.positions[b];
        if(pos.empty())continue;
        for(size_t idx:C.bucketEntries[b]){
            const auto& e=ptPkg.staticEntries[idx];
            size_t skipUntil=0;
            for(U at:pos){
                if(at<skipUntil)continue;
                if(tryPatch(e,at)){
                    any=true;
                    skipUntil=size_t(at)+e.pt.size();
                    if(skipUntil<=at)skipUntil=size_t(at)+1;
                }
            }
        }
    }
    // One-byte patterns keep the generic memchr path.
    for(size_t idx:C.memchrEntries){
        const auto& e=ptPkg.staticEntries[idx];
        const auto& pat=e.raw;
        size_t plen=pat.size();
        for(const auto& iv:intervals){
            size_t p=iv.first,hi=std::min<size_t>(iv.second,0x200000);
            while(p+plen<=0x200000&&p<hi){
                const B* f=ptIntervalMemchr(ram,p,hi,pat[0],plen);
                if(!f)break;
                size_t at=size_t(f-ram);
                if(tryPatch(e,at)){any=true;p=at+e.pt.size();continue;}
                p=at+1;
            }
        }
    }
    // Dynamic player-name templates: patch every script copy of the template
    // before the game activates its text slot. The injected PT bytes keep the
    // game's own 0x0F name token, so the runtime formatter reads the typed name
    // from the player-name table and lays it out with the real width; the block
    // template never matches a concrete player name.
    for(const auto& e:ptPkg.dynamicEntries){
        const auto& pat=e.rawTemplate;
        if(pat.empty()||e.ptTemplate.empty()||int(e.ptTemplate.size())+1>e.blockSize)continue;
        size_t plen=pat.size();
        for(const auto& iv:intervals){
            size_t p=iv.first,hi=std::min<size_t>(iv.second,0x200000);
            while(p+plen<=0x200000&&p<hi){
                const B* f=ptIntervalMemchr(ram,p,hi,pat[0],plen);
                if(!f)break;
                size_t at=size_t(f-ram);
                if(memcmp(ram+at,pat.data(),plen)!=0){p=at+1;continue;}
                if(at>=10){
                    size_t h=at-10;
                    if(ptRecord(ram+h)){
                        U size=word(ram+h+4)&0xffff;
                        if(size>=plen&&size>=e.ptTemplate.size()+1&&size==(U)e.blockSize&&h+12+size<=0x200000){
                            bool pad=true;
                            for(size_t k=0;k<size-plen;k++)if(ram[at+plen+k]!=0){pad=false;break;}
                            if(pad){
                                memset(ram+at,0,size);
                                memcpy(ram+at,e.ptTemplate.data(),e.ptTemplate.size());
                                ptRegisterPatchedRange(at,size,e.ptTemplate);
                                any=true;p=at+e.ptTemplate.size();continue;
                            }
                        }
                    }
                }
                p=at+1;
            }
        }
    }
    return any;
}
// ---------------------------------------------------------- DAT item tables
// Item, equipment, monster and skill name/help strings live in BTL/D/*.DAT
// tables copied into fixed RAM buffers. The tables are identified by their
// untranslated header record plus the stats tail of their first entry, which
// no patch touches; every matching copy has its fields replaced in place.
struct PtItemTable {
    S file;
    std::vector<B> head;   // first (untranslated header) record
    std::vector<B> tail;   // stats tail of the first entry, outside the strings
    size_t tailOff=0;
    std::vector<const PtItemEntry*> entries;
};
static std::vector<PtItemTable> ptItemTables;
static bool ptItemTablesBuilt=false;
static std::vector<std::vector<size_t>> ptItemHeadCache;
// The engine copies individual 210-byte records out of BTL/D/W_*.DAT into its
// runtime skill area (0xB0310..0xB46F8) and builds the weapon-skill menu from
// those copies, so the whole-table scan below never sees them. Keep the
// translated record bytes ready and replace exact English copies in RAM.
struct PtSkillRecordField {
    uint16_t off=0;
    uint8_t width=0;
    std::vector<B> en;
    S pt;
};
struct PtSkillRecord {
    std::vector<B> en;
    std::vector<B> pt;
    std::vector<PtSkillRecordField> fields;
};
static std::vector<PtSkillRecord> ptSkillRecords;
static std::vector<int> ptSkillRecordBucket(65536,-1);
static std::vector<std::vector<size_t>> ptSkillRecordBucketItems;
static size_t ptItemStride(const S& f){
    if(f.ends_with("/ITEM.DAT"))return 150;
    if(f.ends_with("/FLD_ITEM.DAT"))return 122;
    if(f.ends_with("/MONS.DAT"))return 84;
    if(f.ends_with("/SOUBI.DAT"))return 112;
    return 210;
}
static void ptBuildItemTables(){
    if(ptItemTablesBuilt)return;
    ptItemTablesBuilt=true;
    ptItemTables.clear();
    ptSkillRecords.clear();
    std::fill(ptSkillRecordBucket.begin(),ptSkillRecordBucket.end(),-1);
    ptSkillRecordBucketItems.clear();
    if(ptPkg.itemEntries.empty())return;
    std::map<S,size_t> index;
    for(const auto& e:ptPkg.itemEntries){
        auto it=index.find(e.file);
        if(it==index.end()){
            index[e.file]=ptItemTables.size();
            PtItemTable t; t.file=e.file;
            ptItemTables.push_back(std::move(t));
            it=index.find(e.file);
        }
        ptItemTables[it->second].entries.push_back(&e);
    }
    try{
        auto& files=module(true).files;
        for(auto& t:ptItemTables){
            auto it=files.find(t.file);
            if(it==files.end()){t.head.clear();continue;}
            U lba=it->at(0).get<U>(),size=it->at(1).get<U>();
            if(size<512)continue;
            S data=module(true).read(lba,(size+2047)/2048);
            size_t stride=ptItemStride(t.file);
            bool mons=t.file.ends_with("/MONS.DAT");
            size_t extraStart=stride+(mons?20:84);
            size_t extraLen=mons?64:std::min<size_t>(40,stride>84?stride-84:0);
            if(stride+extraLen>data.size()||extraStart+extraLen>data.size())continue;
            t.head.assign(data.begin(),data.begin()+stride);
            t.tailOff=extraStart;
            t.tail.assign(data.begin()+extraStart,data.begin()+extraStart+extraLen);
            if(stride==210&&t.file.starts_with("BTL/D/W_")){
                size_t records=std::min<size_t>(data.size(),size)/stride;
                for(size_t idx=1;idx<records;idx++){
                    size_t base=idx*stride;
                    PtSkillRecord rec;
                    rec.en.assign(data.begin()+base,data.begin()+base+stride);
                    rec.pt=rec.en;
                    for(const PtItemEntry* e:t.entries){
                        if(e->off<base||e->off+size_t(e->width)>base+stride)continue;
                        size_t local=e->off-base;
                        if(memcmp(rec.en.data()+local,e->en.data(),e->en.size())!=0)continue;
                        memset(rec.pt.data()+local,0,e->width);
                        memcpy(rec.pt.data()+local,e->pt.data(),e->pt.size());
                        rec.fields.push_back({uint16_t(local),uint8_t(e->width),e->en,e->pt});
                    }
                    if(!rec.fields.empty())ptSkillRecords.push_back(std::move(rec));
                }
            }
        }
        for(size_t i=0;i<ptSkillRecords.size();i++){
            const auto& rec=ptSkillRecords[i];
            uint16_t key=uint16_t(rec.en[0])|(uint16_t(rec.en[1])<<8);
            if(ptSkillRecordBucket[key]<0){
                ptSkillRecordBucket[key]=int(ptSkillRecordBucketItems.size());
                ptSkillRecordBucketItems.emplace_back();
            }
            ptSkillRecordBucketItems[size_t(ptSkillRecordBucket[key])].push_back(i);
        }
    }catch(...){ptItemTables.clear();ptSkillRecords.clear();ptSkillRecordBucketItems.clear();ptItemTablesBuilt=false;}
}
static bool ptScanItemTables(Game& g){
    PtPerfTimer _pt(ptPerfScanItemsMs,ptPerfScanItemsCalls);
    ptBuildItemTables();
    if(ptItemTables.empty())return false;
    auto& ram=g.cpu.ram;
    bool any=false;
    if(ptItemHeadCache.size()!=ptItemTables.size())ptItemHeadCache.assign(ptItemTables.size(),{});
    const auto& intervals=ptBlockScan.intervals;
    if(intervals.empty())return false;
    auto process=[&](const PtItemTable& t,size_t at){
        for(const PtItemEntry* e:t.entries){
            size_t addr=at+e->off;
            if(addr+e->width>0x200000)continue;
            if(memcmp(ram+addr,e->en.data(),e->en.size())==0&&ram[addr+e->en.size()]==0){
                memset(ram+addr,0,e->width);
                memcpy(ram+addr,e->pt.data(),e->pt.size());
                any=true;
            }
            if(memcmp(ram+addr,e->pt.data(),e->pt.size())==0&&ram[addr+e->pt.size()]==0)
                ptRegisterPatchedRange(addr,e->width,e->pt,true);
        }
    };
    for(size_t ti=0;ti<ptItemTables.size();ti++){
        const auto& t=ptItemTables[ti];
        if(t.head.size()<64||t.tail.empty())continue;
        const B* pat=t.head.data(); size_t plen=t.head.size();
        auto& cache=ptItemHeadCache[ti];
        std::vector<size_t> cand;
        cand.reserve(cache.size()+8);
        for(size_t at:cache)
            if(at+plen<=0x200000&&memcmp(ram+at,pat,plen)==0)cand.push_back(at);
        auto tailOk=[&](size_t at){
            size_t tailAt=at+t.tailOff;
            return tailAt+t.tail.size()<=0x200000&&
                   memcmp(ram+tailAt,t.tail.data(),t.tail.size())==0;
        };
        // The cached copies stay checked every time; the changed RAM intervals
        // only need to be searched for tables copied to a new address.
        for(const auto& iv:intervals){
            size_t p=iv.first,hi=std::min<size_t>(iv.second,0x200000);
            while(p+plen<=0x200000&&p<hi){
                const B* f=ptIntervalMemchr(ram,p,hi,pat[0],plen);
                if(!f)break;
                size_t at=size_t(f-ram);
                if(memcmp(ram+at,pat,plen)!=0){p=at+1;continue;}
                if(!tailOk(at)){p=at+1;continue;}
                if(std::find(cand.begin(),cand.end(),at)==cand.end())cand.push_back(at);
                p=at+plen;
            }
        }
        std::sort(cand.begin(),cand.end());
        cand.erase(std::unique(cand.begin(),cand.end()),cand.end());
        cache=cand;
        for(size_t at:cand)if(tailOk(at))process(t,at);
    }
    return any;
}
static bool ptScanSkillRecords(Game& g){
    if(ptSkillRecords.empty()){
        ptBuildItemTables();
        if(ptSkillRecords.empty())return false;
    }
    auto& ram=g.cpu.ram;
    bool any=false;
    constexpr size_t begin=0xB0000, end=0xB8000;
    size_t p=begin;
    while(p+210<=end){
        uint16_t key=uint16_t(ram[p])|(uint16_t(ram[p+1])<<8);
        int b=ptSkillRecordBucket[key];
        bool hit=false;
        if(b>=0){
            const PtSkillRecord* chosen=nullptr;
            for(size_t idx:ptSkillRecordBucketItems[size_t(b)]){
                const auto& rec=ptSkillRecords[idx];
                if(memcmp(ram+p,rec.en.data(),210)==0){chosen=&rec;break;}
            }
            if(!chosen){
                // The engine copies whole records but may alter stats bytes.
                // Fall back to the name+help area only when it identifies one
                // record uniquely (duplicate English strings can differ in pt).
                size_t found=0;int count=0;
                for(size_t idx:ptSkillRecordBucketItems[size_t(b)]){
                    const auto& rec=ptSkillRecords[idx];
                    if(memcmp(ram+p,rec.en.data(),84)==0){found=idx;++count;}
                }
                if(count==1)chosen=&ptSkillRecords[found];
            }
            if(chosen){
                hit=true;
                for(const auto& f:chosen->fields){
                    size_t addr=p+f.off;
                    if(addr+f.width>0x200000)continue;
                    if(memcmp(ram+addr,f.en.data(),f.en.size())==0&&ram[addr+f.en.size()]==0){
                        memset(ram+addr,0,f.width);
                        memcpy(ram+addr,f.pt.data(),f.pt.size());
                        any=true;
                    }
                    if(memcmp(ram+addr,f.pt.data(),f.pt.size())==0&&ram[addr+f.pt.size()]==0)
                        ptRegisterPatchedRange(addr,f.width,f.pt,true);
                }
            }
        }
        p+=hit?210:1;
    }
    return any;
}
// Hash of the active A2 dialogue block (player name is substituted into this
// copy at activation time). A dynamic-name fallback only has to run when this
// block actually changes instead of decoding it on every frame.
static uint64_t ptActiveBlockSignature(Game& g,const PtDialogueBlock& blk){
    if(!blk.valid)return 0;
    uint64_t h=1469598103934665603ull;
    auto mix=[&](unsigned v){h^=v;h*=1099511628211ull;};
    mix(U(blk.header));mix(U(blk.size));
    auto& ram=g.cpu.ram;
    for(size_t i=0;i<blk.size;i++)mix(ram[blk.text+i]);
    return h?h:1;
}
static bool patchEnglishDialogue(Game& g){
    if(!ptPkg.loaded)return false;
    patchPtFont(g);
    bool any=false;
    if(g.english&&!g.ptMenusPatched){
        patchMenuStrings(g);
        g.ptMenusPatched=true;
        any=!ptPkg.menus.empty();
    }
    if(g.ptDirty){
        g.ptDirty=false;
        ptBeginDirtyScan(g.cpu.ram);
        if(ptScanEnglishBlocks(g))any=true;
        if(ptScanItemTables(g))any=true;
        ptCommitDirtyScan(g.cpu.ram);
        g.ptActiveSig=0;
    }
    if(ptScanSkillRecords(g))any=true;
    // Fallback for a template that only becomes visible at activation time:
    // compose with the current typed name (never a concrete-name byte pattern).
    if(!ptPkg.dynamicEntries.empty()){
        uint64_t sig=ptActiveBlockSignature(g,ptActiveDialogueBlock(g));
        if(sig!=g.ptActiveSig){
            g.ptActiveSig=sig;
            if(ptBuildDynamicActiveBlock(g))any=true;
        }
    }
    ptSyncPatchedRanges(g);
    return any;
}
static bool ready(){return fs::exists(japanDisc())&&fs::file_size(japanDisc())==sectors*2048;}

// ------------------------------------------------------------ music library
// Optional feature: extract the sequenced music banks from the player's own
// disc into a private local library and play them live through the same SPU
// mixer as the recompiled game. Any failure here only disables this page.
static lmusic::Library musicLibrary;
static std::unique_ptr<lmusic::Player> musicPlayer, musicLoopHead;
static int musicCurrentTrack=-1, musicLoopOffset=0;

// Only the standalone player uses this path. The game's SPU and battle clock
// always render their normal 735 input frames per tick.
static int mixPlaylist(int16_t* out,int frames,bool repeatOne){
    using london::audio::sourceRate;
    auto& p=*musicPlayer;
    constexpr int fade=1323; // 30 ms of original PCM
    const auto sample=[](double t){return std::llround(t*sourceRate);};
    const auto end=sample(p.seq.loopEnd), start=sample(p.seq.loopStart);
    if(!musicLoopHead && (!repeatOne || !p.seq.hasLoop || end-start<=2*fade || p.finished || sample(p.now)>=end))
        return int(p.mix(out,frames));
    int done=0;
    while(done<frames){
        const auto pos=sample(musicPlayer->now);
        if(!musicLoopHead && pos<end-fade){
            const int n=int(std::min<long long>(frames-done,end-fade-pos));
            musicPlayer->mix(out+2*done,n);
            done+=n;
            if(musicPlayer->finished){musicPlayer->mix(out+2*done,frames-done);break;}
            continue;
        }
        if(!musicLoopHead){
            // Reuse the loaded bank; reconstruct the sequence state at the
            // loop marker without disk I/O or truncating the SDL queue.
            musicLoopOffset=int(pos-(end-fade));
            musicLoopHead=std::make_unique<lmusic::Player>(*musicPlayer);
            musicLoopHead->seek(double(start+musicLoopOffset)/sourceRate);
        }
        const int n=std::min(frames-done,fade-musicLoopOffset);
        std::array<int16_t,london::audio::tickFrames*2> head{};
        musicPlayer->mix(out+2*done,n);
        musicLoopHead->mix(head.data(),n);
        london::audio::crossfade(out+2*done,head.data(),n,musicLoopOffset,fade);
        done+=n;
        musicLoopOffset+=n;
        if(musicLoopOffset==fade){
            musicPlayer=std::move(musicLoopHead);
            if(!repeatOne){musicPlayer->mix(out+2*done,frames-done);break;}
        }
    }
    return frames;
}
static S musicLastError;
static fs::path musicLibraryDir(){
#ifdef LONDON_PORTABLE
    return portableData/"music-v1";
#else
    return root/"music-v1";
#endif
}
static bool musicLibraryEnsure(bool rebuild,S* failure=nullptr){
    const auto dir=musicLibraryDir();
    if(!rebuild){
        auto lib=lmusic::loadLibrary(dir);
        if(lib.ready){ musicLibrary=std::move(lib); musicLastError.clear(); return true; }
    }
    if(!ready()){
        musicLibrary=lmusic::Library{};
        musicLibrary.dir=lmusic::utf(dir);
        musicLibrary.error="Copia original indisponivel";
        if(failure)*failure=musicLibrary.error;
        return false;
    }
    S err;
    const auto iso=japanDisc();
    const auto index=runtimeDir/"generated"/"disc.json";
    if(!lmusic::buildLibrary(iso,index,dir,nullptr,err)){
        // Keep a previously extracted, still valid library if the rebuild failed.
        auto old=lmusic::loadLibrary(dir);
        if(old.ready){ musicLibrary=std::move(old); musicLastError.clear(); return true; }
        musicLibrary=lmusic::Library{};
        musicLibrary.dir=lmusic::utf(dir);
        musicLibrary.error=err.empty()?S("Falha ao extrair as musicas"):err;
        musicLastError=musicLibrary.error;
        if(failure)*failure=musicLibrary.error;
        return false;
    }
    musicLibrary=lmusic::loadLibrary(dir);
    if(!musicLibrary.ready){
        if(musicLibrary.error.empty())musicLibrary.error="Biblioteca de musicas invalida";
        musicLastError=musicLibrary.error;
        if(failure)*failure=musicLastError;
        return false;
    }
    musicLastError.clear();
    return true;
}
static void musicStop(){
    musicLoopHead.reset();
    musicPlayer.reset();
    musicCurrentTrack=-1;
}

// ---------------------------------------------- music export (local files)
// "Download" here means: render the track offline through the same SPU
// player the launcher uses and save a standard WAV to a folder the player
// chose. The disc has no ready-made music files, nothing is fetched from the
// network, and nothing is written inside the app or repository folders.
struct MusicExportItem {
    lmusic::TrackInfo info;
    int index=0,playlistTotal=0;
    S fileName,title;
    std::vector<uint8_t> seq,vab;
};
struct MusicExportState {
    std::future<void> job;
    std::mutex lock;
    std::atomic<bool> active{false},cancel{false};
    std::atomic<int> permille{0};
    S dir,file,error,title;
    int done=0,total=0,index=-1,written=0;
    uint64_t bytes=0;
    bool finished=false,cancelled=false,needsConfirm=false;
    std::vector<S> conflicts;
    std::chrono::steady_clock::time_point started{},ended{};
    double elapsed=0;
};
static MusicExportState musicExport;

static S exportSafeName(const S& in,size_t maxLen){
    S out;
    for(unsigned char c:in){
        if(c<0x20||c==0x7f)continue;
        if(c<0x80&&strchr("\\/:*?\"<>|",int(c))){out+=' ';continue;}
        out.push_back(char(c));
    }
    S clean;
    for(char c:out){
        if(c==' '&&(!clean.empty()&&clean.back()==' '))continue;
        clean.push_back(c);
    }
    while(!clean.empty()&&(clean.back()==' '||clean.back()=='.'))clean.pop_back();
    while(!clean.empty()&&clean.front()==' ')clean.erase(clean.begin());
    if(clean.size()>maxLen){
        size_t n=maxLen;
        while(n>0&&(static_cast<unsigned char>(clean[n])&0xC0)==0x80)--n;
        clean.resize(n);
        while(!clean.empty()&&clean.back()==' ')clean.pop_back();
    }
    return clean.empty()?S("faixa"):clean;
}
static S exportLabel(const J& req){
    S label=exportSafeName(req.value("label",S("Faixa")),24);
    bool usable=false;
    for(unsigned char c:label)if((c>='A'&&c<='Z')||(c>='a'&&c<='z')||c>=0x80){usable=true;break;}
    return usable?label:S("Faixa");
}
static S exportTrackTitle(const lmusic::TrackInfo& t,int index,const S& label){
    if(!t.title.empty())return t.title;
    char b[64];snprintf(b,sizeof b,"%s %02d",label.c_str(),index+1);return b;
}
static S exportFileName(const lmusic::TrackInfo& t,int index,const S& label,const std::set<S>& taken){
    char num[16];snprintf(num,sizeof num,"%02d",index+1);
    const S base=S(num)+" - "+exportSafeName(exportTrackTitle(t,index,label),64);
    S name=base+".wav";
    for(int n=2;taken.count(name);++n)name=base+" ("+std::to_string(n)+").wav";
    return name;
}
static S exportUniqueName(const fs::path& dir,const S& name){
    std::error_code ec;
    if(!fs::exists(dir/lmusic::u8p(name),ec))return name;
    const size_t dot=name.rfind(".wav");
    const S base=dot==S::npos?name:name.substr(0,dot);
    for(int n=2;n<10000;++n){
        const S candidate=base+" ("+std::to_string(n)+").wav";
        if(!fs::exists(dir/lmusic::u8p(candidate),ec))return candidate;
    }
    throw std::runtime_error("Nao foi possivel escolher um nome livre para "+name);
}
static lmusic::WavMeta exportMeta(const MusicExportItem& it,const S& title){
    lmusic::WavMeta m;
    m.title=title;
    for(size_t i=0;i<it.info.composers.size();++i){
        if(i)m.artist+="; ";
        m.artist+=it.info.composers[i];
    }
    m.album="London Seirei Tanteidan Recompiled";
    m.software="London Recompiled";
    m.track=std::to_string(it.index+1);
    char b[256];
    snprintf(b,sizeof b,"Faixa %02d de %02d. SOUND.PAC entrada %d; ",it.index+1,it.playlistTotal,it.info.entry);
    S c=b;
    c+=it.info.psfRef.empty()?S("sem equivalente publico (PSF)"):it.info.psfRef;
    c+=". Titulos oficiais nao publicados: numeracao pelo SOUND.PAC e pelo rip publico PSF.";
    if(it.info.hasLoop){
        snprintf(b,sizeof b," Loop da faixa: %.2f s a %.2f s.",it.info.loopStart,it.info.loopEnd);
        c+=b;
    }
    c+=" Renderizada pelo mesmo mixer SPU do jogo a partir da copia original do usuario (WAV 16 bits, 44.1 kHz, estereo).";
    m.comment=c;
    m.copyright="Direitos da obra original com seus detentores. Copia gerada localmente a partir da midia do usuario.";
    return m;
}
static void musicExportRun(std::vector<MusicExportItem> items,fs::path dir,bool overwrite,bool unique){
    const int total=int(items.size());
    int written=0; uint64_t bytes=0;
    try{
        for(int k=0;k<total;++k){
            auto& it=items[size_t(k)];
            if(musicExport.cancel.load())break;
            const S showTitle=it.title;
            S name=it.fileName;
            {
                std::lock_guard<std::mutex> g(musicExport.lock);
                musicExport.index=it.index;
                musicExport.title=showTitle;
                musicExport.file=name;
                musicExport.permille.store(0);
            }
            if(!overwrite){
                if(unique)name=exportUniqueName(dir,name);
                else{
                    std::error_code ec;
                    if(fs::exists(dir/lmusic::u8p(name),ec))
                        throw std::runtime_error("Arquivo ja existe: "+name);
                }
            }
            {
                std::lock_guard<std::mutex> g(musicExport.lock);
                musicExport.file=name;
            }
            std::vector<int16_t> pcm;
            double scoreDur=0;
            S err;
            auto progress=[&](double f){musicExport.permille.store(std::clamp(int(f*1000.0),0,999));};
            auto cancelled=[&](){return musicExport.cancel.load();};
            if(!lmusic::renderTrack(it.seq,it.vab,pcm,scoreDur,err,progress,cancelled)){
                if(musicExport.cancel.load())break;
                throw std::runtime_error("Falha ao renderizar "+showTitle+": "+err);
            }
            if(musicExport.cancel.load())break;
            auto wav=lmusic::wavBytes(pcm,london::audio::sourceRate,exportMeta(it,showTitle));
            const fs::path target=dir/lmusic::u8p(name);
            fs::path temp=target; temp+=".part";
            std::error_code ec;
            fs::remove(temp,ec);
            {
                std::ofstream out(temp,std::ios::binary|std::ios::trunc);
                if(!out)throw std::runtime_error("Nao foi possivel gravar na pasta: "+utf(dir));
                out.write(reinterpret_cast<const char*>(wav.data()),std::streamsize(wav.size()));
                out.flush();
                const bool ok=bool(out);
                out.close();
                if(!ok){
                    fs::remove(temp,ec);
                    throw std::runtime_error("Falha ao gravar "+name+" em "+utf(dir));
                }
            }
            if(overwrite)fs::remove(target,ec);
            ec.clear();
            fs::rename(temp,target,ec);
            if(ec){
                fs::remove(temp,ec);
                throw std::runtime_error("Falha ao finalizar "+name+": "+ec.message());
            }
            ++written;
            bytes+=wav.size();
            {
                std::lock_guard<std::mutex> g(musicExport.lock);
                musicExport.done=written;
                musicExport.written=written;
                musicExport.bytes=bytes;
                musicExport.permille.store(0);
            }
        }
        std::lock_guard<std::mutex> g(musicExport.lock);
        musicExport.written=written;
        musicExport.bytes=bytes;
        musicExport.cancelled=musicExport.cancel.load()&&written<total;
        musicExport.error.clear();
        musicExport.finished=true;
    }catch(const std::exception& e){
        std::lock_guard<std::mutex> g(musicExport.lock);
        musicExport.written=written;
        musicExport.bytes=bytes;
        musicExport.error=e.what();
        musicExport.cancelled=false;
        musicExport.finished=true;
    }
    {
        std::lock_guard<std::mutex> g(musicExport.lock);
        musicExport.ended=std::chrono::steady_clock::now();
        musicExport.elapsed=std::chrono::duration<double>(musicExport.ended-musicExport.started).count();
        musicExport.active.store(false);
    }
}
static J musicExportSnapshot(){
    std::lock_guard<std::mutex> g(musicExport.lock);
    const bool active=musicExport.active.load();
    double elapsed=musicExport.elapsed;
    if(active)elapsed=std::chrono::duration<double>(std::chrono::steady_clock::now()-musicExport.started).count();
    const int perm=std::clamp(musicExport.permille.load(),0,999);
    const double percent=musicExport.total?(double(musicExport.done)+(active?perm/1000.0:0.0))*100.0/double(musicExport.total):0.0;
    J j={{"active",active},{"finished",musicExport.finished},{"done",musicExport.done},{"total",musicExport.total},
        {"index",musicExport.index},{"title",musicExport.title},{"file",musicExport.file},{"dir",musicExport.dir},
        {"error",musicExport.error},{"cancelled",musicExport.cancelled},{"count",musicExport.written},
        {"bytes",musicExport.bytes},{"elapsed",elapsed},{"percent",percent},{"needs_confirm",musicExport.needsConfirm}};
    if(!musicExport.conflicts.empty())j["conflicts"]=musicExport.conflicts;
    return j;
}
static void musicExportStart(const S& arg){
    require(!musicExport.active.load(),"Exportacao ja em andamento");
    if(musicExport.job.valid())musicExport.job.get();
    {
        std::lock_guard<std::mutex> g(musicExport.lock);
        musicExport.error.clear();musicExport.cancelled=false;musicExport.finished=false;
        musicExport.needsConfirm=false;musicExport.conflicts.clear();
        musicExport.done=0;musicExport.total=0;musicExport.index=-1;musicExport.title.clear();musicExport.file.clear();
        musicExport.written=0;musicExport.bytes=0;musicExport.elapsed=0;musicExport.dir.clear();
    }
    musicExport.cancel.store(false);
    musicExport.permille.store(0);
    J req=J::parse(arg,nullptr,false);
    require(req.is_object(),"Pedido de exportacao invalido");
    const S dirStr=req.value("dir",S());
    require(!dirStr.empty(),"Pasta de destino nao informada");
    require(dirStr.size()<2048,"Caminho de pasta invalido");
    const fs::path dir=fs::absolute(lmusic::u8p(dirStr));
    std::error_code ec;
    fs::create_directories(dir,ec);
    require(fs::is_directory(dir,ec),"Nao foi possivel criar a pasta de destino: "+utf(dir));
    const S probeName=".london-write-test-"+std::to_string(static_cast<long long>(std::chrono::steady_clock::now().time_since_epoch().count()));
    const fs::path probe=dir/lmusic::u8p(probeName);
    {
        std::ofstream probeOut(probe,std::ios::binary|std::ios::trunc);
        bool ok=bool(probeOut);
        if(ok){probeOut.write("x",1);probeOut.flush();ok=bool(probeOut);}
        probeOut.close();
        fs::remove(probe,ec);
        require(ok,"Sem permissao de escrita na pasta: "+utf(dir));
    }
    if(!musicLibrary.ready){
        S failure;
        if(!musicLibraryEnsure(false,&failure)&&!musicLibraryEnsure(true,&failure))
            throw std::runtime_error(musicLibrary.error.empty()?S("Biblioteca de musicas indisponivel"):musicLibrary.error);
    }
    const size_t trackCount=musicLibrary.tracks.size();
    require(trackCount>0,"Biblioteca de musicas vazia");
    std::vector<int> selection;
    if(!req.contains("tracks")){
        for(int i=0;i<int(trackCount);++i)selection.push_back(i);
    }else{
        const auto& tr=req["tracks"];
        if(tr.is_string()){
            require(tr.get_ref<const S&>()=="all","Lista de faixas invalida");
            for(int i=0;i<int(trackCount);++i)selection.push_back(i);
        }else if(tr.is_number_integer()){
            selection.push_back(tr.get<int>());
        }else if(tr.is_array()){
            for(const auto& v:tr){
                require(v.is_number_integer(),"Faixa invalida no pedido");
                selection.push_back(v.get<int>());
            }
        }else throw std::runtime_error("Lista de faixas invalida");
    }
    require(!selection.empty(),"Nenhuma faixa selecionada");
    std::vector<int> uniq;
    for(int idx:selection){
        require(idx>=0&&size_t(idx)<trackCount,"Faixa invalida");
        if(std::find(uniq.begin(),uniq.end(),idx)==uniq.end())uniq.push_back(idx);
    }
    const bool overwrite=req.value("overwrite",false);
    const bool unique=req.value("unique",false);
    const S label=exportLabel(req);
    std::vector<MusicExportItem> items;
    std::vector<S> conflicts;
    std::set<S> taken;
    for(int idx:uniq){
        const auto& t=musicLibrary.tracks.at(size_t(idx));
        MusicExportItem item;
        item.info=t;
        item.index=idx;
        item.playlistTotal=int(trackCount);
        item.title=exportTrackTitle(t,idx,label);
        item.fileName=exportFileName(t,idx,label,taken);
        taken.insert(item.fileName);
        if(!overwrite&&!unique&&fs::exists(dir/lmusic::u8p(item.fileName),ec))conflicts.push_back(item.fileName);
        items.push_back(std::move(item));
    }
    if(!conflicts.empty()){
        std::lock_guard<std::mutex> g(musicExport.lock);
        musicExport.dir=utf(dir);
        musicExport.needsConfirm=true;
        musicExport.conflicts=conflicts;
        musicExport.total=int(items.size());
        return;
    }
    S loadError;
    for(auto& it:items){
        if(!lmusic::loadTrackFiles(musicLibraryDir(),it.info,it.seq,it.vab,loadError))
            throw std::runtime_error("Falha ao ler os dados de "+it.title+": "+loadError);
    }
    {
        std::lock_guard<std::mutex> g(musicExport.lock);
        musicExport.dir=utf(dir);
        musicExport.total=int(items.size());
        musicExport.started=std::chrono::steady_clock::now();
        musicExport.active.store(true);
    }
    try{
        musicExport.job=std::async(std::launch::async,[items=std::move(items),dir,overwrite,unique]() mutable {
            musicExportRun(std::move(items),dir,overwrite,unique);
        });
    }catch(...){
        std::lock_guard<std::mutex> g(musicExport.lock);
        musicExport.error="Nao foi possivel iniciar a exportacao";
        musicExport.finished=true;
        musicExport.active.store(false);
        throw;
    }
}
static void musicExportShutdown(){
    musicExport.cancel.store(true);
    if(musicExport.job.valid()){
        try{musicExport.job.get();}catch(...){}
    }
}
static J musicStatus(){
    J j={{"ready",musicLibrary.ready},{"dir",musicLibrary.dir},{"error",musicLastError.empty()?musicLibrary.error:musicLastError},
        {"count",musicLibrary.musicEntries},{"sfx",musicLibrary.sfxEntries},
        {"containers",musicLibrary.containerEntries},{"duplicates",musicLibrary.duplicateEntries}};
    J list=J::array();
    for(const auto& t:musicLibrary.tracks){
        list.push_back({{"id",t.id},{"entry",t.entry},{"title",t.title},{"composers",t.composers},
            {"duration",t.duration},{"has_loop",t.hasLoop},{"loop_start",t.loopStart},{"loop_end",t.loopEnd},
            {"note_ons",t.noteOns},{"programs",t.programs},{"vags",t.vags},{"psf",t.psfRef},
            {"seq_sha256",t.seqSha.substr(0,16)}});
    }
    j["tracks"]=list;
    j["export"]=musicExportSnapshot();
    return j;
}
static J musicStateJson(){
    J j={{"loaded",bool(musicPlayer)},{"track",musicCurrentTrack},
        {"pos",musicPlayer?musicPlayer->position():0.0},
        {"dur",musicPlayer?musicPlayer->seq.duration:0.0},
        {"ended",musicPlayer?musicPlayer->ended:false},
        {"key_ons",musicPlayer?musicPlayer->keyOns:0ull},
        {"dropped",musicPlayer?musicPlayer->droppedNotes:0ull}};
    return j;
}
static std::future<void> importing;
static std::atomic<unsigned> imported{0};
static S slotStamp(const Slot& slot){
    char stamp[48]{};
    if(slot.exists()){
        auto path=fs::exists(slot.main())?slot.main():slot.previous();
        auto t=fs::last_write_time(path);
        auto wall=std::chrono::system_clock::now()+(t-decltype(t)::clock::now());
        auto sec=std::chrono::system_clock::to_time_t(std::chrono::time_point_cast<std::chrono::system_clock::duration>(wall));
        if(auto lt=std::localtime(&sec))std::strftime(stamp,sizeof stamp,"%Y-%m-%d  %H:%M",lt);
    }
    return stamp;
}
// A save slot is usable only if the host can verify its header and MAC (main
// file, or the previous copy when the latest write was interrupted). Results
// are cached by path, size and modification time so status polling stays cheap.
static std::map<S,bool> slotVerifyCache;
static bool slotValid(const Slot& slot){
    for(const fs::path& file:{slot.main(),slot.previous()}){
        std::error_code ec;
        if(!fs::exists(file,ec)||ec)continue;
        auto size=fs::file_size(file,ec);
        if(ec)continue;
        auto time=fs::last_write_time(file,ec);
        if(ec)continue;
        S cacheKey=file.string()+"|"+std::to_string(size)+"|"+std::to_string(static_cast<long long>(time.time_since_epoch().count()));
        auto it=slotVerifyCache.find(cacheKey);
        if(it==slotVerifyCache.end()){
            bool ok=true;
            try{slot.verified(file);}catch(...){ok=false;}
            if(slotVerifyCache.size()>=256)slotVerifyCache.clear();
            it=slotVerifyCache.emplace(std::move(cacheKey),ok).first;
        }
        if(it->second)return true;
    }
    return false;
}
static S status(){
    S failure;
    if(importing.valid() && importing.wait_for(std::chrono::seconds(0))==std::future_status::ready){
        try{importing.get();}
        catch(const std::exception& e){failure=e.what();}
    }
    J stamps=J::array();
    J stampsValid=J::array();
    for(auto& slot:slots){
        stamps.push_back(slotStamp(slot));
        stampsValid.push_back(slotValid(slot));
    }
    const bool campaignExists=hasCampaignBackup();
    const bool campaignOk=campaignExists&&slotValid(campaignSlot());
    const S campaignStamp=slotStamp(campaignSlot());
    J chapterList=J::array();
    for(int c=0;c<kChapterCount;c++){
        bool snapshot=false;
        try{snapshot=chapterSlot(c).exists();}catch(const std::exception&){}
        chapterList.push_back(J{{"chapter",c},{"unlocked",unlockedChapters.contains(c)},{"snapshot",snapshot}});
    }
    int currentChapter=-1;
    if(game){
        U chapter=word(game->cpu.ram+0xaa840);
        if(chapter<kChapterCount)currentChapter=int(chapter);
    }
    bool available=englishAvailable();
    return J{{"portuguese",portuguese},{"ptCount",ptLines.size()},{"english",requested},{"available",available},
        {"packages",packages},{"warnings",warnings},{"directory",utf(root/"mods")},{"local",fs::exists(local)},
        {"ready",requested?available:ready()},{"progress",double(imported.load())/sectors},{"busy",importing.valid()},{"error",failure},{"slots",stamps},
        {"slotsValid",stampsValid},{"hasCampaign",campaignExists},{"campaignStamp",campaignStamp},{"campaignValid",campaignOk},
        {"chapters",chapterList},{"replay",replayChapter},{"chapter",currentChapter},
        {"active",bool(game)},{"ngplus",ngplusEnabled()},{"music",musicStatus()},{"config",readLauncherConfig()},
        {"runtimeLegacy",legacyRuntime},{"runtimeApi",runtimeApi}}.dump();
}
static void importImage(fs::path src){
    if(src.extension()==".cue"||src.extension()==".CUE"){
        S cue=readFile(src,16384);
        auto first=cue.find('"'),end=cue.find('"',first+1);
        require(first!=S::npos&&end!=S::npos&&cue.find("MODE2/2352")!=S::npos,"Expected MODE2/2352");
        S name=cue.substr(first+1,end-first-1);
        require(name.find_first_of("/\\:")==S::npos,"Invalid CUE");
        src=src.parent_path()/fs::u8path(name);
    }
    size_t size=fs::file_size(src);
    bool raw=size==sectors*2352;
    require(raw||size==sectors*2048,"Incorrect disc size");
    auto tmp=root/"import.partial";
    {
        std::ifstream in(src,std::ios::binary);
        std::ofstream out(tmp,std::ios::binary|std::ios::trunc);
        std::array<B,2352> block{};
        picosha2::hash256_one_by_one source,iso;
        for(U i=0;i<sectors;i++){
            int width=raw?2352:2048;
            require(bool(in.read((char*)block.data(),width)),"Partial disc");
            B* p=block.data()+(raw?24:0);
            if(raw)source.process(block.data(),block.data()+width);
            iso.process(p,p+2048);
            out.write((char*)p,2048);
            imported.store(i+1,std::memory_order_relaxed);
        }
        out.close();
        source.finish();iso.finish();
        require(bool(out)&&(!raw||picosha2::get_hash_hex_string(source)==binHash)&&picosha2::get_hash_hex_string(iso)==isoHash[0],"Invalid disc SHA-256");
    }
    fs::rename(tmp,root/"disc.iso");
}
struct CampaignArt {
    int chapter=-1;
    S party;
};
static CampaignArt readCampaign(const B* ram){
    CampaignArt a;
    // 0x148f0 indexes the chapter TIM table. 0x20a84 copies a character
    // record into one of three 40-byte active slots (0xff means empty).
    U chapter=word(ram+0xaa840);
    if(chapter>=20||ram[0xab2f8]!=0)return a;
    a.chapter=int(chapter);
    for(int i=0;i<3;i++){
        B id=ram[0xab2f8+i*40];
        if(id<4&&a.party.find(char('0'+id))==S::npos)a.party+=char('0'+id);
    }
    return a;
}
static CampaignArt lastCampaign(const std::vector<Slot>& available){
    std::vector<std::pair<fs::file_time_type,std::pair<const Slot*,fs::path>>> candidates;
    for(auto& slot:available)for(auto path:{slot.main(),slot.previous()}){
        std::error_code ec;
        auto time=fs::last_write_time(path,ec);
        if(!ec)candidates.push_back({time,{&slot,path}});
    }
    std::stable_sort(candidates.begin(),candidates.end(),[](auto& a,auto& b){return a.first>b.first;});
    for(auto& entry:candidates)try{
        auto& [slot,path]=entry.second;
        S bytes=slot->verified(path);
        auto meta=J::parse(bytes.substr(magic.size(),bytes.size()-magic.size()-sizeof(Cpu)));
        if(meta.at("abi")!=abi||meta.at("size")!=sizeof(Cpu)||meta.at("boot").get<bool>())continue;
        return readCampaign((const B*)bytes.data()+bytes.size()-sizeof(Cpu)+offsetof(Cpu,ram));
    }catch(const std::exception&){continue;}
    return {};
}
static bool campaignTexture(const S& key,B* dst){
    const bool member=key.starts_with("member");
    int id=std::stoi(key.substr(member?6:7));
    if(id<0||id>=(member?4:20))return false;
    static const char* names[]={"SHJ","HRN","AIB","SRT"};
    S file=member?S("PTY/T/")+names[id]+".TIM":"T/"+std::to_string(100+id).substr(1)+"T.TIM";
    auto entry=readJson(runtimeDir/"generated"/"disc.json").at("files").at(file);
    auto size=entry.at(1).get<U>();
    if(size<32832||size>77344)return false;
    std::ifstream iso(japanDisc(),std::ios::binary);
    iso.seekg(entry.at(0).get<U>()*2048ull);
    S buf(size,0);
    if(!iso.read(buf.data(),size))return false;
    auto p=(const B*)buf.data();
    if(word(p)!=16||word(p+4)!=(member?8:9))return false;
    U clut=word(p+8);
    if(clut<44||clut>524||size!=20+clut+(member?32768:76800))return false;
    if((!member&&clut!=524)||(member&&clut<(id==3?108u:76u)))return false;
    auto pixels=p+20+clut;
    auto paint=[&](B* out,int index){
        U color=p[20+2*index]|(U(p[21+2*index])<<8);
        for(int j=0;j<3;j++)out[j]=B(((color>>(5*j))&31)*255/31);
        out[3]=255;
    };
    if(!member){
        for(int i=0;i<320*240;i++)paint(dst+i*4,pixels[i]);
        return true;
    }
    // Independent head/body tiles in the original 4-bit party atlases.
    memset(dst,0,40*64*4);
    auto tile=[&](int x,int y,int w,int h,int dx,int dy,int palette){
        for(int j=0;j<h;j++)for(int i=0;i<w;i++){
            int k=(y+j)*256+x+i;
            int index=(pixels[k/2]>>(4*(k%2)))&15;
            if(index)paint(dst+((dy+j)*40+dx+i)*4,index+16*palette);
        }
    };
    switch(id){
    // The protagonist is the field idle pose the game itself composes: body
    // piece (28,18,25x33) on palette row 0, head piece (20,54,21x22) on row 2
    // (traced GPU draws on the town map: slate-blue cap, orange fringe, purple
    // coat, blue shirt, yellow trousers, brown shoes and satchel).
    case 0:tile(28,18,25,33,7,30,0);tile(20,54,21,22,7,13,2);break;
    case 1:tile(0,24,32,34,1,28,0);tile(0,0,25,22,6,11,1);break;
    case 2:tile(0,0,24,38,8,24,1);break;
    case 3:tile(0,42,35,44,1,18,2);tile(0,0,21,20,9,1,2);break;
    }
    return true;
}
// Original SLPS-01787, indexed 8-bit TIM. Only cache the two verified
// blocks, beside the player's local ISO, never beside public binaries.
static bool launcherArt(bool title,void* dst){
    try{
        const int w=title?320:232,h=title?240:116;
        const S name=title?"TITLE.TIM":"LOAD.TIM";
        const S hash=title?"c014f29321c65dd60c6fedb57d9725b047c86ff0e9451384f97a044a7a28c025":
                           "fdca5d3e3bad81b5b76de8c42a38ec44daafe06f2752e54d5c9417317aeb3858";
        auto path=japanDisc().parent_path()/"launcher-art"/name;
        const size_t size=544+w*h;
        S tim;
        try{tim=readFile(path,size);}catch(...){}
        if(tim.size()!=size||hexDigest(tim)!=hash){
            auto entry=readJson(runtimeDir/"generated"/"disc.json").at("files").at("FONT/"+name);
            if(entry.at(1).get<size_t>()!=size)return false;
            std::ifstream iso(japanDisc(),std::ios::binary);
            iso.seekg(entry.at(0).get<U>()*2048ull);
            tim.resize(size);
            if(!iso.read(tim.data(),size)||hexDigest(tim)!=hash)return false;
            try{writeFile(path,tim);}catch(...){ /* read-only profile */ }
        }
        if(dst){
            auto out=static_cast<B*>(dst);
            for(int i=0;i<w*h;i++){
                int off=20+2*B(tim[544+i]);
                U color=B(tim[off])|(U(B(tim[off+1]))<<8);
                for(int shift:{0,5,10})*out++=B(((color>>shift)&31)*255/31);
                *out++=(title||color)?255:0;
            }
        }
        return true;
    }catch(...){return false;}
}
static int dispatch(const char* operation,const char* argument,int keys,void* rgb,void* samples,char* out){
    try{
        S op=operation,arg=argument;
        // Save files may still be settling in the background writer; every op
        // except the per-frame tick reads or replaces them.
        if(op=="save"||op=="load"||op=="preview"||op=="new"||op=="newGamePlus"||
           op=="resumeCampaign"||op=="stop")flushPendingSaves();
        if(op=="campaign"){
            auto saved=lastCampaign(slots);
            auto current=game?readCampaign(game->cpu.ram):saved;
            S description=std::to_string(saved.chapter)+":"+current.party;
            memcpy(out,description.c_str(),description.size()+1);
            return 0;
        }
        if(op=="art"&&(arg.starts_with("member")||arg.starts_with("chapter")))
            return rgb&&ready()&&campaignTexture(arg,(B*)rgb)?0:-1;
        if(op=="art")return rgb&&ready()&&launcherArt(arg=="title",rgb)?0:-1;
        if(importing.valid() && (op=="new"||op=="newGamePlus"||op=="load"||op=="toggle"||op=="reload"))
            throw std::runtime_error("Import in progress");
        if(op=="musicReload"){
            S failure;
            musicStop();
            bool ok=musicLibraryEnsure(true,&failure);
            snprintf(out,65536,"%s",ok?"":failure.c_str());
            return ok?0:-1;
        }
        if(op=="musicPlay"){
            if(!musicLibrary.ready && !musicLibraryEnsure(false,nullptr))
                throw std::runtime_error(musicLibrary.error.empty()?S("Biblioteca de musicas indisponivel"):musicLibrary.error);
            int index=int(std::stoul(arg));
            require(index>=0 && size_t(index)<musicLibrary.tracks.size(),"Faixa invalida");
            const auto t=musicLibrary.tracks.at(size_t(index));
            auto loadOnce=[&](std::vector<uint8_t>& seqB,std::vector<uint8_t>& vabB,S& err)->bool{
                if(!lmusic::loadTrackFiles(musicLibraryDir(),t,seqB,vabB,err))return false;
                auto p=std::make_unique<lmusic::Player>();
                if(!p->load(seqB,vabB,err))return false;
                musicPlayer=std::move(p);
                return true;
            };
            std::vector<uint8_t> seqB,vabB;
            S err;
            if(!loadOnce(seqB,vabB,err)){
                // Cache might be stale: rebuild once and retry.
                S failure;
                if(!musicLibraryEnsure(true,&failure) || size_t(index)>=musicLibrary.tracks.size())
                    throw std::runtime_error(err.empty()?S("Falha ao carregar a faixa"):err);
                const auto t2=musicLibrary.tracks.at(size_t(index));
                if(!lmusic::loadTrackFiles(musicLibraryDir(),t2,seqB,vabB,err))
                    throw std::runtime_error(err.empty()?S("Falha ao carregar a faixa"):err);
                auto p=std::make_unique<lmusic::Player>();
                if(!p->load(seqB,vabB,err))
                    throw std::runtime_error(err.empty()?S("Falha ao carregar a faixa"):err);
                musicPlayer=std::move(p);
            }
            musicLoopHead.reset();
            musicCurrentTrack=index;
            out[0]=0;
            return 0;
        }
        if(op=="musicMix"){
            int frames=std::clamp(std::stoi(arg.empty()?"735":arg),0,london::audio::tickFrames);
            require(samples!=nullptr,"Saida de audio ausente");
            if(!musicPlayer) return 0;
            return mixPlaylist(static_cast<int16_t*>(samples),frames,keys!=0);
        }
        if(op=="musicStop"){
            musicStop();
            out[0]=0;
            return 0;
        }
        if(op=="musicSeek"){
            require(bool(musicPlayer),"Nenhuma faixa carregada");
            musicPlayer->seek(std::stod(arg));
            musicLoopHead.reset();
            return 0;
        }
        if(op=="musicState"){
            auto reply=musicStateJson().dump();
            require(reply.size()<65536,"Music state too large");
            memcpy(out,reply.c_str(),reply.size()+1);
            return 0;
        }
        if(op=="musicExportStart"){
            // Returns the standard status (with music.export) so the launcher
            // can see active/needs_confirm in one round trip.
            musicExportStart(arg);
        }
        if(op=="musicExportState"){
            auto reply=musicExportSnapshot().dump();
            require(reply.size()<65536,"Music export state too large");
            memcpy(out,reply.c_str(),reply.size()+1);
            return 0;
        }
        if(op=="musicExportCancel"){
            musicExport.cancel.store(true);
            auto reply=musicExportSnapshot().dump();
            require(reply.size()<65536,"Music export state too large");
            memcpy(out,reply.c_str(),reply.size()+1);
            return 0;
        }
        if(op=="stop"||op=="new"||op=="load"||op=="edition"||op=="init"||op=="replay"||op=="resumeCampaign"){
            clearHistory();
            memCards.resetRuntime();
            fastLoadResume=false;
            fastLoadLastFade=0;
            resetBattleState();
        }
        if(op=="rewind"){
            int width=320,height=240;
            {
                const S view=arg.substr(0,arg.find(':'));
                const auto x=view.find('x');
                if(x!=S::npos){width=std::stoi(view.substr(0,x));height=std::stoi(view.substr(x+1));}
                else width=view.empty()?320:std::stoi(view);
            }
            require(game && width>=320 && width<=560,"Invalid rewind");
            require(height==240||(width==320&&height>240&&height<=800),"Invalid rewind height");
            out[0]=0;
            if(history.empty()){
                module(game->english).rgb(&game->cpu,(B*)rgb);
                return 1;
            }
            if(!rewindWait){
                // Keep the oldest frame available while the key is held.
                if(!elapsedTicks && history.size()>1)history.pop_back();
                *game=history.back().machine;
                fastLoadResume=false;
                fastLoadLastFade=game->fadeValue();
                // Snapshots keep patched RAM, but reload the active dialogue
                // check so reused buffers are re-validated after a rewind.
                ptInvalidateScanSnapshot();
                game->ptDirty=true;
                game->ptActiveSig=0;
                game->refreshView=true;
                elapsedTicks=0;
                rewindWait=3;
            }
            --rewindWait;
            const auto& past=history.back();
            memcpy(out,past.caption.c_str(),past.caption.size()+1);
            if((width==past.width && height==past.height) ||
               (past.width==320 && past.height==240)){
                memcpy(rgb,past.pixels.data(),past.pixels.size());
                return (past.width>320||past.height>240)?3:1;
            }
            module(game->english).rgb(&game->cpu,(B*)rgb);
            return 1;
        }
        if(op=="tick"||op=="playTick"){
            int width=320,height=240;
            {
                const S view=arg.substr(0,arg.find(':'));
                const auto x=view.find('x');
                if(x!=S::npos){width=std::stoi(view.substr(0,x));height=std::stoi(view.substr(x+1));}
                else width=view.empty()?320:std::stoi(view);
            }
            const bool fastForward=arg.find(":ff")!=S::npos;
            require(width>=320&&width<=560,"Unsupported view width");
            require(height==240||(width==320&&height>240&&height<=800),"Unsupported view height");
            auto& source=module(game->english);
            if(source.viewBegin){
                if(game->refreshView){
                    source.viewBegin(nullptr,0,0);
                    game->refreshView=false;
                }
                source.viewBegin(&game->cpu,width,height);
            }
            int mapBefore=game->mapValue(),chapterBefore=game->chapterValue(),modeBefore=game->modeValue();
            // Battle speed and autobattle (Settings -> Gameplay). Subtick game
            // frames run only while mode==6, with the module's audio hold flag
            // set and without mixing SPU output: the guest audio engine keeps
            // its 1x clock and the displayed frame still mixes one 735-frame
            // tick, so music/sound speed and pitch stay normal. Autobattle
            // injects a confirm press in game frames (2 pressed / 6 released)
            // from battle start through the result screens.
            auto autoKey=[&]()->U{
                if(!autoBattleOption)return 0;
                const int m=game->modeValue();
                if(m==6)battleAutoWindow=true;
                else if(m==1)battleAutoWindow=false;
                return battleAutoWindow&&(battleKeyFrame%8)<2?0x20u:0u;
            };
            if(autoBattleOption&&game->modeValue()==6&&!battleAutoWindow)resetBattleState();
            bool restored=false;
            const int speed=op=="playTick"?std::clamp(battleSpeedOption,0,3):0;
            const int extras=kBattleSpeedSubticks[speed];
            auto& holdModule=module(game->english);
            // Fast-forward: run the extra game frame with the vblank audio
            // update held, so music/SFX keep the 1x clock while the picture
            // advances two frames per displayed frame.
            if(fastForward && holdModule.battleHold && !restored){
                holdModule.battleHold(1);
                ++battleKeyFrame;
                const bool r=game->tick(keys|autoKey(),(B*)rgb,(short*)samples,false,false);
                holdModule.battleHold(0);
                if(portuguese&&game->english)patchEnglishDialogue(*game);
                if(r)restored=true;
            }
            if(extras>0&&modeBefore==6&&holdModule.battleHold){
                const auto start=std::chrono::steady_clock::now();
                for(int k=0;k<extras;k++){
                    if(game->modeValue()!=6)break;
                    if(k>0&&speed==3&&
                       std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count()>kBattleInstantBudgetMs)
                        break;
                    ++battleKeyFrame;
                    const U frameKeys=keys|autoKey();
                    holdModule.battleHold(1);
                    const bool r=game->tick(frameKeys,(B*)rgb,(short*)samples,false,false);
                    holdModule.battleHold(0);
                    if(portuguese&&game->english)patchEnglishDialogue(*game);
                    if(r){restored=true;break;}
                }
            }
            if(!restored){
                ++battleKeyFrame;
                restored=game->tick(keys|autoKey(),(B*)rgb,(short*)samples,true,true);
            }
            if(fastLoad&&op=="playTick"&&!restored&&game->fadeValue()!=0){
                int mode=game->modeValue();
                int fade=game->fadeValue();
                bool sceneChange=game->mapValue()!=mapBefore||game->chapterValue()!=chapterBefore||mode!=modeBefore;
                // A mode-0 fade only triggers after two consecutive changing
                // frames, so static dark overlays keep waiting for input.
                bool changing=fade!=fastLoadLastFade&&fastLoadLastFade!=0;
                bool loadFade=sceneChange||((mode==1||mode==6)&&fade>=64)||
                    (mode==0&&fade>=64&&changing)||fastLoadResume;
                fastLoadResume=false;
                if(loadFade){
                    // pt-BR dialogue patching is part of the per-frame host
                    // pipeline; keep it between emulated frames like the
                    // normal playTick loop so copied text stays translated.
                    if(portuguese&&game->english)patchEnglishDialogue(*game);
                    int warped=0,stall=0,lastFade=fade,lastReads=int(debugReadCalls);
                    int lastMap=game->mapValue(),lastChapter=game->chapterValue(),lastMode=mode;
                    while(game->fadeValue()!=0&&warped<kFastLoadMaxFrames){
                        if(game->tick(0,(B*)rgb,(short*)samples,false)){restored=true;break;}
                        if(portuguese&&game->english)patchEnglishDialogue(*game);
                        warped++;
                        int nowFade=game->fadeValue();
                        bool moved=nowFade!=lastFade||int(debugReadCalls)!=lastReads||
                            game->mapValue()!=lastMap||game->chapterValue()!=lastChapter||game->modeValue()!=lastMode;
                        if(moved){
                            stall=0;lastFade=nowFade;lastReads=int(debugReadCalls);
                            lastMap=game->mapValue();lastChapter=game->chapterValue();lastMode=game->modeValue();
                        }else if(++stall>=60)break;
                    }
                    if(warped)module(game->english).rgb(&game->cpu,(B*)rgb);
                    fastLoadResume=game->fadeValue()!=0&&stall<60&&warped>=kFastLoadMaxFrames;
                }
            }
            if(op=="playTick"&&game)fastLoadLastFade=game->fadeValue();
            if(portuguese&&game->english)patchEnglishDialogue(*game);
            if(source.viewBegin&&(game->refreshView||restored))source.viewBegin(nullptr,0,0);
            bool expanded=(width>320||height>240) && source.viewRgb &&
                source.viewRgb(&game->cpu,(B*)rgb,width,height);
            S caption=captionFor(*game);
            memcpy(out,caption.c_str(),caption.size()+1);
            if(op=="playTick"){
                if(restored)clearHistory();
                rewindWait=0;
                // Ten snapshots per second, capped by kHistoryLimit.
                if(history.empty() || ++elapsedTicks>=6){
                    if(history.size()>=kHistoryLimit)history.pop_front();
                    history.emplace_back(*game,expanded?width:320,expanded?height:240,(B*)rgb,caption);
                    elapsedTicks=0;
                }
            }
            return int(restored)|(expanded?2:0);
        }
        if(op=="init"){
            scan();
            selected=readJson(root/"packages.json").value("enabled",std::vector<S>{});
            try{packagesLoad();}catch(const std::exception& e){selected.clear();packagesLoad();warnings.push_back(e.what());}
            discPreload.start(moduleImage(requested));
        }else if(op=="settings"){
            auto settings=J::parse(arg);
            writeFile(root/"launcher.json",settings.dump());
            applyGameplayOptions(settings);
            memCards.configure(root);
        }else if(op=="edition"){
            require(arg=="en"||arg=="ja"||arg=="pt-BR","Unsupported language");
            require(arg!="pt-BR"||!ptLines.empty(),"No pt-BR subtitles");
            bool en=arg=="en"||arg=="pt-BR";
            if(en)require(englishAvailable(),"English edition unavailable");
            if(game)module(en);
            writeFile(root/"game-language.txt",arg);
            portuguese=arg=="pt-BR";
            requested=en;
            discPreload.start(moduleImage(en));
        }else if(op=="import"){
            require(!game,"End session first");
            require(!importing.valid(),"Import in progress");
            modules[0].reset();
            imported=0;
            importing=std::async(std::launch::async,importImage,arg=="local"?local:fs::u8path(arg));
        }else if(op=="stop"){game.reset();replayChapter=-1;memCards.resetRuntime();}
        else if(op=="newGamePlus"){
            require(ngplusEnabled(),"New Game+ is not enabled");
            fastLoadResume=false;fastLoadLastFade=0;
            ngplusSeed.pending=false;
            // Capture the player's progression before touching any file.
            if(game&&replayChapter>=0&&hasCampaignBackup()){
                ngplusTakeSlot(campaignSlot());
            }else if(game){
                ngplusSeed.takeFrom(game->cpu.ram);
            }else{
                auto source=ngplusSourceSlot();
                require(source!=nullptr,"No campaign save for New Game+");
                ngplusTakeSlot(*source);
            }
            ngplusBackup();
            ngplusClearSelection();
            replayChapter=-1;
            game=std::make_unique<Game>(requested);
            game->fresh=true;
            ngplusSeed.pending=true;
        }else if(op=="cardInfo"){
            S reply=memCards.info().dump();
            require(reply.size()<65536,"Card info too large");
            memcpy(out,reply.c_str(),reply.size()+1);
            return 0;
        }else if(op=="cardFormat"){
            require(arg=="0"||arg=="1","Invalid card slot");
            S err;
            if(!memCards.formatCard(std::stoi(arg),err))throw std::runtime_error(err);
        }else if(op=="cardExport"||op=="cardImport"){
            auto bar=arg.find('|');
            require(bar!=S::npos,"Card path missing");
            S slotText=arg.substr(0,bar);
            require(slotText=="0"||slotText=="1","Invalid card slot");
            int slot=std::stoi(slotText);
            fs::path path=fs::u8path(arg.substr(bar+1));
            S err;
            bool ok=op=="cardExport"?memCards.exportCard(slot,path,err):
                memCards.importCard(slot,path,err);
            if(!ok)throw std::runtime_error(err);
        }else if(op=="cardExportSave"){
            auto nameBreak=arg.find('|');
            require(nameBreak!=S::npos,"Card save name missing");
            auto pathBreak=arg.find('|',nameBreak+1);
            require(pathBreak!=S::npos,"Card path missing");
            S slotText=arg.substr(0,nameBreak);
            require(slotText=="0"||slotText=="1","Invalid card slot");
            int slot=std::stoi(slotText);
            S name=arg.substr(nameBreak+1,pathBreak-nameBreak-1);
            fs::path path=fs::u8path(arg.substr(pathBreak+1));
            S err;
            if(!memCards.exportSave(slot,name,path,err))throw std::runtime_error(err);
        }
        else if(op=="new"){
            replayChapter=-1;
            clearCampaignBackup();
            game=std::make_unique<Game>(requested);
            game->fresh=true;
        }
        else if(op=="toggle"||op=="reload"){
            require(!game,"End session first");
            auto old=selected;
            if(op=="toggle"){
                auto it=std::find(selected.begin(),selected.end(),arg);
                if(it==selected.end())selected.push_back(arg);else selected.erase(it);
            }else scan();
            try{packagesLoad();writeFile(root/"packages.json",J{{"enabled",selected}}.dump());}
            catch(...){selected=old;throw;}
        }else if(op=="export"){
            auto raw=dialogue(*game);require(!raw.empty(),"No supported dialogue");
            auto file=root/"dialogue.private.json";
            J rows=readJson(file);
            auto id=hexDigest(raw);
            if(!rows.contains(id)){
                auto text=SDL_iconv_string("UTF-8","CP932",raw.c_str(),raw.size()+1);
                require(text!=nullptr,"CP932 unavailable");
                rows[id]={{"source",text},{"translation",""}};
                SDL_free(text);
                writeFile(file,rows.dump(2));
            }
        }else if(op=="replay"){
            int chapter=int(std::stoul(arg));
            require(chapter>=0&&chapter<kChapterCount,"Invalid chapter");
            require(unlockedChapters.contains(chapter),"Chapter is locked");
            auto source=chapterSlot(chapter);
            require(source.exists(),"Chapter snapshot missing");
            if(game&&replayChapter<0)game->save(campaignSlot());
            auto candidate=std::make_unique<Game>(requested);
            candidate->load(source);
            game=std::move(candidate);
            replayChapter=chapter;
        }else if(op=="resumeCampaign"){
            bool backup=hasCampaignBackup();
            Slot source=backup?campaignSlot():slots.front();
            require(backup||source.exists(),"No main campaign available");
            auto candidate=std::make_unique<Game>(requested);
            candidate->load(source);
            game=std::move(candidate);
            replayChapter=-1;
            if(backup)clearCampaignBackup();
        }else if(op=="save"||op=="load"||op=="preview"){
            require(!arg.empty()&&arg.size()<=6&&
                std::all_of(arg.begin(),arg.end(),[](char c){return c>='0'&&c<='9';}),"Invalid save slot");
            const size_t index=std::stoul(arg);
            require(index<slots.size(),"Invalid save slot");
            auto& slot=slots[index];
            if(op=="load"){
                auto candidate=std::make_unique<Game>(requested);
                candidate->load(slot);game=std::move(candidate);
                replayChapter=-1;
            }else if(op=="save"){
                require(index!=0,"Automatic slot is read-only");
                require(bool(game),"No active game");
                game->save(slot);
                S shot(230400,0);
                module(game->english).rgb(&game->cpu,(B*)shot.data());
                writeFile(slot.dir/"preview.rgb",shot);
            }else{
                auto shot=readFile(slot.dir/"preview.rgb",230400);
                require(shot.size()==230400,"Invalid thumbnail");
                memcpy(rgb,shot.data(),shot.size());return 0;
            }
        }
        if(op=="guide"){
            S reply=guideStateJson().dump();
            require(reply.size()<65536,"Guide state too large");
            memcpy(out,reply.c_str(),reply.size()+1);
            return 0;
        }
        if(op=="guideArt"){
            int id=std::stoi(arg);
            guideLoad();
            auto it=guideEntries.find(id);
            require(it!=guideEntries.end()&&it->second.sprW>0&&it->second.sprH>0,"Sprite unavailable");
            S data=readFile(guideSpriteDir()/("spr_"+std::to_string(id)+".rgba"),4<<20);
            size_t need=size_t(it->second.sprW)*size_t(it->second.sprH)*4;
            require(data.size()==need&&rgb,"Sprite data mismatch");
            memcpy(rgb,data.data(),need);
            snprintf(out,65536,"%d %d",it->second.sprW,it->second.sprH);
            return 0;
        }
        auto reply=status();
        require(reply.size()<65536,"Settings too large");
        memcpy(out,reply.c_str(),reply.size()+1);
        return 0;
    }catch(const std::exception& e){snprintf(out,65536,"%s",e.what());return -1;}
}
static fs::path profile(){
#ifdef _WIN32
    if(auto p=SDL_getenv("LOCALAPPDATA"))return fs::u8path(p)/"LondonRecompiled"/"SLPS01787";
#elif defined(__ANDROID__)
    return fs::path(SDL_GetAndroidInternalStoragePath())/"profile";
#else
    if(auto p=SDL_getenv("XDG_DATA_HOME"))return fs::u8path(p)/"LondonRecompiled"/"SLPS01787";
    if(auto p=SDL_getenv("HOME"))return fs::u8path(p)/".local/share/LondonRecompiled/SLPS01787";
#endif
    throw std::runtime_error("No profile directory");
}
static void setup(){
#ifdef __ANDROID__
    base=fs::path(SDL_GetAndroidInternalStoragePath())/"private-v1";
    fs::create_directories(base);
    size_t size=0;
    auto index=(char*)SDL_LoadFile("bundle.txt",&size);
    require(index!=nullptr,"Missing asset index");
    std::istringstream names(S(index,size));SDL_free(index);
    S name;
    while(std::getline(names,name)){
        if(name.empty())continue;
        fs::path file=base/name;
        
        auto data=(char*)SDL_LoadFile(name.c_str(),&size);
        require(data!=nullptr,"Asset "+name);
        writeFile(file,S(data,size));SDL_free(data);
    }
#else
    base=fs::u8path(SDL_GetBasePath());
#endif
    fs::current_path(base);
#ifdef LONDON_PORTABLE
    root=portableData/(smoke?"test-profile":"profile");
#else
    runtimeDir=base;
    root=smoke?base/"test-profile":profile();
    if(smoke){
        if(const char* testRoot=SDL_getenv("LONDON_TEST_ROOT"))if(*testRoot)root=fs::u8path(testRoot);
    }
#endif
    fs::create_directories(root);
    local=base/"original.bin";
    if(!fs::exists(local))local=base/"original.iso";
    if(!fs::exists(local))local=base/"London Seirei Tanteidan (Japan).cue";
    for(int i=0;i<4&&!fs::exists(local);i++)local=local.parent_path().parent_path()/local.filename();
    loadPortuguese();
    ptPatchedRanges.clear();
    ptPageRegion=PtPageRegion{};
    ptExtraAccents.clear();
    auto choice=fs::exists(root/"game-language.txt")?readFile(root/"game-language.txt",16):S{};
    int count=0;
    auto locales=SDL_GetPreferredLocales(&count);
    S system=(locales&&count>0&&locales[0]->language)?locales[0]->language:"";
    SDL_free(locales);
    requested=useEnglish(choice,system,!ptLines.empty());
    if(smoke){
        require(useEnglish("","pt",true)&&useEnglish("","",false)&&!useEnglish("","ja",true)
            &&useEnglish("en","ja",true)&&!useEnglish("ja","en",true)
            &&useEnglish("pt-BR","en",true)&&useEnglish("pt-BR","en",false),"Game language");
        std::cout<<"PASS game language rules. System="<<system<<" selected="
            <<(choice=="pt-BR"&&!ptLines.empty()?"pt-BR":requested?"en":"ja")<<"\n";
    }
    portuguese=choice=="pt-BR"&&!ptLines.empty();
    if(!smoke)applyGameplayOptions(readJson(root/"launcher.json"));
    indexSlots();
    loadChapters();
    memCards.configure(root);
    // Optional music library: reuse a verified cache or extract it from the
    // player's own disc. Failures stay on the music page and never block play.
    musicLibraryEnsure(false);
}
// Exercise the real lookup with dialogue records from the local test disc.
// Only the disposable test machine receives a staged dialogue pointer.
static void testPortuguese(){
    if(ptLines.empty())return;
    auto probe=std::make_unique<Game>(false);
    auto& ram=probe->cpu.ram;
    auto data=readFile(japanDisc(),size_t(sectors)*2048);
    std::set<S> matched;
    portuguese=true;
    for(size_t i=0;i+12<=data.size() && matched.size()<ptLines.size();++i){
        auto src=reinterpret_cast<const B*>(data.data()+i);
        if(!ptRecord(src))continue;
        U size=word(src+4)&65535;
        if(size>2048||i+12+size>data.size()||src[size+10]!=0||src[size+11]!=10)continue;
        auto id=hexDigest(data.substr(i+10,size));
        if(!ptLines.contains(id))continue;
        memcpy(ram+0x1000,src,size+12);
        ram[0xaa82c]=0xa2;
        put(ram+0xaa8d8,0x1000+size+12);
        require(captionFor(*probe)==ptLines.at(id).get<S>(),"pt-BR caption mismatch");
        portuguese=false;
        require(captionFor(*probe).empty(),"Caption visible in Japanese test");
        portuguese=true;
        matched.insert(id);
    }
    portuguese=false;
    std::cout<<"pt-BR records matched on disc: "<<matched.size()<<"/"<<ptLines.size()<<"\n";
    require(!matched.empty(),"No matching pt-BR dialogue records");
    std::set<S> paired;
    for(const auto& [key,id]:englishCaptionKeys())if(!id.empty())paired.insert(id);
    std::cout<<"pt-BR mapped to English: "<<paired.size()<<"/"<<matched.size()<<"\n";
    require(paired==matched,"Incomplete English subtitle mapping");
    for(const auto& [key,value]:ptLines.items()){
        if(matched.contains(key))continue;
        // These prefixes identify records observed after name substitution in RAM.
        const bool named=key.starts_with("f8e204")||key.starts_with("d52fb9")||key.starts_with("7b26ae");
        std::cout<<"pt-BR "<<key.substr(0,8)<<(named?
            " dynamic: player name interpolated in RAM; requires matching name":
            " missing from disc; needs investigation")<<"\n";
        require(named,"Unexpected missing pt-BR dialogue record");
    }
}
static void testMenuStrings(){
    if(ptPkg.menus.empty())return;
    auto& exe=module(true).exe;
    size_t exeEnd=exe.size()>2048?exe.size()-2048:0;
    size_t ok=0;
    for(const auto& e:ptPkg.menus){
        size_t off=e.off-0x800;
        require(off+e.raw.size()<=exeEnd&&off+e.slot<=exeEnd,"Menu offset in module: "+e.id);
        require(!memcmp(exe.data()+0x800+off,e.raw.data(),e.raw.size()),"Menu English source changed: "+e.id);
        require(exe[0x800+off+e.raw.size()]==0,"Menu English terminator: "+e.id);
        require(int(e.pt.size())+1<=e.slot,"Menu slot: "+e.id);
        ok++;
    }
    std::cout<<"pt-BR menu strings in English module: "<<ok<<"/"<<ptPkg.menus.size()<<"\n";
}
// Validate the rebuilt M/ page archives: every ":\DD" record in the patched
// files must have a decoded body entry (newspaper, cases, items, notices,
// dossiers, destinations) and the file headers/EOF markers stay intact.
static void testPageArchive(){
    if(ptPkg.pageFiles.empty())return;
    size_t records=0;
    for(const auto& pf:ptPkg.pageFiles){
        require(pf.data.size()>=64&&pf.data.front()=='=',"Page archive header: "+pf.name);
        for(size_t i=0;i+5<=pf.data.size();i++){
            if((i==0||pf.data[i-1]=='\n')&&pf.data[i]==':'&&
               pf.data[i+1]>='0'&&pf.data[i+1]<='9'&&
               pf.data[i+2]>='0'&&pf.data[i+2]<='9'&&
               pf.data[i+3]=='\r'&&pf.data[i+4]=='\n')records++;
        }
    }
    require(records==ptPkg.pageTexts.size(),"Page archive record count");
    size_t bytes=0;
    for(const auto& t:ptPkg.pageTexts){
        require(!t.raw.empty(),"Empty page text: "+t.id);
        bytes+=t.raw.size();
    }
    require(bytes>0,"Empty page archive text");
    std::cout<<"pt-BR page records: "<<records<<"/"<<ptPkg.pageTexts.size()
             <<" ("<<ptPkg.pageFiles.size()<<" archive files)\n";
}
// Exercises the optional music library: real format classification, local
// extraction, cache recovery, live synthesis and the dispatch ops the launcher
// drives. Rendering runs through the same SPU mixer as the game runtime.
static void testMusic(){
    const auto dir=musicLibraryDir();
    std::error_code ec;
    std::vector<char> msgBuf(65536);
    char* out=msgBuf.data();
    auto call=[&](const char* op,const char* arg="",int keys=0,void* samples=nullptr){
        int rc=dispatch(op,arg,keys,nullptr,samples,out);
        require(rc>=0,out);
        return rc;
    };
    // 1) Automatic extraction from the player's disc (fresh build).
    musicLibraryEnsure(true);
    require(musicLibrary.ready,"Music library build failed: "+musicLibrary.error);
    require(musicLibrary.containerEntries==83,"SOUND.PAC container count");
    require(musicLibrary.musicEntries==27,"Music entry count");
    require(musicLibrary.sfxEntries==55 && musicLibrary.duplicateEntries==1 && musicLibrary.skippedEntries==0,
        "Music/SFX classification counts");
    const auto& tracks=musicLibrary.tracks;
    require(tracks.size()==27,"Music track count");
    // 2) Identified formats and track metadata: PSF order 01..26 then the
    //    prologue cue (entry 62) that the public rips omit.
    require(tracks.front().entry==40 && tracks.front().psfRef=="Zophar PSF 01","First track identity");
    require(tracks[24].entry==82 && tracks[24].hasLoop,"Duplicate bank keeps the playable VAB (entry 82)");
    require(tracks[25].entry==39 && tracks[25].psfRef=="Zophar PSF 26","Ending theme identity");
    require(tracks[26].entry==62 && !tracks[26].hasLoop && tracks[26].duration>8.0 && tracks[26].duration<9.2,
        "Prologue cue (entry 62) classification");
    for(const auto& t:tracks){
        require(t.composers.size()==2 && t.composers[0]=="Yukinori Kikuchi" && t.composers[1]=="Yuji Ogawa",
            "Music composer credits");
        require(t.title.empty(),"Unconfirmed titles must stay empty");
        require(t.duration>5.0 && t.noteOns>=40,"Track metadata bounds");
        require(t.hasLoop? (t.loopEnd>t.loopStart && t.loopStart>=0 && t.loopEnd<=t.duration+0.1) : t.entry==62,"Loop markers");
    }
    require(std::abs(tracks[0].duration-120.71)<0.05,"Track 1 duration");
    require(std::abs(tracks[25].duration-120.18)<0.05,"Track 26 duration");
    {
        auto manifest=J::parse(readFile(dir/"manifest.json",4<<20));
        require(manifest.at("schema")=="london-music-v1","Manifest schema");
        require(manifest.at("counts").at("music")==27,"Manifest music count");
        require(manifest.at("credits").at("music").size()==2,"Manifest credits");
        require(manifest.at("tracks").at(0).at("title_status")=="unconfirmed","Manifest title status");
    }
    // 3) Render every track through the shared SPU synthesizer: complete,
    //    audible, no clipping, no dropped notes, loop-bounded length.
    long totalFrames=0; int minPeak=1<<30,maxPeak=0; double minRms=1e9;
    for(size_t i=0;i<tracks.size();++i){
        if(musicPlayer) musicPlayer.reset();
        char idx[16]; snprintf(idx,sizeof idx,"%zu",i);
        require(call("musicPlay",idx)==0,out);
        std::array<short,1470> buf{};
        double peak=0,sumsq=0; long count=0;
        int guard=0;
        while(musicPlayer && !musicPlayer->ended && guard++<200000){
            int n=call("musicMix","735",0,buf.data());
            require(n>0,"musicMix failed: "+S(out));
            for(int k=0;k<n*2;++k){
                double v=buf[size_t(k)];
                peak=std::max(peak,std::abs(v));
                sumsq+=v*v; ++count;
                require(v<32767.0 && v>-32768.0,"Music output clipped");
            }
            totalFrames+=n;
        }
        require(musicPlayer && musicPlayer->ended,"Music track did not finish: "+std::to_string(i));
        require(musicPlayer->droppedNotes==0,"Dropped music notes on track "+std::to_string(i+1));
        require(musicPlayer->keyOns>=uint64_t(tracks[i].noteOns)*8/10,"Too few key-ons on track "+std::to_string(i+1));
        double rms=count?std::sqrt(sumsq/count):0;
        double dur=musicPlayer->now;
        require(rms>40.0,"Silent music track "+std::to_string(i+1));
        require(dur>tracks[i].duration-0.05 && dur<tracks[i].duration+4.2,"Rendered length "+std::to_string(i+1));
        minPeak=std::min(minPeak,int(peak)); maxPeak=std::max(maxPeak,int(peak)); minRms=std::min(minRms,rms);
    }
    // 4) Registers match the retail driver: values read from the game's own
    //    SPU registers while the prologue cue plays (frame 260 of a capture).
    {
        require(call("musicPlay","26")==0,out);
        std::array<short,1470> buf{};
        bool sawMain=false,sawBass=false;
        auto checkRegs=[&](double until){
            while(musicPlayer && musicPlayer->now<until && !musicPlayer->ended)
                call("musicMix","256",0,buf.data());
            for(int v=0;v<24;++v){
                const int b=v*16;
                auto reg=[&](int o){return musicPlayer->spu.soundReg(b+o);};
                if(!musicPlayer->spu.voices[v].stage) continue;
                if(reg(0)==5866 && reg(2)==5866 && reg(4)==2315 && reg(8)==0xaaee && reg(10)==0xdceb) sawMain=true;
                if(reg(0)==1791 && reg(2)==1268 && reg(4)==1299 && reg(8)==0xabff && reg(10)==0xdfec) sawBass=true;
            }
        };
        checkRegs(1.83);
        require(sawMain,"Music main voice registers differ from the game");
        checkRegs(2.83);
        require(sawBass,"Music bass voice registers differ from the game");
        // Seek: restarting mid-track resumes with the same sounding notes.
        double before=musicPlayer->now;
        require(call("musicSeek","4.0")==0,out);
        require(std::abs(musicPlayer->now-4.0)<1e-6,"Music seek position");
        int n=call("musicMix","735",0,buf.data());
        require(n>0 && musicPlayer->now>4.0,"Music seek playback");
        call("musicState");
        J st=J::parse(S(out));
        require(st.at("loaded").get<bool>()==true && st.at("track")==26 && st.at("dur").get<double>()>8.0,"Music state json");
        require(call("musicStop")>=0 && !musicPlayer && musicCurrentTrack<0,"Music stop");
    }
    {
        std::array<short,1470> buf{};
        require(call("musicPlay","0")==0,out);
        const auto first=tracks.front();
        require(call("musicSeek",std::to_string(first.loopEnd-.09).c_str())==0,out);
        double previous=musicPlayer->now;
        bool wrapped=false;
        for(int i=0;i<20;++i){
            require(call("musicMix","735",1,buf.data())==735,"Loop output lost frames");
            if(musicPlayer->now<previous){
                require(!wrapped && musicPlayer->now>=first.loopStart && musicPlayer->now<first.loopStart+.045,
                    "Music repeat did not wrap to the score marker");
                wrapped=true;
            }
            previous=musicPlayer->now;
        }
        require(wrapped && !musicPlayer->ended,"Music marker loop did not continue playing");
        call("musicStop");
        std::cout<<"PASS playlist repeat-one marker splice (real SEQ, fixed sample count)\n";
    }
    // 5) Incomplete cache recovery: damage one asset, the verifier must reject
    //    the cache and a reload must rebuild it from the disc.
    {
        auto seqPath=dir/lmusic::u8p(tracks[3].seqFile);
        const auto good=lmusic::readBytes(seqPath,4<<20);
        auto damaged=good; damaged[damaged.size()/2]^=0xff;
        lmusic::writeBytes(seqPath,damaged.data(),damaged.size());
        auto broken=lmusic::loadLibrary(dir);
        require(!broken.ready,"Damaged music cache accepted");
        S failure;
        require(musicLibraryEnsure(false,&failure) && musicLibrary.ready,"Music cache recovery failed");
        require(lmusic::sha256Hex(lmusic::readBytes(seqPath,4<<20))==tracks[3].seqSha,"Recovered asset hash");
        fs::remove(dir/"manifest.json",ec);
        require(!lmusic::loadLibrary(dir).ready,"Missing manifest accepted");
        require(musicLibraryEnsure(false,nullptr) && musicLibrary.ready,"Music recovery without manifest");
    }
    // 6) Extraction failure never throws or blocks play: a bad disc path just
    //    reports an error.
    {
        S err;
        const bool ok=lmusic::buildLibrary(root/"does-not-exist.iso",runtimeDir/"generated"/"disc.json",dir/".negative-test",nullptr,err);
        require(!ok && !err.empty(),"Bad disc path not rejected");
        require(fs::exists(japanDisc()),"Disc lost after failed extraction");
    }
    // 7) Local WAV export ("baixar"): one track and all tracks with metadata,
    //    bit-identical PCM against the live player, conflict/unique/overwrite
    //    handling, unwritable folder, cancel and missing-cache recovery.
    {
        const fs::path exportRoot=dir/".export-test";
        std::error_code ee;
        fs::remove_all(exportRoot,ee);
        struct WavInfo{
            uint64_t fileSize=0,dataOffset=0; uint32_t rate=0,dataBytes=0; uint16_t channels=0,bits=0;
            std::map<S,S> tags;
        };
        auto readWavInfo=[&](const fs::path& path){
            WavInfo w;
            w.fileSize=fs::file_size(path);
            std::ifstream in(path,std::ios::binary);
            require(bool(in),"Open WAV: "+utf(path));
            auto rd=[&](void* p,size_t n){require(bool(in.read(static_cast<char*>(p),std::streamsize(n))),"Read WAV: "+utf(path));};
            char hdr[12];rd(hdr,12);
            require(!memcmp(hdr,"RIFF",4)&&!memcmp(hdr+8,"WAVE",4),"WAV signature: "+utf(path));
            uint32_t riff=0;memcpy(&riff,hdr+4,4);
            require(uint64_t(riff)+8==w.fileSize,"WAV RIFF size: "+utf(path));
            while(in.tellg()<std::streamoff(w.fileSize)){
                char ch[8];
                if(!in.read(ch,8))break;
                require(bool(in),"WAV chunk header: "+utf(path));
                uint32_t sz=0;memcpy(&sz,ch+4,4);
                if(!memcmp(ch,"fmt ",4)){
                    char f[16];rd(f,16);
                    require(sz==16,"WAV fmt size");
                    uint16_t fmt=0;memcpy(&fmt,f,2);memcpy(&w.channels,f+2,2);
                    memcpy(&w.rate,f+4,4);memcpy(&w.bits,f+14,2);
                    require(fmt==1&&w.channels==2&&w.rate==44100&&w.bits==16,"WAV PCM format");
                }else if(!memcmp(ch,"LIST",4)){
                    require(sz>=4&&sz<(4u<<20),"WAV LIST size");
                    S list(sz,'\0');rd(list.data(),sz);
                    require(list.compare(0,4,"INFO")==0,"WAV LIST INFO");
                    size_t p=4;
                    while(p+8<=list.size()){
                        S id=list.substr(p,4);
                        uint32_t n=0;memcpy(&n,list.data()+p+4,4);p+=8;
                        require(p+n<=list.size(),"WAV INFO tag");
                        S value=list.substr(p,n);
                        while(!value.empty()&&value.back()=='\0')value.pop_back();
                        w.tags[id]=value;
                        p+=n+(n&1);
                    }
                }else if(!memcmp(ch,"data",4)){
                    w.dataOffset=uint64_t(in.tellg());
                    w.dataBytes=sz;
                    in.seekg(std::streamoff(sz+(sz&1)),std::ios::cur);
                }else in.seekg(std::streamoff(sz+(sz&1)),std::ios::cur);
            }
            require(w.rate==44100&&w.dataBytes>0&&w.dataOffset>0,"WAV chunks: "+utf(path));
            return w;
        };
        auto exportState=[&](){
            require(dispatch("musicExportState","",0,nullptr,nullptr,out)>=0,"musicExportState dispatch");
            return J::parse(S(out));
        };
        auto startExport=[&](const J& req){
            const S arg=req.dump();
            const int rc=dispatch("musicExportStart",arg.c_str(),0,nullptr,nullptr,out);
            require(rc>=0,S("Music export start: ")+out);
            return exportState();
        };
        auto waitExport=[&](const char* what){
            const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(240);
            J st;
            for(;;){
                st=exportState();
                if(!st.value("active",false))return st;
                require(std::chrono::steady_clock::now()<deadline,S("Music export timeout: ")+what);
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
            }
        };
        auto hasPartFile=[&](const fs::path& folder){
            if(!fs::is_directory(folder))return false;
            for(const auto& e:fs::directory_iterator(folder))if(e.path().extension().string()==".part")return true;
            return false;
        };
        // 7a) One track (prologue cue, 8.59 s) with title/composer metadata and
        //     PCM identical to what the player queues.
        const fs::path oneDir=exportRoot/"one";
        J st=startExport({{"dir",lmusic::utf(oneDir)},{"tracks",J::array({26})},{"label","Faixa"}});
        require(st.value("active",false),"Export one did not start");
        st=waitExport("one");
        require(st.value("finished",false)&&!st.value("cancelled",false)&&st.value("error",S()).empty(),
            "Export one failed: "+st.value("error",S()));
        require(st.value("count",0)==1&&st.value("total",0)==1&&st.value("done",0)==1,"Export one counts");
        require(st.value("file",S())=="27 - Faixa 27.wav","Export one file name: "+st.value("file",S()));
        const fs::path oneFile=oneDir/"27 - Faixa 27.wav";
        require(fs::is_regular_file(oneFile),"Export one missing");
        require(uint64_t(st.value("bytes",0))==fs::file_size(oneFile),"Export one byte count");
        const WavInfo wi=readWavInfo(oneFile);
        require(wi.tags.at("INAM")=="Faixa 27","WAV title tag");
        require(wi.tags.at("IART")=="Yukinori Kikuchi; Yuji Ogawa","WAV composer tag");
        require(wi.tags.at("IPRD")=="London Seirei Tanteidan Recompiled","WAV album tag");
        require(wi.tags.at("ITRK")=="27","WAV track tag");
        require(wi.tags.at("ICMT").find("SOUND.PAC entrada 62")!=S::npos&&
                wi.tags.at("ICMT").find("Faixa 27 de 27.")!=S::npos&&
                wi.tags.at("ICMT").find("sem equivalente publico")!=S::npos,"WAV comment tag");
        require(wi.tags.at("ICOP").find("detentores")!=S::npos,"WAV copyright tag");
        require(wi.tags.at("ISFT")=="London Recompiled","WAV software tag");
        const double wavSeconds=double(wi.dataBytes/4)/44100.0;
        require(wavSeconds>tracks[26].duration-0.05&&wavSeconds<tracks[26].duration+4.2,"Exported duration");
        require(wi.fileSize==wi.dataOffset+wi.dataBytes+((wi.dataBytes&1)?1:0),"WAV data not at end");
        {
            std::vector<short> live;
            std::array<short,1470> buf{};
            require(call("musicPlay","26")==0,out);
            while(musicPlayer&&!musicPlayer->ended){
                require(call("musicMix","735",0,buf.data())>0,"musicMix during export compare");
                live.insert(live.end(),buf.begin(),buf.end());
            }
            require(musicPlayer&&musicPlayer->ended,"Player track end");
            call("musicStop");
            size_t frames=live.size()/2;
            while(frames>0&&live[frames*2-2]==0&&live[frames*2-1]==0)--frames;
            live.resize(frames*2);
            auto fileBytes=lmusic::readBytes(oneFile,4<<20);
            require(fileBytes.size()==wi.dataOffset+wi.dataBytes,"WAV read size");
            require(wi.dataBytes==live.size()*2,"Exported PCM length differs from player");
            require(!memcmp(fileBytes.data()+wi.dataOffset,live.data(),wi.dataBytes),"Exported PCM differs from live player");
            const short* samples=reinterpret_cast<const short*>(fileBytes.data()+wi.dataOffset);
            long long sumsq=0; int peak=0;
            for(size_t k=0;k<live.size();++k){
                const int v=std::abs(int(samples[k]));
                peak=std::max(peak,v); sumsq+=1LL*v*v;
            }
            require(peak>1000&&peak<32767,"Exported audio range");
            require(std::sqrt(double(sumsq)/double(live.size()))>40.0,"Exported audio silent");
        }
        // 7b) All 27 tracks: names, metadata, duration and totals.
        const fs::path allDir=exportRoot/"all";
        st=startExport({{"dir",lmusic::utf(allDir)},{"tracks","all"},{"label","Faixa"}});
        require(st.value("active",false),"Export all did not start");
        st=waitExport("all");
        require(st.value("finished",false)&&!st.value("cancelled",false)&&st.value("error",S()).empty(),
            "Export all failed: "+st.value("error",S()));
        require(st.value("count",0)==27&&st.value("done",0)==27,"Export all count");
        const double allElapsed=st.value("elapsed",0.0);
        double totalSeconds=0; uint64_t totalBytes=0;
        for(size_t i=0;i<27;++i){
            char name[64];snprintf(name,sizeof name,"%02zu - Faixa %02zu.wav",i+1,i+1);
            const fs::path p=allDir/name;
            require(fs::is_regular_file(p),"Export all missing "+S(name));
            const WavInfo w=readWavInfo(p);
            char expectTitle[32];snprintf(expectTitle,sizeof expectTitle,"Faixa %02zu",i+1);
            require(w.tags.at("INAM")==expectTitle,"Export all title "+S(name));
            require(w.tags.at("ITRK")==std::to_string(i+1),"Export all track "+S(name));
            require(w.tags.at("ICMT").find("SOUND.PAC entrada "+std::to_string(tracks[i].entry))!=S::npos,"Export all entry "+S(name));
            const double sec=double(w.dataBytes/4)/44100.0;
            require(sec>tracks[i].duration-4.0&&sec<tracks[i].duration+4.2,"Export all duration "+S(name));
            totalSeconds+=sec; totalBytes+=w.fileSize;
        }
        require(uint64_t(st.value("bytes",0))==totalBytes,"Export all total bytes");
        require(totalSeconds>2020.0&&totalSeconds<2048.0+27*4.3,"Export all total duration");
        // 7c) Existing file: refused with a conflict list, then unique name,
        //     then overwrite after the file was damaged.
        const auto shaBefore=lmusic::sha256Hex(lmusic::readBytes(oneFile,4<<20));
        st=startExport({{"dir",lmusic::utf(oneDir)},{"tracks",J::array({26})},{"label","Faixa"}});
        require(!st.value("active",false)&&st.value("needs_confirm",false),"Existing file not flagged");
        require(st.contains("conflicts")&&st["conflicts"].is_array()&&st["conflicts"].size()==1&&
            st["conflicts"][0]=="27 - Faixa 27.wav","Conflict list");
        require(lmusic::sha256Hex(lmusic::readBytes(oneFile,4<<20))==shaBefore,"Conflict touched the file");
        st=startExport({{"dir",lmusic::utf(oneDir)},{"tracks",J::array({26})},{"label","Faixa"},{"unique",true}});
        st=waitExport("unique");
        require(st.value("error",S()).empty()&&st.value("count",0)==1,"Unique export failed: "+st.value("error",S()));
        require(st.value("file",S())=="27 - Faixa 27 (2).wav","Unique file name: "+st.value("file",S()));
        require(readWavInfo(oneDir/"27 - Faixa 27 (2).wav").tags.at("INAM")=="Faixa 27","Unique metadata title");
        {const char junk[]="lixo";lmusic::writeBytes(oneFile,junk,4);}
        st=startExport({{"dir",lmusic::utf(oneDir)},{"tracks",J::array({26})},{"label","Faixa"},{"overwrite",true}});
        st=waitExport("overwrite");
        require(st.value("error",S()).empty()&&st.value("count",0)==1,"Overwrite export failed: "+st.value("error",S()));
        require(fs::is_regular_file(oneFile)&&fs::is_regular_file(oneDir/"27 - Faixa 27 (2).wav"),"Overwrite removed files");
        require(lmusic::sha256Hex(lmusic::readBytes(oneFile,4<<20))==shaBefore,"Overwrite did not replace the damaged file");
        // 7d) Unwritable destinations are rejected before any file is written.
        const fs::path notDir=exportRoot/"blocked-file";
        fs::create_directories(exportRoot,ee);
        {std::ofstream f(notDir,std::ios::binary|std::ios::trunc);f<<"x";}
        {
            const S arg=J{{"dir",lmusic::utf(notDir)},{"tracks",J::array({26})}}.dump();
            require(dispatch("musicExportStart",arg.c_str(),0,nullptr,nullptr,out)<0,"File path accepted as export folder");
        }
#ifdef __linux__
        if(geteuid()!=0){
            const fs::path roDir=exportRoot/"readonly";
            fs::create_directories(roDir);
            fs::permissions(roDir,fs::perms::owner_write|fs::perms::group_write|fs::perms::others_write,fs::perm_options::remove,ee);
            const S arg=J{{"dir",lmusic::utf(roDir)},{"tracks",J::array({26})}}.dump();
            const int rc=dispatch("musicExportStart",arg.c_str(),0,nullptr,nullptr,out);
            fs::permissions(roDir,fs::perms::owner_write|fs::perms::group_write|fs::perms::others_write,fs::perm_options::add,ee);
            require(rc<0,"Read-only folder accepted as export destination");
        }
#endif
        // 7e) Cancel stops an all-tracks export without leaving partial files.
        const fs::path cancelDir=exportRoot/"cancel";
        st=startExport({{"dir",lmusic::utf(cancelDir)},{"tracks","all"},{"label","Faixa"}});
        require(st.value("active",false),"Cancel export did not start");
        require(dispatch("musicExportCancel","",0,nullptr,nullptr,out)>=0,"musicExportCancel dispatch");
        st=waitExport("cancel");
        require(!st.value("active",false),"Cancel remained active");
        if(!st.value("cancelled",false))require(st.value("count",0)==27,"Cancel neither cancelled nor complete");
        require(!hasPartFile(cancelDir),"Leftover .part file after cancel");
        require(st.value("error",S()).empty(),"Cancel reported error: "+st.value("error",S()));
        // 7f) Missing library cache: export re-extracts from the disc first.
        S backup=dir.string();backup+=".bak";
        fs::remove_all(backup,ee);
        fs::rename(dir,backup,ee);
        require(!ee,"Library backup rename");
        musicLibrary=lmusic::Library{};
        const fs::path recoverDir=root/"export-recover-test";
        fs::remove_all(recoverDir,ee);
        st=startExport({{"dir",lmusic::utf(recoverDir)},{"tracks",J::array({26})},{"label","Faixa"}});
        st=waitExport("recover");
        require(st.value("error",S()).empty()&&st.value("count",0)==1,
            "Export after missing cache failed: "+st.value("error",S()));
        require(musicLibrary.ready&&fs::is_regular_file(recoverDir/"27 - Faixa 27.wav"),"Recovered library or file missing");
        fs::remove_all(backup,ee);
        fs::remove_all(recoverDir,ee);
        fs::remove_all(exportRoot,ee);
        // 7g) Missing disc and missing cache: export is refused cleanly and
        //     nothing is written. Only the disposable smoke disc copy moves.
        {
            const fs::path disc=japanDisc();
            const fs::path noDiscDir=root/"export-nodisc-test";
            fs::remove_all(noDiscDir,ee);
            const S discBak=disc.string()+".bak";
            S libBak=dir.string()+".bak";
            fs::remove_all(discBak,ee);
            fs::remove_all(libBak,ee);
            std::error_code e1,e2,e3,e4;
            fs::rename(disc,discBak,e1);
            fs::rename(dir,libBak,e2);
            const bool moved=!e1&&!e2;
            int rc=-1; S message;
            if(moved){
                musicLibrary=lmusic::Library{};
                const S arg=J{{"dir",lmusic::utf(noDiscDir)},{"tracks",J::array({26})}}.dump();
                rc=dispatch("musicExportStart",arg.c_str(),0,nullptr,nullptr,out);
                message=out;
            }
            if(!e2)fs::rename(libBak,dir,e3);
            if(!e1)fs::rename(discBak,disc,e4);
            require(moved&&!e3&&!e4,"Missing-disc test restore");
            require(rc<0&&message.find("Copia original indisponivel")!=S::npos,
                "Export without disc/cache accepted or wrong error: "+message);
            require(!fs::exists(noDiscDir/"27 - Faixa 27.wav"),"Export wrote a file without disc or cache");
            fs::remove_all(noDiscDir,ee);
            require(musicLibraryEnsure(false,nullptr)&&musicLibrary.ready,"Library reload after missing-disc test");
        }
        char timing[32];snprintf(timing,sizeof timing,"%.1f",allElapsed);
        std::cout<<"PASS music export: WAV one/all 27 ("<<int(totalSeconds)<<" s, "<<(totalBytes>>20)
            <<" MiB; all 27 in "<<timing<<" s), RIFF INFO tags, PCM equals live player, conflicts, overwrite, cancel, permissions, missing disc, cache recovery\n";
    }
    std::cout<<"PASS music library: 27 tracks (26 PSF + prologue cue), credits, duration "
        <<totalFrames/44100<<" s rendered, peak "<<minPeak<<".."<<maxPeak<<", min RMS "<<int(minRms)
        <<", registers match game, seek, cache recovery\n";
}
static void testRun(bool en){
    requested=en;
    portuguese=!en&&!ptLines.empty();
    std::set<S> captions;
    auto g=std::make_unique<Game>(en);
    std::vector<B> frame(230400);
    std::array<short,1470> pcm{};
    for(int i=0;i<=3500;i++){
        U keys=(50<=i&&i<55)?0x800:(80<=i&&i<83)?0x4000:((100<=i&&i<105)||(i>190&&i%30<4))?32:0;
        g->tick(keys,frame.data(),pcm.data());
        auto text=captionFor(*g);
        if(!text.empty())captions.insert(text);
        if(i==1700||i==3500){
            const char* expected=i==3500?"fc57d894e94b95b7d7fee77e9896d2e5b1f1800c233ff985f4ff5f9e16d526fa":
                en?"7f7d1c54278408bf710bf407194ed7eb6ca1f8750df65d95639232b049dd4328":
                   "53a5c869494eddf3a15af872449e26dc5ab4c37714d2dc7b72995ec1ba662319";
            require(picosha2::hash256_hex_string(frame.begin(),frame.end())==expected,"Frame mismatch");
        }
    }
    std::cout<<"Distinct subtitles in opening: "<<captions.size()<<"\n";
    g->save(slots[2]);
    auto other=std::make_unique<Game>(!en);
    other->load(slots[2]);
    require(!memcmp(&g->cpu,&other->cpu,sizeof(Cpu))&&other->english==en,"Restore mismatch");
    for(int i=0;i<60;i++){
        g->tick(32768,frame.data(),pcm.data());
        other->tick(32768,frame.data(),pcm.data());
    }
    require(!memcmp(&g->cpu,&other->cpu,sizeof(Cpu)),"Replay mismatch");

    {
        auto probe=std::make_unique<Game>(*g);
        auto& m=probe->cpu;
        auto hit=[&](int slot,U hp,U damage,U member,U expected){
            U base=0xb5ac0+200*slot;
            if(slot<3)m.ram[0xab2f8+40*slot]=B(member);
            put(m.ram+base+30,(20u<<16)|hp);
            m.pc=0x8001a6f4;m.next=m.pc+4;m.pending=0;
            m.r[19]=0x80000000|base;m.r[3]=damage;
            probe->run(4);
            require(m.pc==0x8001a704&&word(m.ram+base+30)==((20u<<16)|expected),"Debug HP damage mismatch");
        };
        applyGameplayOptions(J::object());
        hit(0,5,5,0,0);
        applyGameplayOptions(J{{"debugSurvival",true}});
        for(int i=0;i<3;i++){
            hit(i,5,3,i,2);hit(i,5,5,i,1);hit(i,5,8,i,1);hit(i,1,1,i,1);
        }
        hit(1,0,0,1,0);hit(2,5,5,255,0);hit(3,5,5,0,0);
        applyGameplayOptions(J::object());
        hit(0,5,5,0,0);
        std::cout<<"PASS Debugging party HP floor, enemy, empty slot, KO and disable "<<en<<"\n";
    }
    {
        // Battle speed and autobattle options: faithful defaults, every valid
        // value, invalid fallback, and the runtime's audio-hold export that
        // keeps the guest sound clock at 1x during accelerated battle frames.
        applyGameplayOptions(J::object());
        require(battleSpeedOption==0&&!autoBattleOption,"Battle speed defaults");
        require(module(en).battleHold!=nullptr,"Runtime module lacks battle_hold_audio");
        for(int speed=0;speed<=3;++speed){
            const bool autoOn=speed%2==0;
            applyGameplayOptions(J{{"battleSpeed",speed},{"autobattle",autoOn}});
            require(battleSpeedOption==speed&&autoBattleOption==autoOn,"Battle speed setting");
        }
        applyGameplayOptions(J{{"battleSpeed",9},{"autobattle","true"}});
        require(battleSpeedOption==0&&!autoBattleOption,"Battle speed invalid fallback");
        applyGameplayOptions(J::object());
        resetBattleState();
        std::cout<<"PASS battle speed options, defaults, validation and audio-hold runtime export "<<en<<"\n";
    }
#ifndef __ANDROID__
    // Use isolated signed fixtures, never write to a player's slots.
    {
        auto fixture=std::make_unique<Game>(*g);
        auto ram=fixture->cpu.ram;
        auto dir=root/"artwork-test";
        std::vector<Slot> candidates{{dir/"a",en},{dir/"b",en},{dir/"bad",en}};
        auto now=fs::file_time_type::clock::now();
        for(int i=0;i<2;i++){
            put(ram+0xaa840,i);
            ram[0xab2f8]=0;ram[0xab320]=i?2:255;ram[0xab348]=i?1:255;
            fixture->save(candidates[i]);
            fs::last_write_time(candidates[i].main(),now+std::chrono::seconds(i*5));
            if(fs::exists(candidates[i].previous()))
                fs::last_write_time(candidates[i].previous(),now-std::chrono::seconds(10));
        }
        writeFile(candidates[2].main(),"incomplete");
        fs::last_write_time(candidates[2].main(),now+std::chrono::seconds(10));
        auto recent=lastCampaign(candidates);
        require(recent.chapter==1&&recent.party=="021","Latest valid campaign");
        fs::last_write_time(candidates[0].main(),now+std::chrono::seconds(7));
        recent=lastCampaign(candidates);
        require(recent.chapter==0&&recent.party=="0","Solo campaign");
        if(!en){
            std::vector<B> image(320*240*4);
            for(int chapter=0;chapter<20;chapter++)
                require(campaignTexture("chapter"+std::to_string(chapter),image.data()),"Chapter TIM");
            // Party members come from the original 4-bit atlases, composed the
            // way the game draws them. The hero (id 0) is the field idle pose:
            // SHJ.TIM body (28,18,25x33) palette row 0 with the head
            // (20,54,21x22) on row 2 -- slate-blue cap, orange fringe, purple
            // coat, blue shirt, yellow trousers, brown shoes and satchel.
            for(int member=0;member<4;member++)
                require(campaignTexture("member"+std::to_string(member),image.data()),"Member TIM");
            require(campaignTexture("member0",image.data()),"Hero TIM");
            const B* hero=image.data();
            int brown=0,yellow=0,purple=0,mauve=0,blue=0,rose=0,cap=0,fringe=0;
            for(int i=0;i<40*64;i++){
                const B* p=hero+i*4;
                if(!p[3])continue;
                auto is=[&](int r,int g,int b){return p[0]==r&&p[1]==g&&p[2]==b;};
                brown+=is(115,65,8);yellow+=is(255,230,123);purple+=is(123,65,106);
                mauve+=is(180,131,148);blue+=is(74,82,156);rose+=is(172,115,115);
                cap+=is(98,131,139)+is(57,90,139);fringe+=is(205,65,41);
            }
            require(brown==82&&yellow==25&&purple==34&&mauve==35&&blue==17&&rose==0&&
                cap==86&&fringe==11,"Hero palette mismatch");
        }
        std::cout<<"PASS latest valid campaign, party order, chapter and member art "<<en<<"\n";
    }
#endif
    clearHistory();
    game=std::make_unique<Game>(*g);
    std::vector<char> msg(65536);
    auto step=[&](const char* op,int keys=32768){
        int rc=dispatch(op,"320",keys,frame.data(),pcm.data(),msg.data());
        require(rc>=0,msg.data());
        return rc;
    };
    step("playTick");
    auto first=std::make_unique<Game>(*game);
    auto firstPixels=frame;
    for(int i=0;i<6;i++)step("playTick");
    auto last=std::make_unique<Game>(*game);
    auto lastPixels=frame;
    auto lastAudio=pcm;
    step("rewind");
    require(history.size()==1 && frame==firstPixels && !memcmp(&first->cpu,&game->cpu,sizeof(Cpu)),"Rewind state mismatch");
    for(int i=0;i<6;i++)step("playTick");
    require(frame==lastPixels && pcm==lastAudio && !memcmp(&last->cpu,&game->cpu,sizeof(Cpu)) &&
        last->events==game->events && last->enabled==game->enabled && last->pending==game->pending &&
        last->lba==game->lba,"Rewind replay mismatch");
    // F3 runs two playTicks per frame: snapshots still advance at ~10/s and
    // memory stays capped at kHistoryLimit complete machine snapshots.
    for(int i=0;i<kHistoryLimit*6+30;i++)step("playTick",i%2?32768:0);
    require(history.size()==kHistoryLimit,"Speed history cap mismatch");
    require(history.back().pixels.size()==320*240*3,"History frame size");
    // Holding F2 restores the previous snapshot and repeats it while the key
    // is held, then steps back again on a fresh press.
    auto expected=std::make_unique<Game>(history[history.size()-2].machine);
    auto expectedPixels=history[history.size()-2].pixels;
    const size_t full=history.size();
    require(step("rewind")==1 && frame==expectedPixels &&
        !memcmp(&expected->cpu,&game->cpu,sizeof(Cpu)),"Held rewind state mismatch");
    for(int i=0;i<2;i++){
        step("rewind");
        require(history.size()==full-1 && frame==expectedPixels &&
            !memcmp(&expected->cpu,&game->cpu,sizeof(Cpu)),"Held rewind repeat mismatch");
    }
    step("rewind");
    require(history.size()==full-2,"Held rewind step mismatch");
    // Rewinding must never touch save files: saving after a rewind stores the
    // restored machine and loads back identically.
    game->save(slots[2]);
    auto restored=std::make_unique<Game>(!en);
    restored->load(slots[2]);
    require(!memcmp(&game->cpu,&restored->cpu,sizeof(Cpu)),"Rewind save mismatch");
    step("stop");
    require(history.empty()&&!game,"Stale rewind data");
    std::cout<<"PASS rewind state, replay, RGB, PCM, speed cap, hold, saves and cleanup "<<en<<"\n";
    std::cout<<"PASS native replay and restore "<<en<<"\n";
}
int main(int argc,char** argv){
    try{
        S option=argc>1?argv[1]:"";
        smoke=option=="--smoke"||option=="--verify";
        fullDiscVerify=option=="--verify";
        if(const char* force=SDL_getenv("LONDON_FULL_VERIFY"))if(*force)fullDiscVerify=true;
        bool direct=false;
#ifdef LONDON_PORTABLE
        base=fs::u8path(SDL_GetBasePath());
        InstallRequest request=parseInstallArgs(argc,argv,base);
        portableData=request.data;
        direct=request.direct;
        if(request.runtimeCheck){
            auto check=checkRuntime(request.data);
            std::cout<<runtimeCheckJson(check)<<"\n";
            return check.state==RuntimeState::Compatible||check.state==RuntimeState::Legacy?0:2;
        }
        if(request.migrateRuntime){
            auto check=checkRuntime(request.data);
            if(check.state==RuntimeState::Incompatible||check.state==RuntimeState::Incomplete){
                S removeError;
                if(!removeRuntime(request.data,&removeError)){
                    std::cerr<<"Cannot remove old runtime: "<<removeError<<"\n";
                    return 1;
                }
                std::cout<<"Runtime migration: removed "<<runtimeStateName(check.state)
                    <<" runtime-v3 (profile and saves kept)\n";
            }else{
                std::cout<<"Runtime migration: nothing to do ("<<runtimeStateName(check.state)<<")\n";
            }
            return 0;
        }
        const bool headless=request.headless||request.direct||smoke||option=="--prepare";
        if(headless){
            runtimeDir=runInstall(request,base,nullptr);
            auto check=checkRuntime(request.data);
            legacyRuntime=check.legacy;runtimeApi=check.apiVersion;
        }else{
            auto check=checkRuntime(request.data);
            if(check.state==RuntimeState::Incompatible||check.state==RuntimeState::Incomplete){
                if(!confirmRuntimeMigration(check,request.data,base))return 0;
                S removeError;
                if(!removeRuntime(request.data,&removeError))
                    throw std::runtime_error("Cannot remove old runtime: "+removeError);
                request.game.clear(); // ask for the original BIN/CHD again
                check=checkRuntime(request.data);
            }
            if((check.state==RuntimeState::Compatible||check.state==RuntimeState::Legacy)&&request.game.empty()){
                runtimeDir=request.data/"runtime-v3";
                legacyRuntime=check.legacy;runtimeApi=check.apiVersion;
            }else{
                if(request.game.empty()){
                    request.game=chooseGameFile();
                    if(request.game.empty())return 0;
                }
                InstallProgress progress;
                runtimeDir=launchPreparation(request,base,progress);
                if(runtimeDir.empty())return 0;
                auto after=checkRuntime(request.data);
                legacyRuntime=after.legacy;runtimeApi=after.apiVersion;
            }
        }
        if(option=="--prepare"){
#ifndef __ANDROID__
            launcherArt(true,nullptr);
            launcherArt(false,nullptr);
#endif
            return 0;
        }
#endif
        setup();
        if(smoke&&!ready()){
            std::vector<char> reply(65536);
            require(dispatch("import","local",0,nullptr,nullptr,reply.data())==0,"Import dispatch");
            if(importing.valid())importing.get();
            require(ready(),"Import failed");
        }
        if(option=="--verify"){


            testMenuStrings();testPortuguese();testPageArchive();testMusic();testRun(false);testRun(true);
            shutdownPendingSaves();
            musicExportShutdown();
            return 0;
        }
        int result=launch(dispatch,direct?2:int(smoke));
        if(importing.valid())importing.get();
        shutdownPendingSaves();
        musicExportShutdown();
        return result;
    }catch(const std::exception& e){
        std::cerr<<"[ERROR:"<<typeid(e).name()<<"] "<<e.what()<<"\n";std::cerr.flush();
        if(!smoke&&!(argc>1&&S(argv[1])=="--prepare"))SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR,"London Recompiled",e.what(),nullptr);
        return 1;
    }
}

