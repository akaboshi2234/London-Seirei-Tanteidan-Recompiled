// Deterministic scene benchmark for London Recompiled.
// Drives real game frames through dispatch("playTick") (the same path the
// launcher uses) and times them in pt-BR, EN and JP.
//
// Usage: bench_scenes <en|pt|ja> <scenario> [options]
//   scenarios: boot, field, dialogue, equip, items, status, save, battle, shop,
//              transition, load, title
//   options:   --breakdown     time tick/patch/view/caption separately
//              --out DIR       write PPM captures (checkpoint frames)
//              --every N       capture every N frames (with --out)
//              --plan FILE     use a custom plan instead of scenario
//              --root DIR      profile root (else LONDON_TEST_ROOT)
//   plan lines: <keys-hex> <frames> <label>   (label "measure" starts the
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
static unsigned long parseNum(const S& s){return std::stoul(s,nullptr,0);}

static void append(std::vector<BenchStep>& a,const std::vector<BenchStep>& b){a.insert(a.end(),b.begin(),b.end());}
static BenchStep step(U k,int n,const char* tag="",bool m=false){return BenchStep{k,n,tag,m};}

// Advance dialogue boxes with circle, leaving a pause between lines.
static std::vector<BenchStep> advTalk(int n=6){
    std::vector<BenchStep> v;
    for(int i=0;i<n;i++){
        v.push_back(step(0x20,3));
        v.push_back(step(0,12));
    }
    return v;
}

static std::vector<BenchStep> scenarioPlan(const S& name){
    std::vector<BenchStep> p;
    bool ch1=name.ends_with("_ch1");
    S kind=ch1?name.substr(0,name.size()-4):name;
    if(kind=="opening"){
        // Fresh new game: publisher logos, title, Start -> New game, prologue
        // chapter card, opening narration with captions, down to the field.
        p.push_back({0,0,"measure",false});
        p.push_back({0,0,"op:edition",false});
        p.push_back({0,0,"op:new",false});
        p.push_back(step(0,240));
        p.push_back(step(0x800,4));
        p.push_back(step(0,60));
        p.push_back(step(0x4000,4));
        p.push_back(step(0,20));
        p.push_back(step(0x20,4));
        p.push_back(step(0,80));
        for(int i=0;i<20;i++){
            p.push_back(step(0x20,4));
            p.push_back(step(0,40));
        }
        p.push_back(step(0,160));
        return p;
    }
    if(kind=="field_fresh"){
        // Fresh new game driven to the field, then walking (authentic EN/JP/pt-BR).
        p.push_back({0,0,"op:edition",false});
        p.push_back({0,0,"op:new",false});
        p.push_back(step(0,240));
        p.push_back(step(0x800,4));
        p.push_back(step(0,60));
        p.push_back(step(0x4000,4));
        p.push_back(step(0,20));
        p.push_back(step(0x20,4));
        p.push_back(step(0,80));
        for(int i=0;i<20;i++){
            p.push_back(step(0x20,4));
            p.push_back(step(0,40));
        }
        p.push_back(step(0,160));
        p.push_back({0,0,"measure",false});
        for(int i=0;i<12;i++){
            p.push_back(step(0x2000,20));
            p.push_back(step(0x8000,20));
        }
        p.push_back(step(0,60));
        return p;
    }
    if(kind=="boot"||kind=="title"){
        if(kind=="opening")p.push_back({0,0,"measure",false});
        p.push_back({0,0,"op:edition",false});
        p.push_back({0,0,"op:new",false});
        p.push_back(step(0x800,5));
        p.push_back(step(0,25));
        p.push_back(step(0x4000,3));
        p.push_back(step(0,20));
        p.push_back(step(0x20,5));
        p.push_back(step(0,90));
        for(int i=0;i<10;i++){p.push_back(step(0x20,4));p.push_back(step(0,26));}
        if(kind=="title"){
            // Stop advancing and idle on the title/attract screen.
            p.push_back(step(0,60));
            p.push_back({0,0,"measure",false});
            p.push_back(step(0,60));
            return p;
        }
        if(kind=="opening")return p;
        p.push_back({0,0,"measure",false});
        p.push_back(step(0,60));
        return p;
    }
    if(kind=="field"||kind=="dialogue"||kind=="transition"){
        // Replay the prologue through the narration and walk in the field.
        p.push_back({0,0,"op:edition",false});
        p.push_back({0,0,"op:replay:0",false});
        p.push_back(step(0,560));
        // Skip the chapter card / opening narration.
        append(p,advTalk(8));
        p.push_back(step(0,120));
        if(kind=="dialogue"){
            // Advance the opening narration and time the dialogue frames.
            p.push_back({0,0,"measure",false});
            append(p,advTalk(10));
            p.push_back(step(0,60));
        }else if(kind=="field"){
            // Walk right/left/up/down in the opening field.
            p.push_back({0,0,"measure",false});
            for(int i=0;i<12;i++){
                p.push_back(step(0x2000,20));
                p.push_back(step(0x8000,20));
            }
            p.push_back(step(0,60));
        }else{
            p.push_back({0,0,"measure",false});
            p.push_back(step(0,60));
        }
        return p;
    }
    if(kind=="equip"||kind=="items"||kind=="status"){
        p.push_back({0,0,"op:edition",false});
        p.push_back({0,0,"op:load:4",false});
        p.push_back(step(0,30));
        append(p,advTalk(6));
        if(kind=="items"){
            p.push_back(step(0x10,3));p.push_back(step(0,16));
            p.push_back(step(0x20,3));p.push_back(step(0,24));
        }else if(kind=="status"){
            p.push_back(step(0x10,3));p.push_back(step(0,16));
            p.push_back(step(0x8000,3));p.push_back(step(0,14));
            p.push_back(step(0x20,3));p.push_back(step(0,24));
        }else{
            p.push_back(step(0x10,3));p.push_back(step(0,16));
            p.push_back(step(0x2000,3));p.push_back(step(0,14));
            p.push_back(step(0x20,3));p.push_back(step(0,24));
        }
        p.push_back({0,0,"measure",false});
        for(int r=0;r<8;r++){
            p.push_back(step(0x4000,3));p.push_back(step(0,14));
            p.push_back(step(0x4000,3));p.push_back(step(0,14));
            p.push_back(step(0x1000,3));p.push_back(step(0,14));
            p.push_back(step(0x2000,3));p.push_back(step(0,14));
            p.push_back(step(0x8000,3));p.push_back(step(0,14));
        }
        return p;
    }
    if(kind=="save"||kind=="save_prologue"){
        p.push_back({0,0,"op:edition",false});
        p.push_back({0,0,kind=="save"?"op:load:3":"op:load:1",false});
        p.push_back(step(0,60));
        p.push_back(step(0x10,3));
        p.push_back(step(0,30));
        p.push_back(step(0x4000,3));
        p.push_back(step(0,20));
        p.push_back(step(0x20,3));
        p.push_back(step(0,90));
        p.push_back(step(0,60));
        p.push_back({0,0,"measure",false});
        p.push_back(step(0,120));
        return p;
    }
    if(kind=="battle"){
        p.push_back({0,0,"op:edition",false});
        p.push_back({0,0,"op:loadfile:pro_battle_probe",false});
        p.push_back(step(0,60));
        p.push_back({0,0,"measure",false});
        for(int i=0;i<4;i++){
            p.push_back(step(0x20,3));
            p.push_back(step(0,27));
        }
        return p;
    }
    if(kind=="shop"){
        p.push_back({0,0,"op:edition",false});
        p.push_back({0,0,"op:loadfile:pro_at_shop",false});
        p.push_back(step(0,60));
        p.push_back({0,0,"measure",false});
        for(int i=0;i<12;i++){
            p.push_back(step(0x4000,3));p.push_back(step(0,20));
            p.push_back(step(0x2000,3));p.push_back(step(0,20));
        }
        return p;
    }
    if(kind=="load"){
        p.push_back({0,0,"op:edition",false});
        p.push_back({0,0,"op:loadfile:pro_after_battle1",false});
        p.push_back(step(0,60));
        p.push_back({0,0,"measure",false});
        p.push_back(step(0,120));
        return p;
    }
    require(false,"unknown scenario "+name);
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
        if(!(ls>>label))label="";
        p.push_back({parseHex(a),std::stoi(b),label,false});
    }
    return p;
}

int main(int argc,char** argv){
    try{
        S mode=argc>1?argv[1]:"pt";
        S scenario=argc>2?argv[2]:"boot";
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
        std::vector<double> snapTimes, normalTimes;
        double sumSnap=0,sumNormal=0;
        int snapFrames=0,normalFrames=0;
        double sumAll=0,sumPatch=0,sumTick=0,sumView=0,sumCaption=0;
        int frame=0,measured=0,shooting=0;
        S capturedTag;
        uint64_t captionHash=1469598103934665603ull;
        S captions;
        bool measuring=false;
        S measureState, firstCaption;
        std::vector<std::tuple<double,int,S>> slowFrames;
        S frameTag;
        S opLog;
        auto timedOp=[&](const S& label,auto&& fn){
            auto t0=std::chrono::steady_clock::now();
            fn();
            double ms=msSince(t0);
            if(ms>=2.0){
                char buf[128];
                snprintf(buf,sizeof buf," %s=%.1fms",label.c_str(),ms);
                opLog+=buf;
            }
        };
        for(const auto& s:plan){
            if(s.tag.starts_with("op:")){
                S opName=s.tag.substr(3);
                size_t c=opName.find(':');
                S action=c==S::npos?opName:opName.substr(0,c);
                S arg=c==S::npos?S{}:opName.substr(c+1);
                if(action=="edition")timedOp(opName,[&]{op("edition",edition);});
                else if(action=="loadfile"){
                    timedOp(opName,[&]{
                        auto candidate=std::make_unique<Game>(requested);
                        Slot sl{root/"qa_states"/arg,false};
                        candidate->load(sl);
                        game=std::move(candidate);
                        replayChapter=-1;
                    });
                }else if(action=="savefile"){
                    timedOp(opName,[&]{
                        require(game!=nullptr,"no game");
                        Slot sl{root/"qa_states"/arg,false};
                        fs::create_directories(sl.dir);
                        game->save(sl);
                    });
                }else timedOp(opName,[&]{op(action,arg);});
                continue;
            }
            if(s.tag=="measure"){
                measuring=true;sumPatch=sumTick=sumView=sumCaption=0;
                if(game)measureState="ch="+std::to_string(game->chapterValue())+" map="+std::to_string(game->mapValue())
                    +" mode="+std::to_string(game->modeValue())+" fade="+std::to_string(int(game->cpu.ram[0xaa60b]));
                continue;
            }
            if(s.tag=="warmup"){measuring=false;continue;}
            frameTag=s.tag;
            for(int i=0;i<s.frames;i++){
                auto t0=std::chrono::steady_clock::now();
                auto tSnap0=std::chrono::steady_clock::now();
                double tTick=0,tPatch=0,tView=0,tCaption=0;
                size_t histBefore=history.size();
                bool histEvent=false;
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
                        if(firstCaption.empty())firstCaption=caption.substr(0,80);
                        captions+=caption;
                        for(unsigned char ch:caption){captionHash^=ch;captionHash*=1099511628211ull;}
                    }
                    out[0]=0;
                }else{
                    int rc=dispatch("playTick","320",int(s.keys),rgb.data(),pcm.data(),out.data());
                    require(rc>=0,out.data());
                    if(out[0]){
                        S caption(out.data());
                        if(firstCaption.empty())firstCaption=caption.substr(0,80);
                        captions+=caption+"\n";
                        for(unsigned char ch:caption){captionHash^=ch;captionHash*=1099511628211ull;}
                    }
                }
                double ms=msSince(t0);
                if(ms>=8.0)slowFrames.emplace_back(ms,frame,frameTag);
                if(measuring){
                    times.push_back(ms);
                    if(!breakdown&&(history.size()!=histBefore||elapsedTicks==0))histEvent=true;
                    measured++;
                    if(histEvent){snapTimes.push_back(ms);snapFrames++;sumSnap+=ms;}
                    else{normalTimes.push_back(ms);normalFrames++;sumNormal+=ms;}
                    sumAll+=ms;
                    if(breakdown){sumTick+=tTick;sumPatch+=tPatch;sumView+=tView;sumCaption+=tCaption;}
                }
                if(!outDir.empty()){
                    bool checkpoint=s.tag!=""&&!s.tag.starts_with("op:")&&s.tag!="measure"&&s.tag!="warmup"&&s.tag!=capturedTag;
                    bool periodic=every>0&&(frame%every==0);
                    if(checkpoint||periodic){
                        S p=outDir+"/f"+std::to_string(frame)+"_"+(s.tag.empty()||s.tag=="0"?S("f"):s.tag)+".ppm";
                        writePpm(p,rgb.data());
                        if(checkpoint)capturedTag=s.tag;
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
        double mean=measured?sumAll/measured:0;
        std::cout<<"mean_ms="<<mean
                 <<" p50="<<pct(0.50)<<" p95="<<pct(0.95)<<" p99="<<pct(0.99)
                 <<" max="<<(sorted.empty()?0.0:sorted.back())
                 <<" total_ms="<<sumAll<<"\n";
        if(mean>0)std::cout<<"fps_mean="<<(1000.0/mean)<<"\n";
        if(measured){
            auto meanOf=[](const std::vector<double>& v){double s=0;for(double x:v)s+=x;return v.empty()?0.0:s/v.size();};
            std::cout<<"hist_split: snapFrames="<<snapFrames<<" snapMean="<<meanOf(snapTimes)
                     <<" snapCount="<<snapTimes.size()<<" normalFrames="<<normalFrames
                     <<" normalMean="<<meanOf(normalTimes)<<"\n";
        }
        if(game)std::cout<<"state: ch="<<game->chapterValue()<<" map="<<game->mapValue()
                          <<" mode="<<game->modeValue()<<" fade="<<int(game->cpu.ram[0xaa60b])
                          <<" history="<<history.size()<<" elapsed="<<elapsedTicks<<"\n";
        std::cout<<"measure_start: "<<measureState<<" caption=\""<<firstCaption<<"\"\n";
        if(!opLog.empty())std::cout<<"slow_ops(>=2ms):"<<opLog<<"\n";
        if(!slowFrames.empty()){
            std::sort(slowFrames.begin(),slowFrames.end(),[](auto& a,auto& b){return std::get<0>(a)>std::get<0>(b);});
            std::cout<<"slow_frames(>=8ms): total="<<slowFrames.size();
            for(size_t i=0;i<slowFrames.size()&&i<8;i++)
                std::cout<<" ["<<std::get<1>(slowFrames[i])<<" "<<std::get<2>(slowFrames[i])<<" "
                         <<std::fixed<<std::setprecision(1)<<std::get<0>(slowFrames[i])<<"ms]";
            std::cout<<"\n";
        }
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
