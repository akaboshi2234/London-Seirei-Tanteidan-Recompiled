#define NOMINMAX
#ifdef _WIN32
#include <windows.h>
#include <commdlg.h>
#include <winhttp.h>
#else
#include <SDL3/SDL.h>
#include <chrono>
#include <ctime>
#include <mutex>
#include <signal.h>
#include <unistd.h>
#include <sys/wait.h>
#include <fcntl.h>
#include <cerrno>
#endif
#include <memory>
#include <cstdlib>
#include <cstdio>
#include <utility>
#include <SDL3/SDL_error.h>
#include <SDL3/SDL_loadso.h>
#include "prepare.cpp"
#include "install.h"
#include "src/music/music.hpp"
#include "src/runtime/module_api.hpp"
// Native CHD reading (vendored libchdr, BSD-3 — see vendor/chdr): the setup
// decodes the player's .chd in-process. No chdman and no sibling .bin: a
// folder with only the .chd works.
#include "chdr/include/libchdr/chd.h"
#include "chdr/include/libchdr/cdrom.h"

static const S binSha="c0924299959a03393bab8d0aa986456135a098d9b3a402ba8a9347cdcc1eab5f";
static const size_t binSize=273721056;

static InstallProgress* activeProgress=nullptr;
static int hookPhase=0;
static float hookBase=0.0f,hookSpan=0.0f;

// Sub-stage updates come from prepare.cpp/translate()/generate(). They only
// feed the UI progress sink; stdout keeps the original coarse "progress" lines.
static void reportStage(float fraction,const char* code){
    if(!activeProgress)return;
    if(fraction<0.0f)fraction=0.0f;
    if(fraction>1.0f)fraction=1.0f;
    activeProgress->state(hookBase+hookSpan*fraction,hookPhase,code);
}

static int phaseFor(const char* message){
    if(strstr(message,"Checking Japanese disc"))return 1;
    if(strstr(message,"Downloading English patch"))return 2;
    if(strstr(message,"English patch"))return 2;
    if(strstr(message,"Preparing Japanese game"))return 3;
    if(strstr(message,"Applying English translation"))return 4;
    if(strstr(message,"Compiling Japanese and English modules"))return 5;
    if(strstr(message,"Ready"))return 7;
    return 0;
}

static void progress(const char* message){
    cout<<"progress "<<message<<endl;
    if(!activeProgress)return;
    char* end=nullptr;
    float value=strtof(message,&end);
    int phase=phaseFor(message);
    const char* detail="";
    if(strstr(message,"Downloading English patch"))detail="download";
    else if(strstr(message,"Checking English patch"))detail="check";
    activeProgress->state(value,phase,detail);
}
static void newPhase(int phase,float base,float span){
    hookPhase=phase;hookBase=base;hookSpan=span;
}

#ifdef _WIN32
static Bytes englishPatch(){
    using Http=unique_ptr<void,decltype(&WinHttpCloseHandle)>;
    const char* error="Cannot download Cabal 1.2.2. Check your connection or place english.xdelta beside LondonRecompiled.exe.";
    Http session(WinHttpOpen(L"LondonRecompiled/0.2",WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
        nullptr,nullptr,0),WinHttpCloseHandle);
    check(bool(session),error);
    Http conn(WinHttpConnect(session.get(),L"github.com",443,0),WinHttpCloseHandle);
    check(bool(conn),error);
    Http req(WinHttpOpenRequest(conn.get(),L"GET",
        L"/bigbanana23/london-seirei-tanteidan/releases/download/1.2.2/London.Seirei.Tanteidan.T-EN.xdelta",
        nullptr,nullptr,nullptr,WINHTTP_FLAG_SECURE),WinHttpCloseHandle);
    check(req&&WinHttpSendRequest(req.get(),nullptr,0,nullptr,0,0,0)&&WinHttpReceiveResponse(req.get(),nullptr),error);
    DWORD status=0,len=sizeof(status);
    check(WinHttpQueryHeaders(req.get(),WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,
        nullptr,&status,&len,nullptr)&&status==200,error);
    Bytes patch(39704525);
    DWORD total=0,n=0;
    do{
        check(WinHttpReadData(req.get(),patch.data()+total,DWORD(patch.size()-total),&n),error);
        total+=n;
    }while(n&&total<patch.size());
    check(total==39704524,error);
    patch.resize(total);
    return patch;
}
#else
static bool executable(const S& command){
    if(command.find('/')!=S::npos)
        return access(command.c_str(),X_OK)==0 && !fs::is_directory(fs::u8path(command));
    const char* path=getenv("PATH");
    if(!path)return false;
    S list=path;
    for(size_t start=0;;){
        auto end=list.find(':',start);
        if(end==S::npos)end=list.size();
        auto dir=list.substr(start,end-start);
        if(!dir.empty()){
            auto candidate=fs::path(dir)/command;
            if(access(candidate.c_str(),X_OK)==0 && !fs::is_directory(candidate))return true;
        }
        if(end==list.size())break;
        start=end+1;
    }
    return false;
}
// Starts a helper without a shell. Output is appended to logPath, which keeps
// paths with spaces and non-ASCII characters intact. The child only calls
// async-signal-safe functions: everything is built before fork() because the
// UI thread may hold the allocator lock.
static pid_t startProcess(const vector<S>& args,const fs::path& work,const fs::path& logPath,bool append){
    int log=open(pathUtf8(logPath).c_str(),O_WRONLY|O_CREAT|(append?O_APPEND:O_TRUNC),0644);
    check(log>=0,"Cannot open process log: "+pathUtf8(logPath));
    vector<char*> argv;
    for(const auto& arg:args)argv.push_back(const_cast<char*>(arg.c_str()));
    argv.push_back(nullptr);
    S workDir=pathUtf8(work);
    pid_t pid=fork();
    if(pid<0){close(log);check(false,"Cannot start process");}
    if(pid==0){
        dup2(log,STDOUT_FILENO);
        dup2(log,STDERR_FILENO);
        close(log);
        if(chdir(workDir.c_str())!=0)_exit(126);
        execvp(argv[0],argv.data());
        _exit(127);
    }
    close(log);
    return pid;
}
static int waitProcess(pid_t pid){
    int status=0;
    while(waitpid(pid,&status,0)<0){
        if(errno==EINTR)continue;
        check(false,"Cannot wait for process");
    }
    return WIFEXITED(status)?WEXITSTATUS(status):128;
}
static int runProcess(const vector<S>& args,const fs::path& work,const fs::path& logPath,bool append){
    return waitProcess(startProcess(args,work,logPath,append));
}
static Bytes englishPatch(const fs::path& data){
    const char* error="Cannot download Cabal 1.2.2. Check your connection or place english.xdelta beside LondonRecompiled.";
    const S url="https://github.com/bigbanana23/london-seirei-tanteidan/releases/download/1.2.2/London.Seirei.Tanteidan.T-EN.xdelta";
    fs::create_directories(data);
    auto tmp=data/"english-download.partial";
    auto log=data/"download.log";
    auto attempt=[&](const S& tool,const vector<S>& options){
        if(!executable(tool))return false;
        std::error_code ec;fs::remove(tmp,ec);
        vector<S> args{tool};
        args.insert(args.end(),options.begin(),options.end());
        args.push_back(url);
        if(runProcess(args,data,log,false)!=0)return false;
        return fs::is_regular_file(tmp)&&fs::file_size(tmp)>0;
    };
    bool ok=attempt("curl",{"-fL","--retry","2","--connect-timeout","20","-o",pathUtf8(tmp)})
         || attempt("wget",{"-q","-O",pathUtf8(tmp)});
    check(ok,error);
    check(fs::file_size(tmp)==39704524,error);
    Bytes patch(39704524);
    {
        ifstream in(tmp,ios::binary);
        check(bool(in.read((char*)patch.data(),patch.size())),error);
    }
    std::error_code ec;fs::remove(tmp,ec);fs::remove(log,ec);
    return patch;
}
static fs::path chooseGameDialog(){
    if(!SDL_Init(SDL_INIT_VIDEO))
        throw runtime_error(S("Cannot open file dialog: ")+SDL_GetError()+". Run with --game path/to/game.bin.");
    struct DialogState {
        std::mutex lock;
        S path;
        bool done=false,failed=false;
    } state;
    auto callback=[](void* userdata,const char* const* files,int){
        auto* s=(DialogState*)userdata;
        std::lock_guard guard(s->lock);
        if(!files)s->failed=true;
        else if(files[0])s->path=files[0];
        s->done=true;
    };
    static const SDL_DialogFileFilter filter{"PlayStation BIN / CHD","bin;chd;BIN;CHD"};
    SDL_ShowOpenFileDialog(callback,&state,nullptr,&filter,1,nullptr,false);
    const auto started=chrono::steady_clock::now();
    for(;;){
        SDL_PumpEvents();
        SDL_Event event;
        while(SDL_PollEvent(&event)){}
        bool done=false,failed=false;
        S path;
        {
            std::lock_guard guard(state.lock);
            done=state.done;failed=state.failed;path=state.path;
        }
        if(done){
            SDL_Quit();
            if(failed)throw runtime_error(S("File dialog error: ")+SDL_GetError());
            if(path.empty())return {};
            return fs::u8path(path);
        }
        if(chrono::steady_clock::now()-started>chrono::seconds(300)){
            SDL_Quit();
            throw runtime_error("File dialog timed out. Run with --game path/to/game.bin.");
        }
        SDL_Delay(10);
    }
}
#endif

static S moduleName(bool en){
#ifdef _WIN32
    return en?"program_en.dll":"program.dll";
#else
    return en?"libprogram_en.so":"libprogram.so";
#endif
}

struct NativeCompile {
#ifdef _WIN32
    HANDLE process=nullptr;
#else
    pid_t pid=-1;
#endif
    fs::path work, output;
};

#ifdef _WIN32
static NativeCompile startCompileEdition(const fs::path& base,const fs::path& work,bool en){
    NativeCompile job;
    job.work=work;
    job.output=work/(en?"program_en.dll":"program.dll");
    auto zig=base/"tools/zig/zig.exe";
    auto src=base/"src/runtime/cpu/program.cpp";
    auto inc=work/"generated";
    if(en)inc/="english";
    auto quote=[](const fs::path& p){return L"\""+p.wstring()+L"\"";};
    auto args=quote(zig)+L" c++ -target x86_64-windows-gnu -std=c++20 -O1 -g0 -shared -Wno-tautological-compare -I"
        +quote(inc)+L" "+quote(src)+L" -o "+quote(job.output);
    if(activeProgress)activeProgress->setLog(pathUtf8(work/"compile.log"));
    STARTUPINFOW si{sizeof(si)};
    PROCESS_INFORMATION pi{};
    SECURITY_ATTRIBUTES inherit{sizeof(inherit),nullptr,TRUE};
    HANDLE log=CreateFileW((work/"compile.log").c_str(),FILE_APPEND_DATA,FILE_SHARE_READ|FILE_SHARE_WRITE,
        &inherit,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
    check(log!=INVALID_HANDLE_VALUE,"Cannot open compiler log");
    si.dwFlags=STARTF_USESTDHANDLES;
    si.hStdOutput=si.hStdError=log;
    bool started=CreateProcessW(zig.c_str(),args.data(),nullptr,nullptr,TRUE,CREATE_NO_WINDOW,
        nullptr,work.c_str(),&si,&pi);
    CloseHandle(log);
    check(started,"Cannot run bundled Zig. Extract the entire Windows ZIP.");
    CloseHandle(pi.hThread);
    job.process=pi.hProcess;
    return job;
}
static int waitCompileEdition(NativeCompile& job){
    DWORD code=1;
    if(job.process){
        if(WaitForSingleObject(job.process,INFINITE)==WAIT_OBJECT_0)GetExitCodeProcess(job.process,&code);
        CloseHandle(job.process);
        job.process=nullptr;
    }
    return int(code);
}
static void cancelCompileEdition(NativeCompile& job){
    if(job.process){
        TerminateProcess(job.process,1);
        WaitForSingleObject(job.process,5000);
        CloseHandle(job.process);
        job.process=nullptr;
    }
}
#else
static NativeCompile startCompileEdition(const fs::path& base,const fs::path& work,bool en){
    NativeCompile job;
    job.work=work;
    job.output=work/(en?"libprogram_en.so":"libprogram.so");
    auto src=base/"src/runtime/cpu/program.cpp";
    auto inc=work/"generated";
    if(en)inc/="english";
    check(fs::is_regular_file(src),"Missing runtime source: "+pathUtf8(src)+". Extract the entire Linux archive.");
    vector<S> args;
    auto zig=base/"tools/zig/zig";
    if(fs::is_regular_file(zig) && executable(pathUtf8(zig))){
        // Zig 0.13's ELF shared libraries register static destructors with a
        // zero __dso_handle, so dlclose() leaves dangling atexit entries;
        // nodelete keeps the module mapped and makes runtime checks safe.
        args={pathUtf8(zig),"c++","-std=c++20","-O1","-g0","-shared","-fPIC",
            "-Wno-tautological-compare","-fvisibility=hidden","-Wl,-z,nodelete","-I"+pathUtf8(inc),
            pathUtf8(src),"-o",pathUtf8(job.output)};
    }else{
        S compiler;
        if(const char* chosen=getenv("CXX");chosen&&*chosen&&executable(chosen))compiler=chosen;
        // clang++ compiles the generated module about three times faster than
        // g++; the output matched g++ in the deterministic frame benchmark.
        for(const char* name:{"clang++","g++","c++"})
            if(compiler.empty()&&executable(name))compiler=name;
        check(!compiler.empty(),"No C++ compiler found. Install g++ or clang++, or bundle Zig at tools/zig/zig.");
        bool clang=pathUtf8(fs::u8path(compiler).filename()).find("clang")!=S::npos;
        args={compiler,"-std=c++20",clang?"-O3":"-O1","-shared","-fPIC",
            "-Wno-tautological-compare","-fvisibility=hidden","-I"+pathUtf8(inc),
            pathUtf8(src),"-o",pathUtf8(job.output)};
    }
    if(activeProgress)activeProgress->setLog(pathUtf8(work/"compile.log"));
    job.pid=startProcess(args,work,work/"compile.log",true);
    return job;
}
static int waitCompileEdition(NativeCompile& job){
    if(job.pid<=0)return 1;
    pid_t pid=job.pid;
    job.pid=-1;
    return waitProcess(pid);
}
static void cancelCompileEdition(NativeCompile& job){
    if(job.pid<=0)return;
    kill(job.pid,SIGTERM);
    int status=0;
    while(waitpid(job.pid,&status,0)<0&&errno==EINTR){}
    job.pid=-1;
}
#endif

static bool complete(const fs::path& dir){
    if(!fs::is_regular_file(dir/"complete"))return false;
    vector<S> required{
        "original.iso","generated/english/disc.iso",moduleName(false),moduleName(true),
        "generated/disc.json","generated/english/disc.json",
        "generated/c70ea26073b099d11469ef49ce88538d687e97ddaf8f8abd11627acd3fc1812d.exe",
        "generated/english/f7825e61bccd8218f838ef6f15a15d95386bb04a50dc1468fc2c692b2b7b72a4.exe"};
    for(const auto& name:required)
        if(!fs::is_regular_file(dir/name)||!fs::file_size(dir/name))return false;
    return true;
}

static RuntimeCheck inspectRuntimeDir(const fs::path& dir){
    RuntimeCheck result;
    if(!fs::exists(dir))return result;
    if(!complete(dir)){
        result.state=RuntimeState::Incomplete;
        result.reason="runtime directory is incomplete";
        return result;
    }
    bool legacy=false;
    unsigned api=0;
    for(bool en:{false,true}){
        fs::path lib=dir/moduleName(en);
        auto handle=SDL_LoadObject(pathUtf8(lib).c_str());
        if(!handle){
            result.state=RuntimeState::Incompatible;
            result.reason="cannot load "+pathUtf8(lib)+": "+SDL_GetError();
            return result;
        }
        auto unload=[&](){SDL_UnloadObject(handle);};
        auto version=(unsigned(*)())SDL_LoadFunction(handle,"module_api_version");
        auto size=(U(*)())SDL_LoadFunction(handle,"machine_size");
        auto execute=SDL_LoadFunction(handle,"execute");
        auto rgb=SDL_LoadFunction(handle,"rgb");
        auto audio=SDL_LoadFunction(handle,"audio_frame");
        if(!size||!execute||!rgb||!audio){
            unload();
            result.state=RuntimeState::Incompatible;
            result.reason=pathUtf8(lib.filename())+" is missing required runtime exports";
            return result;
        }
        if(size()!=LONDON_MODULE_LAYOUT_SIZE){
            unsigned found=size();
            unload();
            result.state=RuntimeState::Incompatible;
            result.reason=pathUtf8(lib.filename())+" uses an incompatible machine layout ("+
                to_string(found)+" instead of "+to_string(LONDON_MODULE_LAYOUT_SIZE)+")";
            return result;
        }
        if(version){
            unsigned found=version();
            if(found<1||found>LONDON_MODULE_API_VERSION){
                unload();
                result.state=RuntimeState::Incompatible;
                result.reason=pathUtf8(lib.filename())+" uses module API "+to_string(found)+
                    " but this launcher supports up to "+to_string(LONDON_MODULE_API_VERSION);
                return result;
            }
            if(found>api)api=found;
        }else{
            legacy=true;
            if(api<1)api=1;
        }
        unload();
    }
    result.apiVersion=api;
    result.legacy=legacy;
    result.state=legacy?RuntimeState::Legacy:RuntimeState::Compatible;
    return result;
}

RuntimeCheck checkRuntime(const fs::path& data){
    return inspectRuntimeDir(data/"runtime-v3");
}

string runtimeStateName(RuntimeState state){
    switch(state){
    case RuntimeState::Missing:return "missing";
    case RuntimeState::Incomplete:return "incomplete";
    case RuntimeState::Compatible:return "compatible";
    case RuntimeState::Legacy:return "legacy";
    case RuntimeState::Incompatible:return "incompatible";
    }
    return "unknown";
}

string runtimeCheckJson(const RuntimeCheck& check){
    J doc={{"state",runtimeStateName(check.state)},
           {"usable",check.state==RuntimeState::Compatible||check.state==RuntimeState::Legacy},
           {"legacy",check.legacy},
           {"apiVersion",check.apiVersion},
           {"supportedApi",unsigned(LONDON_MODULE_API_VERSION)},
           {"reason",check.reason}};
    return doc.dump();
}

bool removeRuntime(const fs::path& data,string* error){
    error_code ec;
    fs::remove_all(data/"runtime-v3",ec);
    if(ec){
        if(error)*error=ec.message();
        return false;
    }
    return true;
}

InstallRequest parseInstallArgs(int argc,char** argv,const fs::path& base){
    InstallRequest request;
#ifdef _WIN32
    auto env=_wgetenv(L"RECOMPLAUNCHER_DATA");
    request.data=env&&*env?fs::absolute(env):base/"recompdata";
#else
    if(auto env=getenv("RECOMPLAUNCHER_DATA");env&&*env)
        request.data=fs::absolute(fs::u8path(env));
    else
        request.data=base/"recompdata";
#endif
    request.patch=base/"english.xdelta";
    for(int i=1;i<argc;i++){
        S arg=argv[i];
        if(arg=="--prepare")request.headless=true;
        else if(arg=="--play")request.direct=true;
        else if(arg=="--runtime-check")request.runtimeCheck=true;
        else if(arg=="--migrate-runtime")request.migrateRuntime=true;
        else if(arg=="--game"||arg=="--patch"||arg=="--data"){
            if(arg=="--patch")request.explicitPatch=true;
            check(++i<argc,"Missing path argument");
            (arg=="--game"?request.game:arg=="--patch"?request.patch:request.data)=fs::absolute(fs::u8path(argv[i]));
        }else if(!arg.starts_with("--"))request.game=fs::absolute(fs::u8path(arg));
    }
    return request;
}

bool runtimeReady(const fs::path& data){
    return complete(data/"runtime-v3");
}

// Runs on the UI thread before the preparation window starts. On Linux the
// file dialog briefly initialises SDL video itself; on Windows it uses the
// native dialog. Returns an empty path when the user cancels.
fs::path chooseGameFile(){
#ifdef _WIN32
    wchar_t path[32768]={};
    OPENFILENAMEW dialog{sizeof(dialog)};
    dialog.lpstrFile=path;dialog.nMaxFile=32768;
    dialog.lpstrTitle=L"Select your original Japanese London Seirei Tanteidan BIN or CHD (SLPS-01787)";
    dialog.lpstrFilter=L"PlayStation BIN / CHD\0*.bin;*.chd\0";
    dialog.Flags=OFN_FILEMUSTEXIST|OFN_NOCHANGEDIR;
    if(!GetOpenFileNameW(&dialog))return {};
    return fs::path(path);
#else
    return chooseGameDialog();
#endif
}

static S setupId(){
#ifdef _WIN32
    return to_string(GetCurrentProcessId())+"-"+to_string(GetTickCount64());
#else
    auto now=chrono::steady_clock::now().time_since_epoch();
    return to_string((long long)getpid())+"-"+to_string(chrono::duration_cast<chrono::milliseconds>(now).count());
#endif
}

static Bytes readJapaneseBin(const fs::path& game){
    try{return readInput(game,binSize,binSha);}
    catch(const exception&){
        cout<<"wrong-input game Select the unmodified Japanese SLPS-01787 BIN or CHD, not a CUE or patched image."<<endl;
        throw runtime_error("Invalid Japanese BIN (SLPS-01787).");
    }
}

// One stored frame of a CHD v5 CD image: a full raw sector plus the 96-byte
// subcode area chdman reserves. The BIN is the 2352-byte sector part.
static const uint32_t kChdSubSize=2352+96;

struct ChdTrack{uint32_t frames;uint32_t datasize;bool audio;};

static uint32_t chdSectorSize(const char* type){
    // Only raw sector tracks can reproduce the original BIN byte for byte;
    // chdman converts "MODE1/2352"/"MODE2/2352" cues to the _RAW forms.
    if(!strcmp(type,"MODE1_RAW")||!strcmp(type,"MODE2_RAW")||
        !strcmp(type,"MODE1/2352")||!strcmp(type,"MODE2/2352"))return 2352;
    if(!strcmp(type,"AUDIO"))return 2352;
    return 0;
}

// Decodes the player's .chd into the Japanese BIN in memory using the
// vendored libchdr. Sector layout: 8 frames per hunk, each 2352 bytes of raw
// sector + 96 bytes of subcode that is not part of the BIN. chdman pads every
// track to a 4-frame boundary; those padding frames are stored but are not
// BIN data, so only the first frames of each track are written out. Audio
// frames were byte-swapped to little-endian by chdman at conversion and are
// swapped back here.
static Bytes readChd(const fs::path& game){
#ifdef _WIN32
    FILE* file=_wfopen(game.c_str(),L"rb");
#else
    FILE* file=fopen(pathUtf8(game).c_str(),"rb");
#endif
    if(!file){
        cout<<"wrong-input game Cannot open the CHD file."<<endl;
        throw runtime_error("Falha ao extrair CHD: não foi possível abrir o arquivo.");
    }
    struct FileCloser{FILE* f;~FileCloser(){fclose(f);}} fileCloser{file};
    chd_file* chd=nullptr;
    chd_error err=chd_open_file(file,CHD_OPEN_READ,nullptr,&chd);
    if(err!=CHDERR_NONE){
        cout<<"wrong-input game The CHD file is invalid or not a supported CHD image."<<endl;
        throw runtime_error("Falha ao extrair CHD: arquivo CHD inválido ou corrompido.");
    }
    struct ChdCloser{chd_file* f;~ChdCloser(){chd_close(f);}} chdCloser{chd};
    const chd_header& header=*chd_get_header(chd);
    if(header.version!=5||header.hunkbytes==0||header.hunkbytes%kChdSubSize!=0){
        cout<<"wrong-input game This is not a CD-ROM CHD image (or a CHD version this setup cannot read)."<<endl;
        throw runtime_error("Falha ao extrair CHD: o arquivo não é uma imagem de CD suportada.");
    }
    vector<ChdTrack> tracks;
    for(uint32_t i=0;i<99;i++){
        char meta[512]={};
        uint32_t len=0,tag=0;uint8_t flags=0;
        err=chd_get_metadata(chd,CDROM_TRACK_METADATA2_TAG,i,meta,sizeof(meta),&len,&tag,&flags);
        uint32_t tracknum=0,frames=0,pregap=0,postgap=0;
        char type[32]={},subtype[32]={},pgtype[32]={},pgsub[32]={};
        if(err==CHDERR_NONE){
            if(sscanf(meta,CDROM_TRACK_METADATA2_FORMAT,&tracknum,type,subtype,&frames,&pregap,pgtype,pgsub,&postgap)!=8)break;
        }else{
            err=chd_get_metadata(chd,CDROM_TRACK_METADATA_TAG,i,meta,sizeof(meta),&len,&tag,&flags);
            if(err!=CHDERR_NONE)break;
            if(sscanf(meta,CDROM_TRACK_METADATA_FORMAT,&tracknum,type,subtype,&frames)!=4)break;
        }
        uint32_t datasize=chdSectorSize(type);
        if(datasize==0||frames==0){
            cout<<"wrong-input game This CHD uses a track type this setup cannot rebuild (only raw 2352-byte sectors)."<<endl;
            throw runtime_error("Falha ao extrair CHD: tipo de faixa não suportado ("+S(type)+").");
        }
        tracks.push_back({frames,datasize,strcmp(type,"AUDIO")==0});
    }
    if(tracks.empty()){
        cout<<"wrong-input game This CHD has no CD track information."<<endl;
        throw runtime_error("Falha ao extrair CHD: o arquivo não contém faixas de CD.");
    }
    const uint32_t framesPerHunk=header.hunkbytes/kChdSubSize;
    Bytes bin(binSize);
    vector<unsigned char> hunk(header.hunkbytes);
    size_t written=0,track=0;
    uint32_t frameInTrack=0;
    unsigned lastReport=0;
    for(uint32_t hunknum=0;hunknum<header.hunkcount&&written<binSize;hunknum++){
        err=chd_read(chd,hunknum,hunk.data());
        if(err!=CHDERR_NONE){
            cout<<"wrong-input game CHD decode failed (corrupt image or unsupported compression)."<<endl;
            throw runtime_error("Falha ao extrair CHD: falha ao decodificar os dados comprimidos.");
        }
        for(uint32_t f=0;f<framesPerHunk&&written<binSize;f++){
            while(track<tracks.size()&&frameInTrack>=tracks[track].frames){
                // Skip chdman's padding frames (each track is padded to a
                // 4-frame boundary; they carry no BIN data).
                uint32_t extra=(tracks[track].frames+3)/4*4-tracks[track].frames;
                frameInTrack+=extra;
                track++;frameInTrack=0;
            }
            if(track>=tracks.size())break;
            const auto& t=tracks[track];
            if(frameInTrack<t.frames){
                const unsigned char* src=hunk.data()+(size_t)f*kChdSubSize;
                memcpy(bin.data()+written,src,t.datasize);
                if(t.audio)for(uint32_t s=0;s+1<t.datasize;s+=2)swap(bin[written+s],bin[written+s+1]);
                written+=t.datasize;
            }
            frameInTrack++;
        }
        unsigned pct=unsigned(uint64_t(written)*100/binSize);
        if(pct>=lastReport+10){
            lastReport=pct;
            progress(("0.03 Checking Japanese disc (CHD "+to_string(pct)+"%)").c_str());
        }
    }
    if(written<binSize){
        cout<<"wrong-input game The CHD does not contain the expected SLPS-01787 disc."<<endl;
        throw runtime_error("Falha ao extrair CHD: o arquivo não contém o disco japonês esperado.");
    }
    if(picosha2::hash256_hex_string(bin)!=binSha){
        cout<<"wrong-input game The CHD decoded fine but it is not the Japanese SLPS-01787 disc (different game or dump)."<<endl;
        throw runtime_error("Falha ao extrair CHD: o disco no arquivo não é o SLPS-01787 esperado.");
    }
    return bin;
}

fs::path runInstall(InstallRequest& request,const fs::path& base,InstallProgress* progressSink){
    struct Scope {
        ~Scope(){
            activeProgress=nullptr;
            stageHook=nullptr;
            hookPhase=0;hookBase=hookSpan=0.0f;
        }
    } scope;
    activeProgress=progressSink;
    stageHook=progressSink?reportStage:nullptr;

    auto& data=request.data;
    fs::path game=request.game,patch=request.patch;
    bool explicitPatch=request.explicitPatch;
    auto dir=data/"runtime-v3";
    auto usable=[&](){
        if(!complete(dir))return false;
        auto check=checkRuntime(data);
        return check.state==RuntimeState::Compatible||check.state==RuntimeState::Legacy;
    };
    if(game.empty()){
        if(usable())return dir;
        auto rc=checkRuntime(data);
        if(rc.state==RuntimeState::Incompatible||rc.state==RuntimeState::Incomplete)
            check(false,"Incompatible or incomplete game runtime ("+rc.reason+
                "). Rebuild it with --prepare --game your-disc; profile and saves are preserved.");
        check(false,"Run setup with your Japanese BIN or CHD first.");
    }
    progress("0.02 Checking Japanese disc");
    auto ext=pathUtf8(game.extension());
    for(auto& c:ext)if(c>='A'&&c<='Z')c+='a'-'A';
    bool chd=ext==".chd";
    if(chd&&usable()){progress("1 Ready");return dir;}
    auto bin=chd?readChd(game):readJapaneseBin(game);
    if(usable()){progress("1 Ready");return dir;}
    {
        auto rc=checkRuntime(data);
        if(rc.state==RuntimeState::Incompatible||rc.state==RuntimeState::Incomplete){
            cout<<"Runtime migration: replacing "<<runtimeStateName(rc.state)
                <<" runtime-v3 (profile and saves kept)";
            if(!rc.reason.empty())cout<<": "<<rc.reason;
            cout<<endl;
            S removeError;
            if(!removeRuntime(data,&removeError))
                throw runtime_error("Cannot remove old runtime: "+removeError);
        }
    }
    const S sha="331a2f5686ad5cfce10dd5c5f2ad4ab718b9a0d3d9719a9e13e4e8af8f617b4d";
    const bool localPatch=explicitPatch||fs::exists(patch);
    if(localPatch)progress("0.10 Checking English patch (Cabal Translations)");
    else progress("0.06 Downloading English patch (Cabal 1.2.2)");
#ifdef _WIN32
    auto bytes=localPatch?readInput(patch,39704524,sha):englishPatch();
#else
    auto bytes=localPatch?readInput(patch,39704524,sha):englishPatch(data);
#endif
    if(!localPatch)progress("0.12 Checking English patch (Cabal Translations)");
    // readInput() already verified the local file's SHA-256.
    if(!localPatch)check(picosha2::hash256_hex_string(bytes)==sha,"Invalid Cabal 1.2.2 patch.");
    auto id=setupId();
    auto work=data/("setup-"+id);
    fs::create_directories(data);
    check(fs::create_directory(work),"Cannot create setup directory");
    progress("0.18 Preparing Japanese game");
    newPhase(3,0.18f,0.10f);
    prepare(bin,work,false);
    progress("0.28 Applying English translation locally");
    newPhase(4,0.28f,0.03f);
    auto english=translate(bin,bytes);
    newPhase(4,0.31f,0.09f);
    prepare(english,work,true);
    bin=Bytes();bytes=Bytes();english=Bytes();
#ifdef _WIN32
    SetEnvironmentVariableW(L"ZIG_GLOBAL_CACHE_DIR",(data/"zig-global").c_str());
    SetEnvironmentVariableW(L"ZIG_LOCAL_CACHE_DIR",(data/"zig-local").c_str());
#else
    setenv("ZIG_GLOBAL_CACHE_DIR",pathUtf8(data/"zig-global").c_str(),1);
    setenv("ZIG_LOCAL_CACHE_DIR",pathUtf8(data/"zig-local").c_str(),1);
#endif
    progress("0.40 Compiling Japanese and English modules (this can take several minutes)");
    NativeCompile japanese, englishModule;
    try{
        japanese=startCompileEdition(base,work,false);
        englishModule=startCompileEdition(base,work,true);
    }catch(...){
        cancelCompileEdition(japanese);
        cancelCompileEdition(englishModule);
        throw;
    }
    int japaneseCode=waitCompileEdition(japanese);
    int englishCode=waitCompileEdition(englishModule);
#ifdef _WIN32
    check(japaneseCode==0&&englishCode==0&&fs::is_regular_file(japanese.output)&&fs::is_regular_file(englishModule.output),
        "Native build failed. See "+pathUtf8(work/"compile.log")+". Check free space and extract to a short writable path.");
#else
    check(japaneseCode==0&&englishCode==0&&fs::is_regular_file(japanese.output)&&fs::is_regular_file(englishModule.output),
        "Native build failed. See "+pathUtf8(work/"compile.log")+". Check free space and the compiler installation.");
#endif
    save(work/"complete","1",1);
    check(complete(work),"Incomplete build");
    if(complete(dir))return dir;
    if(fs::exists(dir))fs::rename(dir,data/("incomplete-"+id));
    fs::rename(work,dir);
    // Optional music library: extracted from the player's own disc into the
    // data directory, never into the package and never required to play. Any
    // failure is recorded beside the library and preparation still succeeds.
    progress("0.97 Extracting music from the original disc");
    newPhase(8,0.96f,0.04f);
    try{
        S musicError;
        if(!lmusic::buildLibrary(dir/"original.iso",dir/"generated"/"disc.json",data/"music-v1",
                [](float fraction,const char*){reportStage(fraction,"");},musicError)){
            save(data/"music-error.txt",musicError.data(),musicError.size());
            cout<<"music library skipped: "<<musicError<<endl;
        }else{
            fs::remove(data/"music-error.txt");
        }
    }catch(const exception& e){
        cout<<"music library skipped: "<<e.what()<<endl;
    }
    progress("1 Ready");
    return dir;
}
