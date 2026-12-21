// Deterministic benchmark of the per-frame cost of the pt-BR runtime mode.
// Drives the opening scene through the same dispatch("playTick") path the
// launcher uses and compares English vs pt-BR on the same fixed key script.
// Usage: bench_ptbr <en|pt> [frames] [--breakdown]
//   (default path = dispatch("playTick"): the real per-frame host pipeline;
//    --breakdown = same steps called directly to time patch/view/caption apart)
#include <iomanip>
#define main london_main
#include "../../host.cpp"
#undef main
extern "C" int launch(Host,int){return 0;}

static U benchKeys(int i){
    U keys=0;
    if(50<=i&&i<55)keys|=0x800;
    else if(80<=i&&i<83)keys|=0x4000;
    else if(100<=i&&i<105)keys|=0x20;
    else if(i>190&&i%30<4)keys|=0x20;
    return keys;
}
static double msSince(std::chrono::steady_clock::time_point t){
    return std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-t).count();
}
int main(int argc,char** argv){
    try{
        S mode=argc>1?argv[1]:"pt";
        int frames=argc>2?std::stoi(argv[2]):1800;
        bool breakdown=argc>3&&S(argv[3])=="--breakdown";
        bool pt=mode=="pt";
        require(mode=="pt"||mode=="en","mode must be en or pt");
        smoke=true;
        setup();
        std::vector<char> out(65536);
        require(dispatch("edition",pt?"pt-BR":"en",0,nullptr,nullptr,out.data())==0,out.data());
        require(dispatch("new","",0,nullptr,nullptr,out.data())==0,out.data());
        auto* g=game.get();
        std::vector<B> rgb(230400);
        std::array<short,1470> pcm{};
        std::vector<double> times; times.reserve(size_t(frames));
        std::vector<S> captions;
        int patchedFrames=0, maxRanges=0;
        double sumTick=0,sumPatch=0,sumView=0,sumCaption=0;
        uint64_t captionHash=1469598103934665603ull;
        auto& source=module(g->english);
        for(int i=0;i<frames;i++){
            U keys=benchKeys(i);
            auto t0=std::chrono::steady_clock::now();
            if(breakdown){
                if(g->refreshView){source.viewBegin(nullptr,0);g->refreshView=false;}
                source.viewBegin(&g->cpu,320);
                auto t1=std::chrono::steady_clock::now();
                bool restored=g->tick(keys,rgb.data(),(short*)pcm.data());
                auto t2=std::chrono::steady_clock::now();
                if(portuguese&&g->english)patchEnglishDialogue(*g);
                auto t3=std::chrono::steady_clock::now();
                if(g->refreshView||restored)source.viewBegin(nullptr,0);
                bool expanded=320>320&&source.viewRgb(&g->cpu,(B*)rgb.data(),320);
                auto t4=std::chrono::steady_clock::now();
                S caption=captionFor(*g);
                auto t5=std::chrono::steady_clock::now();
                sumTick+=std::chrono::duration<double,std::milli>(t2-t1).count();
                sumPatch+=std::chrono::duration<double,std::milli>(t3-t2).count();
                sumView+=std::chrono::duration<double,std::milli>(t4-t3).count();
                sumCaption+=std::chrono::duration<double,std::milli>(t5-t4).count();
                (void)restored;(void)expanded;
                if(!caption.empty()){
                    captions.push_back(caption);
                    for(unsigned char c:caption){captionHash^=c;captionHash*=1099511628211ull;}
                }
            }else{
                int rc=dispatch("playTick","320",keys,rgb.data(),pcm.data(),out.data());
                require(rc>=0,out.data());
                if(out[0]){
                    S caption(out.data());
                    captions.push_back(caption);
                    for(unsigned char c:caption){captionHash^=c;captionHash*=1099511628211ull;}
                }
            }
            double ms=msSince(t0);
            times.push_back(ms);
            int ranges=int(ptPatchedRanges.size());
            if(ranges>0)patchedFrames++;
            maxRanges=std::max(maxRanges,ranges);
        }
        std::sort(times.begin(),times.end());
        double sum=0;for(double v:times)sum+=v;
        S ram((const char*)g->cpu.ram,sizeof g->cpu.ram);
        S frame((const char*)rgb.data(),rgb.size());
        std::cout<<std::fixed<<std::setprecision(3);
        std::cout<<"mode="<<mode<<" frames="<<frames
                 <<" mean_ms="<<sum/times.size()
                 <<" p50="<<times[times.size()/2]
                 <<" p95="<<times[times.size()*95/100]
                 <<" p99="<<times[times.size()*99/100]
                 <<" max="<<times.back()
                 <<" total_ms="<<sum<<"\n";
        std::cout<<"patchedFrames="<<patchedFrames<<" maxDialogueBlocks="<<maxRanges
                 <<" captions="<<captions.size()
                 <<" staticEntries="<<ptPkg.staticEntries.size()
                 <<" dynamicEntries="<<ptPkg.dynamicEntries.size()<<"\n";
        std::cout<<"ram_sha="<<hexDigest(ram)<<"\n";
        std::cout<<"frame_sha="<<hexDigest(frame)<<"\n";
        std::cout<<"caption_sha="<<std::hex<<std::setw(16)<<std::setfill('0')<<captionHash<<std::dec<<"\n";
        std::cout<<"discReads="<<debugReadCalls<<"\n";
        if(breakdown){
            std::cout<<"breakdown_ms: tick="<<sumTick<<" patch="<<sumPatch
                     <<" view="<<sumView<<" caption="<<sumCaption<<"\n";
        }
        return 0;
    }catch(const std::exception& e){
        std::cerr<<"ERROR: "<<e.what()<<"\n";
        return 1;
    }
}
