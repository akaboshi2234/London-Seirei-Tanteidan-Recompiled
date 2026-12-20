#define NOMINMAX
#include <windows.h>
#include <commdlg.h>
#include <winhttp.h>
#include <memory>
#include "prepare.cpp"

static void progress(const char* message){cout<<"progress "<<message<<endl;}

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

static void compileEdition(const fs::path& base,const fs::path& work,bool en){
    auto zig=base/"tools/zig/zig.exe";
    auto src=base/"src/runtime/cpu/program.cpp";
    auto inc=work/"generated";
    if(en)inc/="english";
    auto output=work/(en?"program_en.dll":"program.dll");
    auto quote=[](const fs::path& p){return L"\""+p.wstring()+L"\"";};
    auto args=quote(zig)+L" c++ -target x86_64-windows-gnu -std=c++20 -O1 -shared -Wno-tautological-compare -I"
        +quote(inc)+L" "+quote(src)+L" -o "+quote(output);
    STARTUPINFOW si{sizeof(si)};
    PROCESS_INFORMATION pi{};
    SECURITY_ATTRIBUTES inherit{sizeof(inherit),nullptr,TRUE};
    HANDLE log=CreateFileW((work/"compile.log").c_str(),FILE_APPEND_DATA,FILE_SHARE_READ,
        &inherit,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
    check(log!=INVALID_HANDLE_VALUE,"Cannot open compiler log");
    si.dwFlags=STARTF_USESTDHANDLES;
    si.hStdOutput=si.hStdError=log;
    bool started=CreateProcessW(zig.c_str(),args.data(),nullptr,nullptr,TRUE,CREATE_NO_WINDOW,
        nullptr,work.c_str(),&si,&pi);
    CloseHandle(log);
    check(started,"Cannot run bundled Zig. Extract the entire Windows ZIP.");
    CloseHandle(pi.hThread);
    DWORD code=1;
    if(WaitForSingleObject(pi.hProcess,INFINITE)==WAIT_OBJECT_0)GetExitCodeProcess(pi.hProcess,&code);
    CloseHandle(pi.hProcess);
    check(code==0&&fs::is_regular_file(output),"Native build failed. See compile.log in the setup folder. Check free space and extract to a short writable path.");
}

static bool complete(const fs::path& dir){
    if(!fs::is_regular_file(dir/"complete"))return false;
    for(auto name:{"original.iso","generated/english/disc.iso","program.dll","program_en.dll",
        "generated/disc.json","generated/english/disc.json",
        "generated/c70ea26073b099d11469ef49ce88538d687e97ddaf8f8abd11627acd3fc1812d.exe",
        "generated/english/f7825e61bccd8218f838ef6f15a15d95386bb04a50dc1468fc2c692b2b7b72a4.exe"})
        if(!fs::is_regular_file(dir/name)||!fs::file_size(dir/name))return false;
    return true;
}

fs::path installGame(int argc,char** argv,const fs::path& base,fs::path& data,bool& direct){
    auto env=_wgetenv(L"RECOMPLAUNCHER_DATA");
    data=env&&*env?fs::absolute(env):base/"recompdata";
    fs::path game,patch=base/"english.xdelta";
    bool headless=false,explicitPatch=false;
    for(int i=1;i<argc;i++){
        S arg=argv[i];
        if(arg=="--prepare")headless=true;
        else if(arg=="--play")direct=true;
        else if(arg=="--game"||arg=="--patch"||arg=="--data"){
            if(arg=="--patch")explicitPatch=true;
            check(++i<argc,"Missing path argument");
            (arg=="--game"?game:arg=="--patch"?patch:data)=fs::absolute(fs::u8path(argv[i]));
        }else if(!arg.starts_with("--"))game=fs::absolute(fs::u8path(arg));
    }
    auto dir=data/"runtime-v3";
    if(game.empty()&&!headless){
        if(complete(dir))return dir;
        check(!direct&&S(argc>1?argv[1]:"").find("--")!=0,"Run setup with your Japanese BIN first.");
        wchar_t path[32768]={};
        OPENFILENAMEW dialog{sizeof(dialog)};
        dialog.lpstrFile=path;dialog.nMaxFile=32768;
        dialog.lpstrTitle=L"Select your original Japanese London Seirei Tanteidan BIN (SLPS-01787)";
        dialog.lpstrFilter=L"PlayStation BIN\0*.bin\0";
        dialog.Flags=OFN_FILEMUSTEXIST|OFN_NOCHANGEDIR;
        if(!GetOpenFileNameW(&dialog))return {};
        game=path;
    }
    progress("0.02 Checking Japanese disc");
    Bytes bin;
    try{bin=readInput(game,273721056,"c0924299959a03393bab8d0aa986456135a098d9b3a402ba8a9347cdcc1eab5f");}
    catch(const exception&){
        cout<<"wrong-input game Select the unmodified Japanese SLPS-01787 BIN, not a CUE or patched image."<<endl;
        throw runtime_error("Invalid Japanese BIN (SLPS-01787).");
    }
    if(complete(dir)){progress("1 Ready");return dir;}
    progress("0.10 Checking English patch (Cabal Translations)");
    const S sha="331a2f5686ad5cfce10dd5c5f2ad4ab718b9a0d3d9719a9e13e4e8af8f617b4d";
    auto bytes=(explicitPatch||fs::exists(patch))?readInput(patch,39704524,sha):englishPatch();
    check(picosha2::hash256_hex_string(bytes)==sha,"Invalid Cabal 1.2.2 patch.");
    auto id=to_string(GetCurrentProcessId())+"-"+to_string(GetTickCount64());
    auto work=data/("setup-"+id);
    fs::create_directories(data);
    check(fs::create_directory(work),"Cannot create setup directory");
    progress("0.18 Preparing Japanese game");
    prepare(bin,work,false);
    progress("0.28 Applying English translation locally");
    prepare(translate(bin,bytes),work,true);
    bin=Bytes();bytes=Bytes();
    SetEnvironmentVariableW(L"ZIG_GLOBAL_CACHE_DIR",(data/"zig-global").c_str());
    SetEnvironmentVariableW(L"ZIG_LOCAL_CACHE_DIR",(data/"zig-local").c_str());
    progress("0.40 Compiling Japanese module (this can take several minutes)");
    compileEdition(base,work,false);
    progress("0.75 Compiling English module");
    compileEdition(base,work,true);
    save(work/"complete","1",1);
    check(complete(work),"Incomplete build");
    if(complete(dir))return dir;
    if(fs::exists(dir))fs::rename(dir,data/("incomplete-"+id));
    fs::rename(work,dir);
    progress("1 Ready");
    return dir;
}
