// Build as a replacement for host.cpp, in a private copy of play/.
#define main london_main
#include "../../host.cpp"
#undef main

int main(){
    smoke=true;
    setup();
    requested=portuguese=true;
    require(ptPkg.loaded,"pt-BR package missing");
    auto& en=module(true);
    auto game=std::make_unique<Game>(true);
    patchMenuStrings(*game);
    std::ofstream report(root/"visible.tsv");
    require(bool(report),"Cannot open report");
    auto log=[&](const S& file,size_t i,const B* bytes,size_t n){
        const char* hex="0123456789abcdef";
        report<<file<<"@0x"<<std::hex<<i<<'\t';
        for(size_t k=0;k<n&&bytes[k];++k)report<<hex[bytes[k]>>4]<<hex[bytes[k]&15];
        report<<'\n';
    };
    for(const auto& e:ptPkg.menus)log("SEIRE.EXE",e.off,game->cpu.ram+0x10000+e.off-0x800,e.slot);
    for(auto it=en.files.begin();it!=en.files.end();++it){
        auto name=it.key();
        if(!name.starts_with("S/")&&name!="SB.")continue;
        const auto& file=it.value();
        auto size=file.at(1).get<U>();
        auto data=en.read(file.at(0).get<U>(),(size+2047)/2048);
        auto& jp=module(false);
        require(jp.files.at(name)==file,"Disc layout mismatch");
        auto original=jp.read(file.at(0).get<U>(),(size+2047)/2048);
        require(size<=0x1f0000,"script too big");
        ptPatchedRanges.clear();
        auto ram=game->cpu.ram+0x10000;
        memset(ram,0,0x1f0000);
        memcpy(ram,data.data(),size);
        ptScanEnglishBlocks(*game);
        for(size_t i=0;i+12<=size;++i){
            auto p=reinterpret_cast<const B*>(data.data())+i;
            if(p[0]!=0xa2||p[1]>4)continue;
            auto n=word(p+4)&65535;
            auto q=reinterpret_cast<const B*>(original.data())+i;
            if(!n||n>2048||i+n+12>size||q[n+10]||q[n+11]!=10)continue;
            if(memcmp(q,p,2)||memcmp(q+4,p+4,2)||memchr(q+10,0,n))continue;
            if(memchr(p+10,0,n)==p+10)continue;
            require(!memcmp(ram+i,p,10)&&!memcmp(ram+i+10+n,p+10+n,2),"A2 header or trailer changed");
            log(name,i,ram+i+10,n);
        }
    }
    report.flush();
    require(bool(report),"Report write failed");
}
