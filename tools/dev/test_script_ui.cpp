// Build in place of host.cpp with the same launcher objects; run from play/.
#define main london_main
#include "../../host.cpp"
#undef main
int main(int argc,char** argv){
    smoke=true;
    setup();
    requested=portuguese=true;
    require(ptPkg.loaded,"pt-BR package not loaded");
    {
        // Unaccented menu strings start with 05/06 layout controls that share
        // the accent codes; they must stay out of the runtime accent text blob
        // or the guest parser draws those controls as glyphs over the title.
        S blob;
        blob.reserve(ptPkg.textBlob.size()+2);
        blob.push_back('\0'); blob.append(ptPkg.textBlob); blob.push_back('\0');
        size_t menusIn=0, menusOut=0;
        for(const auto& me:ptPkg.menus){
            S needle;
            needle.reserve(me.pt.size()+2);
            needle.push_back('\0'); needle.append(me.pt); needle.push_back('\0');
            bool inBlob=blob.find(needle)!=S::npos;
            if(inBlob)menusIn++; else menusOut++;
            bool hasLayout=false;
            for(B b:me.pt)if(b==5||b==6)hasLayout=true;
            if(me.range)require(inBlob,"Accented menu missing from text blob: "+me.id);
            else if(hasLayout)require(!inBlob,"Menu layout controls in accent text blob: "+me.id);
        }
        std::cout<<"PASS menu accent blob: "<<menusIn<<" menus kept, "<<menusOut<<" excluded\n";
    }
    auto g=std::make_unique<Game>(true);
    auto& en=module(true);
    auto entry=en.files.at("S/00.");
    auto script=en.read(entry.at(0).get<U>(),(entry.at(1).get<U>()+2047)/2048);
    auto ram=g->cpu.ram+0x10000;
    memcpy(ram,script.data(),script.size());
    require(patchEnglishDialogue(*g),"No replacements");
    for(int i:{0x2008,0x20b4,0x2122,0x24a6,0x2692,0x2d4c,0x2f12,0x30ae,0x4bda,0x4c10,0x4c46,0x4c7c,0x4cb2,0x54a0,0x5e64,0x64ec}){
        int n=word(ram+i+4)&65535;
        require(!memcmp(ram+i,script.data()+i,10)&&!memcmp(ram+i+10+n,script.data()+i+10+n,2),"Script header/trailer");
        require(memcmp(ram+i+10,script.data()+i+10,n)!=0,"Untranslated block at "+std::to_string(i));
        if(i==0x2008)require(!memcmp(ram+i+10,"Londres, s\x06" "culo XIX.",20),"Opening");
        if(i==0x24a6)require(!memcmp(ram+i+10,"\f\b\bSim\n\f\b\bN\x05o",13),"Choice");
        if(i==0x54a0||i==0x64ec)require(std::count(ram+i+10,ram+i+10+n,15)==1,"Player name");
    }
    std::cout<<"PASS S/00 opening, choices and name controls\n";
    {
        // Stage every shipped static entry's English block in disposable RAM
        // and confirm the real runtime replaces it in place, zero-filling the
        // slot and preserving the 2-byte record trailer.
        constexpr size_t base=0x40000;
        std::vector<std::pair<size_t,const PtStaticEntry*>> placed;
        auto& ram2=g->cpu.ram;
        memset(ram2+base,0,0x1c0000-base);
        size_t at=base;
        for(const auto& e:ptPkg.staticEntries){
            if(e.raw.empty()||e.pt.empty()||int(e.pt.size())+1>e.blockSize||e.raw.size()>size_t(e.blockSize))continue;
            size_t need=12+e.blockSize;
            if(at+need>0x1c0000)throw std::runtime_error("Static staging RAM full");
            B* h=ram2+at;
            h[0]=e.opcode; h[1]=e.opcode==0xa2?0x02:0; // script-UI modes are 2/3/4
            if(e.opcode==0xa2)h[4]=B(e.blockSize&0xff),h[5]=B((e.blockSize>>8)&0xff);
            else{B so=B(e.sizeOff); h[so]=B(e.blockSize&0xff); h[so+1]=B((e.blockSize>>8)&0xff);}
            memcpy(h+10,e.raw.data(),e.raw.size());
            h[10+e.blockSize]=0; h[11+e.blockSize]=0x0a;
            placed.emplace_back(at,&e); at+=need;
        }
        g->ptDirty=true;
        patchEnglishDialogue(*g);
        size_t ok=0;
        for(auto& [addr,e]:placed){
            B* h=ram2+addr;
            bool good=h[0]==e->opcode&&(e->opcode==0xcb?(word(h+6)&0xffff):(word(h+4)&0xffff))==(U)e->blockSize
                &&!memcmp(h+10,e->pt.data(),e->pt.size())
                &&h[10+e->pt.size()]==0
                &&h[10+e->blockSize]==0&&h[11+e->blockSize]==0x0a;
            if(good)ok++; else std::cerr<<"static RAM replace failed: "<<e->id<<" "<<e->context<<"\n";
        }
        require(placed.size()==ptPkg.staticEntries.size(),"Not all static entries staged");
        require(ok==placed.size(),"Static RAM replacement incomplete");
        std::cout<<"PASS static package entries replaced in RAM: "<<ok<<"/"<<placed.size()<<"\n";
    }
    if(argc==1)return 0;
    ptPatchedRanges.clear();
    g=std::make_unique<Game>(true);
    std::vector<B> frame(230400);
    std::array<short,1470> pcm{};
    for(int i=0;i<=1900;i++){
        U keys=(50<=i&&i<55)?0x800:(80<=i&&i<83)?0x4000:((100<=i&&i<105)||(i>190&&i%30<4))?32:0;
        g->tick(keys,frame.data(),pcm.data());
        if(i%10==0)patchEnglishDialogue(*g);
        if(i%50==0)std::ofstream(root/(std::to_string(i)+".rgb"),std::ios::binary).write((char*)frame.data(),frame.size());
    }
}
