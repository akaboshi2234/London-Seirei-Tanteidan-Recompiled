// Private UI regression probe: use LONDON_TEST_ROOT with a disposable probe-slot.
// Arguments: frame count, capture interval, output directory, start:length:mask,...
#define main london_main
#include "../../host.cpp"
#undef main
int main(int argc,char**argv){
    smoke=true;
    setup();
    requested=portuguese=true;
    auto g=std::make_unique<Game>(true);
    std::vector<B> frame(230400); std::array<short,1470> pcm{};
    Slot snap{root/"probe-slot",false};
    require(ptPkg.loaded&&!ptPkg.menus.empty(),"Menu package unavailable");
    if(SDL_getenv("PROBE_LOAD")){require(snap.exists(),"No test snapshot");g->load(snap);}
    patchEnglishDialogue(*g);
    for(auto& e:ptPkg.menus){
        auto a=0x10000+e.off-0x800;
        require(!memcmp(g->cpu.ram+a,e.pt.c_str(),e.pt.size()+1),"Menu RAM mismatch: "+e.id);
    }
    std::cerr<<"PASS menus in RAM: "<<ptPkg.menus.size()<<"\n";
    if(const char* inj=SDL_getenv("PROBE_INJECT")){
        // semicolon separated "ramaddr:hexbytes"
        std::string all=inj; size_t p=0;
        while(p<all.size()){
            size_t q=all.find(';',p);
            std::string tok=all.substr(p,q==std::string::npos?std::string::npos:q-p);
            size_t c=tok.find(':');
            if(c!=std::string::npos){
                unsigned addr=std::stoul(tok.substr(0,c),nullptr,16);
                std::vector<B> bytes;
                for(size_t i=c+1;i+1<tok.size();i+=2)bytes.push_back((B)std::stoul(tok.substr(i,2),nullptr,16));
                if(!bytes.empty())memcpy(g->cpu.ram+addr,bytes.data(),bytes.size());
            }
            if(q==std::string::npos)break; p=q+1;
        }
    }
    int saveAt=SDL_getenv("PROBE_SAVEAT")?atoi(SDL_getenv("PROBE_SAVEAT")):-1;
    int frames=argc>1?atoi(argv[1]):600;
    int every=argc>2?atoi(argv[2]):20;
    std::string dir=argc>3?argv[3]:"probe-frames";
    fs::create_directories(root/dir);
    for(int i=0;i<frames;i++){
        U keys=0;
        if(const char* p=SDL_getenv("PROBE_PULSE")){
            int st=0,per=0,len=0; unsigned m=0;
            if(sscanf(p,"%d:%d:%d:%x",&st,&per,&len,&m)==4 && per>0 && i>=st && (i-st)%per<len)keys|=m;
        }
        if(const char* q=SDL_getenv("PROBE_STOPAT")){
            if(i>=atoi(q)){std::cerr<<"stop at "<<i<<" pc="<<std::hex<<g->cpu.pc<<std::dec<<"\n";break;}
        }
        if(argc>4){
            // custom sequence from argv[4]: "start:len:mask,end:len:mask"
            std::string seq=argv[4];
            size_t p=0;
            while(p<seq.size()){
                size_t c=seq.find(',',p);
                std::string tok=seq.substr(p,c==std::string::npos?std::string::npos:c-p);
                int s=0,l=0; unsigned m=0;
                if(sscanf(tok.c_str(),"%d:%d:%x",&s,&l,&m)==3)
                    if(i>=s&&i<s+l)keys|=m;
                if(c==std::string::npos)break;
                p=c+1;
            }
        }else{
            if(50<=i&&i<55)keys|=0x800;
            else if(80<=i&&i<83)keys|=0x4000;
            else if(100<=i&&i<105)keys|=0x20;
            else if(i>190&&i%30<4)keys|=0x20;
        }
        g->tick(keys,frame.data(),pcm.data());
        if(portuguese&&g->english)patchEnglishDialogue(*g);
        if(i%every==0)
            std::ofstream(root/dir/(std::to_string(i)+".rgb"),std::ios::binary).write((char*)frame.data(),frame.size());
        if(i==saveAt){g->save(snap);std::cerr<<"saved snapshot at "<<i<<"\n";}
        if(i%500==0)
            std::cerr<<"i="<<i<<" pc="<<std::hex<<g->cpu.pc<<" map="<<std::dec<<g->mapValue()
                     <<" mode="<<g->modeValue()<<" chapter="<<g->chapterValue()
                     <<" events="<<g->events.size()<<"\n";
        if(i==frames-1)
            std::cerr<<"final pc="<<std::hex<<g->cpu.pc<<std::dec<<"\n";
    }
}
