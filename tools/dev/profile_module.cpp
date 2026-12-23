// Sampling profiler for the recompiled game module.
//
// Drives a deterministic scene through dispatch("playTick") like the launcher
// while a 2 kHz SIGPROF timer records RIP. The dump (one "path offset" pair
// per sample) is read by tools/dev/profile_lines.py, which resolves offsets to
// functions/source lines when the module was built with -g.
//
// Usage: profile_module <en|pt|ja> <scene> [frames] [dump]
//   scenes: field, dialogue, battle, equip, items, status
// Build (from the repository root, next to the normal build-linux tree):
//   clang++ -std=c++20 -O3 -g -shared -fPIC -Wno-tautological-compare \
//       -fvisibility=hidden -I build-linux/private/generated \
//       src/runtime/cpu/program.cpp -o build-linux/play/libprogram.so
//   g++ -O3 -DNDEBUG -std=gnu++20 -I vendor tools/dev/profile_module.cpp \
//       -o build-linux/play/profile_module -lSDL3
// Run from build-linux/play with SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy
// and LONDON_TEST_ROOT pointing to a copy of a prepared profile.
#include <algorithm>
#include <chrono>
#include <cstring>
#include <dlfcn.h>
#include <iomanip>
#include <map>
#include <signal.h>
#include <sys/time.h>
#include <ucontext.h>
#include <vector>
#define main london_main
#include "../../host.cpp"
#undef main
extern "C" int launch(Host,int){return 0;}

static constexpr size_t kMaxSamples=1<<20;
static volatile uint64_t samples[kMaxSamples];
static volatile size_t sampleCount=0;
static void profHandler(int,siginfo_t*,void* ctx){
    auto* uc=static_cast<ucontext_t*>(ctx);
    uint64_t rip=uint64_t(uc->uc_mcontext.gregs[REG_RIP]);
    size_t i=sampleCount;
    if(i<kMaxSamples){samples[i]=rip;sampleCount=i+1;}
}
static void startProf(){
    struct sigaction sa{};
    sa.sa_sigaction=profHandler;
    sa.sa_flags=SA_SIGINFO|SA_RESTART;
    sigaction(SIGPROF,&sa,nullptr);
    itimerval it{};
    it.it_interval.tv_usec=500;
    it.it_value.tv_usec=500;
    setitimer(ITIMER_PROF,&it,nullptr);
}
static void stopProf(){itimerval it{};setitimer(ITIMER_PROF,&it,nullptr);}

int main(int argc,char** argv){
    try{
        S mode=argc>1?argv[1]:"pt";
        S scenario=argc>2?argv[2]:"field";
        int frames=argc>3?std::atoi(argv[3]):600;
        S dumpPath=argc>4?argv[4]:"profile_module.samples";
        bool pt=mode=="pt",ja=mode=="ja";
        require(pt||mode=="en"||ja,"mode must be en, pt or ja");
        const S edition=pt?"pt-BR":ja?"ja":"en";
        smoke=true; setup();
        std::vector<char> out(65536);
        auto op=[&](const S& action,const S& arg=""){
            int rc=dispatch(action.c_str(),arg.c_str(),0,nullptr,nullptr,out.data());
            require(rc==0,S(action)+" "+arg+": "+out.data());
        };
        std::vector<B> rgb(230400,0);
        std::array<short,1470> pcm{};
        auto tick=[&](U keys,U n=1){
            for(U i=0;i<n;i++){
                int rc=dispatch("playTick","320",int(keys),rgb.data(),pcm.data(),out.data());
                require(rc>=0,out.data());
            }
        };
        auto talk=[&](int n){for(int i=0;i<n;i++){tick(0x20,3);tick(0,12);}};
        op("edition",edition);
        if(scenario=="field"||scenario=="dialogue"){
            op("replay","0");
            tick(0,560);
            talk(8);
            tick(0,120);
        }else if(scenario=="battle"){
            auto candidate=std::make_unique<Game>(requested);
            Slot sl{root/"qa_states"/"pro_battle_probe",false};
            candidate->load(sl);
            game=std::move(candidate);replayChapter=-1;
            tick(0,60);
        }else if(scenario=="equip"||scenario=="items"||scenario=="status"){
            op("load","4");
            tick(0,30);
            talk(6);
            tick(0x10,3);tick(0,16);
            if(scenario=="items"){tick(0x20,3);tick(0,24);}
            else if(scenario=="status"){tick(0x8000,3);tick(0,14);tick(0x20,3);tick(0,24);}
            else{tick(0x2000,3);tick(0,14);tick(0x20,3);tick(0,24);}
        }else require(false,"unknown scenario "+scenario);

        startProf();
        double t0=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
        for(int i=0;i<frames;i++){
            U keys=0;
            if(scenario=="field")keys=(i/20)%2?0x2000:0x8000;
            else if(scenario=="dialogue")keys=(i%20==0)?0x20:0;
            else if(scenario=="battle")keys=(i%30==0)?0x20:((i%90==60)?0x4000:0);
            else if(scenario=="equip"||scenario=="items"||scenario=="status"){
                if(i%30==0)keys=0x20;
                else if(i%90==60)keys=0x4000;
            }
            tick(keys);
        }
        double t1=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
        stopProf();
        FILE* f=fopen(dumpPath.c_str(),"w");
        require(f!=nullptr,"cannot write "+dumpPath);
        for(size_t i=0;i<sampleCount;i++){
            Dl_info info{};
            uint64_t rip=samples[i];
            if(dladdr((void*)rip,&info)&&info.dli_fname)
                fprintf(f,"%s 0x%llx\n",info.dli_fname,(unsigned long long)(rip-uint64_t(info.dli_fbase)));
            else fprintf(f,"<unknown> 0x%llx\n",(unsigned long long)rip);
        }
        fclose(f);
        std::cout<<std::fixed<<std::setprecision(3)
                 <<"mode="<<mode<<" scenario="<<scenario<<" frames="<<frames
                 <<" total_ms="<<(t1-t0)<<" mean_ms="<<(t1-t0)/frames
                 <<" samples="<<sampleCount<<" dump="<<dumpPath<<"\n";
        return 0;
    }catch(const std::exception& e){
        std::cerr<<"ERROR: "<<e.what()<<"\n";return 1;
    }
}
