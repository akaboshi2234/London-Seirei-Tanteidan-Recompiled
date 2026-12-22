// Deterministic per-frame benchmark of pt-BR runtime patching inside menus.
// Drives the game through the same dispatch("playTick") path the launcher
// uses, from a private LONDON_TEST_ROOT profile (slot 1 save / chapter
// replay) and times a fixed key script that opens and browses each menu.
//
// Usage: bench_menus <en|pt> <scenario> [options]
//   scenarios: boot, equip, items, status, equip_ch1, items_ch1, status_ch1
//   options:   --breakdown        time tick/patch/view/caption separately
//              --out DIR           write PPM captures (checkpoint frames)
//              --every N           capture every N frames (with --out)
//              --plan FILE         use a custom plan instead of scenario
//   plan lines:  <keys-hex> <frames> <label>   (label "measure" starts the
//   measured window, "warmup" pauses it, an "op:..." line runs a host op)
#include <iomanip>
#define main london_main
#include "../../host.cpp"
#undef main
extern "C" int launch(Host,int){return 0;}

struct BenchStep{U keys;int frames;S tag;bool measure;};

static double msSince(std::chrono::steady_clock::time_point t){
    return std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-t).count();
}
static void writePpm(const S& path,const B* rgb){
    FILE* f=fopen(path.c_str(),"wb");
    if(!f)return;
    fprintf(f,"P6\n320 240\n255\n");
    fwrite(rgb,1,230400,f);
    fclose(f);
}
static unsigned parseHex(const S& s){return unsigned(std::stoul(s,nullptr,16));}

static std::vector<BenchStep> scenarioPlan(const S& name){
    auto step=[&](U k,int n,const char* tag="",bool m=false){return BenchStep{k,n,tag,m};};
    // Main field menu (triangle): opens on the top icon, right selects
    // "Equipar", confirm opens the equipment screen; down/up browses the list.
    auto openMenu=[&](){
        std::vector<BenchStep> v;
        v.push_back(step(0x10,3,"tri",false));
        v.push_back(step(0,16,"",false));
        v.push_back(step(0x2000,3,"right",false));
        v.push_back(step(0,14,"",false));
        v.push_back(step(0x20,3,"confirm",false));
        v.push_back(step(0,24,"",false));
        return v;
    };
    auto browse=[&](int rounds,bool m){
        std::vector<BenchStep> v;
        for(int r=0;r<rounds;r++){
            v.push_back(step(0x4000,3,"down",m));
            v.push_back(step(0,14,"",m));
            v.push_back(step(0x4000,3,"down",m));
            v.push_back(step(0,14,"",m));
            v.push_back(step(0x1000,3,"up",m));
            v.push_back(step(0,14,"",m));
            v.push_back(step(0x2000,3,"right",m));
            v.push_back(step(0,14,"",m));
            v.push_back(step(0x8000,3,"left",m));
            v.push_back(step(0,14,"",m));
        }
        return v;
    };
    auto advTalk=[&](){
        std::vector<BenchStep> v;
        for(int i=0;i<6;i++){
            v.push_back(step(0x20,3,"",false));
            v.push_back(step(0,12,"",false));
        }
        v.push_back(step(0,30,"",false));
        return v;
    };
    auto append=[&](std::vector<BenchStep>& a,const std::vector<BenchStep>& b){a.insert(a.end(),b.begin(),b.end());};

    std::vector<BenchStep> p;
    auto boot=[&](){
        p.push_back({0,0,"op:edition",false});
        p.push_back({0,0,"op:new",false});
        p.push_back(step(0x800,5,"start",false));
        p.push_back(step(0,25,"",false));
        p.push_back(step(0x4000,3,"",false));
        p.push_back(step(0,20,"",false));
        p.push_back(step(0x20,5,"",false));
        p.push_back(step(0,90,"",false));
        for(int i=0;i<10;i++){p.push_back(step(0x20,4,"",false));p.push_back(step(0,26,"",false));}
    };
    if(name=="boot"){
        boot();
        p.push_back({0,0,"measure",true});
        p.push_back(step(0,60,"",false));
        return p;
    }
    bool ch1=name.ends_with("_ch1");
    S kind=name;
    if(ch1)kind=name.substr(0,name.size()-4);
    if(ch1){
        p.push_back({0,0,"op:edition",false});
        p.push_back({0,0,"op:replay:1",false});
        p.push_back(step(0,560,"",false));
    }else{
        p.push_back({0,0,"op:edition",false});
        p.push_back({0,0,"op:load:1",false});
        p.push_back(step(0,30,"",false));
        append(p,advTalk());
    }
    if(kind=="equip"){
        append(p,openMenu());
        p.push_back({0,0,"measure",true});
        append(p,browse(8,true));
    }else if(kind=="items"){
        // Top icon = "Usar itens" (no movement), confirm opens it.
        p.push_back(step(0x10,3,"tri",false));
        p.push_back(step(0,16,"",false));
        p.push_back(step(0x20,3,"confirm",false));
        p.push_back(step(0,24,"",false));
        p.push_back({0,0,"measure",true});
        append(p,browse(8,true));
    }else if(kind=="status"){
        // Left icon = "Ver status", confirm opens it.
        p.push_back(step(0x10,3,"tri",false));
        p.push_back(step(0,16,"",false));
        p.push_back(step(0x8000,3,"left",false));
        p.push_back(step(0,14,"",false));
        p.push_back(step(0x20,3,"confirm",false));
        p.push_back(step(0,24,"",false));
        p.push_back({0,0,"measure",true});
        append(p,browse(8,true));
    }else{
        require(false,"unknown scenario "+name);
    }
    return p;
}

static std::vector<BenchStep> readPlan(const S& path){
    std::ifstream in(path);
    require(bool(in),"cannot open plan "+path);
    std::vector<BenchStep> p;
    S line;
    while(std::getline(in,line)){
        if(line.empty()||line[0]=='#')continue;
        std::istringstream ls(line);
        S a,b;
        ls>>a;
        if(a=="measure"){p.push_back({0,0,"measure",true});continue;}
        if(a=="warmup"){p.push_back({0,0,"warmup",false});continue;}
        if(a.starts_with("op:")){p.push_back({0,0,a,false});continue;}
        ls>>b;
        S label;
        if(!(ls>>label))label=a;
        p.push_back({parseHex(a),std::stoi(b),label,false});
    }
    return p;
}

int main(int argc,char** argv){
    try{
        S mode=argc>1?argv[1]:"pt";
        S scenario=argc>2?argv[2]:"equip";
        bool pt=mode=="pt";
        bool ja=mode=="ja";
        require(pt||mode=="en"||ja,"mode must be en, pt or ja");
        bool breakdown=false;
        S outDir,planPath;
        int every=0;
        for(int i=3;i<argc;i++){
            S a=argv[i];
            if(a=="--breakdown")breakdown=true;
            else if(a=="--out"&&i+1<argc)outDir=argv[++i];
            else if(a=="--every"&&i+1<argc)every=std::stoi(argv[++i]);
            else if(a=="--plan"&&i+1<argc)planPath=argv[++i];
            else require(false,"unknown option "+a);
        }
        smoke=true;
        setup();
        std::vector<char> out(65536);
        S edition=pt?"pt-BR":ja?"ja":"en";
        auto op=[&](const S& action,const S& arg=""){
            int rc=dispatch(action.c_str(),arg.c_str(),0,nullptr,nullptr,out.data());
            require(rc==0,S(action)+" "+arg+": "+out.data());
        };
        std::vector<BenchStep> plan=planPath.empty()?scenarioPlan(scenario):readPlan(planPath);
        if(!outDir.empty())fs::create_directories(outDir);
        std::vector<B> rgb(230400,0);
        std::array<short,1470> pcm{};
        std::vector<double> times; times.reserve(4096);
        std::vector<double> patchTimes, tickTimes, viewTimes, captionTimes;
        double sumAll=0,sumPatch=0,sumTick=0,sumView=0,sumCaption=0;
        int frame=0,measured=0,shooting=0;
        uint64_t captionHash=1469598103934665603ull;
        S captions;
        bool measuring=false;
        U lastReads=0;
        for(const auto& s:plan){
            if(s.tag.starts_with("op:")){
                S opName=s.tag.substr(3);
                size_t c=opName.find(':');
                S action=c==S::npos?opName:opName.substr(0,c);
                S arg=c==S::npos?S{}:opName.substr(c+1);
                if(action=="edition")op("edition",edition);
                else op(action,arg);
                continue;
            }
            if(s.tag=="measure"){measuring=true;sumPatch=sumTick=sumView=sumCaption=0;continue;}
            if(s.tag=="warmup"){measuring=false;continue;}
            for(int i=0;i<s.frames;i++){
                auto t0=std::chrono::steady_clock::now();
                double tTick=0,tPatch=0,tView=0,tCaption=0;
                if(breakdown&&game){
                    auto& source=module(game->english);
                    if(game->refreshView){source.viewBegin(nullptr,0);game->refreshView=false;}
                    source.viewBegin(&game->cpu,320);
                    auto t1=std::chrono::steady_clock::now();
                    bool restored=game->tick(s.keys,rgb.data(),(short*)pcm.data());
                    auto t2=std::chrono::steady_clock::now();
                    if(portuguese&&game->english)patchEnglishDialogue(*game);
                    auto t3=std::chrono::steady_clock::now();
                    if(game->refreshView||restored)source.viewBegin(nullptr,0);
                    auto t4=std::chrono::steady_clock::now();
                    S caption=captionFor(*game);
                    auto t5=std::chrono::steady_clock::now();
                    tTick=std::chrono::duration<double,std::milli>(t2-t1).count();
                    tPatch=std::chrono::duration<double,std::milli>(t3-t2).count();
                    tView=std::chrono::duration<double,std::milli>(t4-t3).count();
                    tCaption=std::chrono::duration<double,std::milli>(t5-t4).count();
                    if(!caption.empty()){
                        captions+=caption;
                        for(unsigned char ch:caption){captionHash^=ch;captionHash*=1099511628211ull;}
                    }
                    out[0]=0;
                }else{
                    int rc=dispatch("playTick","320",int(s.keys),rgb.data(),pcm.data(),out.data());
                    require(rc>=0,out.data());
                    if(out[0]){
                        S caption(out.data());
                        captions+=caption+"\n";
                        for(unsigned char ch:caption){captionHash^=ch;captionHash*=1099511628211ull;}
                    }
                }
                double ms=msSince(t0);
                if(measuring){
                    times.push_back(ms);
                    measured++;
                    sumAll+=ms;
                    if(breakdown){sumTick+=tTick;sumPatch+=tPatch;sumView+=tView;sumCaption+=tCaption;}
                }
                if(!outDir.empty()){
                    bool checkpoint=s.tag!=""&&!s.tag.starts_with("op:")&&s.tag!="measure"&&s.tag!="warmup";
                    bool periodic=every>0&&(shooting==0||frame%every==0);
                    if(checkpoint||periodic){
                        S p=outDir+"/f"+std::to_string(frame)+"_"+s.tag+".ppm";
                        writePpm(p,rgb.data());
                        if(checkpoint)shooting=1;
                    }
                }
                frame++;
            }
        }
        std::vector<double> sorted=times;
        std::sort(sorted.begin(),sorted.end());
        auto pct=[&](double q){return sorted.empty()?0.0:sorted[std::min(sorted.size()-1,size_t(q*double(sorted.size()-1)))];};
        S ram((const char*)game->cpu.ram,sizeof game->cpu.ram);
        S frameBytes((const char*)rgb.data(),rgb.size());
        std::cout<<std::fixed<<std::setprecision(3);
        std::cout<<"mode="<<mode<<" scenario="<<scenario
                 <<" measured_frames="<<measured<<" total_frames="<<frame<<"\n";
        if(ptPerfEnabled){
            std::cout<<"perf_host_ms: patchMenu="<<ptPerfPatchMenuMs<<"("<<ptPerfPatchMenuCalls
                     <<") scanBlocks="<<ptPerfScanBlocksMs<<"("<<ptPerfScanBlocksCalls
                     <<") scanItems="<<ptPerfScanItemsMs<<"("<<ptPerfScanItemsCalls
                     <<") syncRanges="<<ptPerfSyncMs<<"("<<ptPerfSyncCalls<<")\n";
            std::cout<<"perf_textblob_bytes="<<ptPkg.textBlob.size()
                     <<" staticEntries="<<ptPkg.staticEntries.size()
                     <<" itemEntries="<<ptPkg.itemEntries.size()
                     <<" itemTables="<<ptItemTables.size()
                     <<" menus="<<ptPkg.menus.size()<<"\n";
        }
        std::cout<<"mean_ms="<<(measured?sumAll/measured:0)
                 <<" p50="<<pct(0.50)<<" p95="<<pct(0.95)<<" p99="<<pct(0.99)
                 <<" max="<<(sorted.empty()?0.0:sorted.back())
                 <<" total_ms="<<sumAll<<"\n";
        std::cout<<"patchedRanges="<<ptPatchedRanges.size()
                 <<" extraAccents="<<ptExtraAccents.size()
                 <<" pageRegion="<<(ptPageRegion.active?1:0)
                 <<" captions="<<captions.size()
                 <<" discReads="<<debugReadCalls<<"\n";
        std::cout<<"ram_sha="<<hexDigest(ram)<<"\n";
        std::cout<<"frame_sha="<<hexDigest(frameBytes)<<"\n";
        std::cout<<"caption_sha="<<std::hex<<std::setw(16)<<std::setfill('0')<<captionHash<<std::dec<<"\n";
        if(breakdown){
            double n=measured?double(measured):1.0;
            std::cout<<"breakdown_ms: tick="<<sumTick/n<<" patch="<<sumPatch/n
                     <<" view="<<sumView/n<<" caption="<<sumCaption/n<<"\n";
            std::cout<<"breakdown_total_ms: tick="<<sumTick<<" patch="<<sumPatch
                     <<" view="<<sumView<<" caption="<<sumCaption<<"\n";
        }
        return 0;
    }catch(const std::exception& e){
        std::cerr<<"ERROR: "<<e.what()<<"\n";
        return 1;
    }
}
