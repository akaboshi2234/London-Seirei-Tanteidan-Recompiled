// Dev probe: locate BTL/D DAT tables in RAM during play.
// Usage: PROBE_LOAD=1 PROBE_SEQ='5:4:10,25:4:8000' PROBE_OUT=ram.bin ./probe_dat 400
#define main london_main
#include "../../host.cpp"
#undef main
static const char* kTables[]={"BTL/D/ITEM.DAT","BTL/D/FLD_ITEM.DAT","BTL/D/MONS.DAT","BTL/D/SOUBI.DAT","BTL/D/W_AIB.DAT","BTL/D/W_HRN.DAT","BTL/D/W_MONS.DAT","BTL/D/W_SHJ.DAT","BTL/D/W_SRT.DAT"};
int main(int argc,char**argv){
    smoke=true; setup(); requested=portuguese=true;
    auto g=std::make_unique<Game>(true);
    std::vector<B> frame(230400); std::array<short,1470> pcm{};
    Slot snap{root/"probe-slot",false};
    if(SDL_getenv("PROBE_LOAD")){require(snap.exists(),"No test snapshot");g->load(snap);}
    auto& ram=g->cpu.ram;
    std::vector<S> sig; std::vector<S> names;
    for(auto name:kTables){
        auto f=module(true).files.at(name);
        auto data=module(true).read(f.at(0).get<U>(),(f.at(1).get<U>()+2047)/2048);
        sig.emplace_back((const char*)data.data(),data.size());
        names.push_back(name);
    }
    int frames=argc>1?atoi(argv[1]):400;
    std::string seq=SDL_getenv("PROBE_SEQ")?SDL_getenv("PROBE_SEQ"):"";
    std::set<std::pair<int,int>> seen;
    for(int i=0;i<frames;i++){
        U keys=0;
        if(!seq.empty()){
            size_t p=0;
            while(p<seq.size()){
                size_t c=seq.find(',',p);
                std::string tok=seq.substr(p,c==std::string::npos?std::string::npos:c-p);
                int s=0,l=0; unsigned m=0;
                if(sscanf(tok.c_str(),"%d:%d:%x",&s,&l,&m)==3) if(i>=s&&i<s+l)keys|=m;
                if(c==std::string::npos)break; p=c+1;
            }
        }else{
            if(50<=i&&i<55)keys|=0x800;
            else if(80<=i&&i<83)keys|=0x4000;
            else if(100<=i&&i<105)keys|=0x20;
            else if(i>190&&i%30<4)keys|=0x20;
        }
        g->tick(keys,frame.data(),pcm.data());
        if(portuguese&&g->english)patchEnglishDialogue(*g);
        if(i%10==0||i==frames-1){
            for(size_t t=0;t<sig.size();t++){
                const S& s=sig[t];
                size_t plen=std::min<size_t>(s.size(),160);
                for(size_t p=0;p+plen<=0x200000;){
                    const void* f=memchr(ram+p,s[0],0x200000-p-plen+1);
                    if(!f)break;
                    size_t at=(const B*)f-ram;
                    if(memcmp(ram+at,s.data(),plen)==0){
                        if(seen.insert({int(t),int(at)}).second)
                            std::cerr<<"frame "<<i<<": "<<names[t]<<" at 0x"<<std::hex<<at<<std::dec<<" map="<<g->mapValue()<<" mode="<<g->modeValue()<<"\n";
                        p=at+plen;
                    }else p=at+1;
                }
            }
        }
    }
    if(const char* out=SDL_getenv("PROBE_OUT")) writeFile(root/out,S((const char*)ram,0x200000));
    std::cerr<<"final map="<<g->mapValue()<<" mode="<<g->modeValue()<<" chapter="<<g->chapterValue()<<"\n";
}
