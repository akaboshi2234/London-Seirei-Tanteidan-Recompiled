// Standalone Linux integration test for the PS1 memory card used by the
// game's own Save/Load menu (BIOS "bu" file device HLE and host management).
// Build against a completed build-linux tree and run from a disposable staging
// directory with an isolated LONDON_TEST_ROOT containing disc.iso, like
// tests/save_progress.cpp.
#include <string_view>
#define main london_main
#include "../host.cpp"
#undef main
extern "C" int launch(Host,int){return 0;}
int main(){
    smoke=true;
    setup();
    require(SDL_getenv("LONDON_TEST_ROOT") && root==fs::path(SDL_getenv("LONDON_TEST_ROOT")),
        "Isolated test root required");
    // Deterministic reruns: start without cards, with memory-card mode default.
    fs::remove_all(root/"memcards");
    if(fs::exists(root/"launcher.json")){
        J saved=readJson(root/"launcher.json");
        for(const char* key:{"memoryCard","memoryCard2","memoryCardFile1","memoryCardFile2"})saved.erase(key);
        writeFile(root/"launcher.json",saved.dump());
    }
    memCards.configure(root);
    std::vector<char> out(65536);
    std::vector<B> rgb(230400);
    short pcm[1470];
    auto call=[&](const char* op,const S& arg="0"){
        return dispatch(op,arg.c_str(),0,rgb.data(),pcm,out.data());
    };
    auto info=[&](){
        require(call("cardInfo")==0,"cardInfo");
        return J::parse(out.data());
    };
    auto noop=[](U,U){};

    // Blank card: a real 128 KiB image, formatted directory and all blocks free.
    J state=info();
    require(state.value("enabled",false)&&!state.value("slot2",true),"memory card defaults");
    require(state.contains("cards")&&state["cards"].size()==2,"two card slots reported");
    auto& first=state["cards"][0];
    require(first.value("present",false)&&first.value("formatted",false)&&
            first.value("free",-1)==15&&first["files"].empty(),
        "formatted blank card with 15 free blocks");
    require(!state["cards"][1].value("present",true),"second card off by default");
    fs::path cardFile=root/"memcards"/"card1.mcd";
    require(fs::exists(cardFile)&&fs::file_size(cardFile)==MemCardHle::IMAGE,
        "card image created in profile");
    S blank=readFile(cardFile);
    require(blank[0]=='M'&&blank[1]=='C',"MC header signature");
    for(int i=0;i<36;i++){
        const B* frame=(const B*)blank.data()+size_t(i)*0x80;
        require(MemCardHle::xorFrame(frame)==frame[0x7f],"formatted frame CRC");
        if(i>=1&&i<=15)require(MemCardHle::rd32(frame)==0xa0,"formatted free directory entry");
        if(i>=16)require(MemCardHle::rd32(frame)==0xffffffffu,"formatted broken-sector marker");
    }
    std::cout<<"PASS memory card blank image, CRC directory and profile file\n";

    // Write a two-block save through the same BIOS file calls the game makes:
    // create with MODE_CREATE, async 128-byte sector writes, close. The first
    // bytes carry the standard SC block header with a title for the launcher.
    static Cpu cpu;
    const S saveName="BISLPS-01787TEST";
    S payload(MemCardHle::BLOCK*2,'\0');
    payload[0]='S';payload[1]='C';payload[2]=char(0x13);payload[3]=char(2);
    memcpy(payload.data()+4,"London Test Save",16);
    for(size_t i=0x80;i<payload.size();i++)payload[i]=char((i*37+11)&0xff);
    U saveAddr=0x10000;
    memcpy(cpu.ram+saveAddr,payload.data(),payload.size());
    U mode=0x8001u|MemCardHle::MODE_CREATE|(2u<<16);
    U fd=memCards.openFile("bu00:"+saveName,mode,noop);
    require(fd>=2&&fd<16,"create two-block save file");
    for(U pos=0;pos<payload.size();pos+=MemCardHle::SECTOR)
        require(memCards.readWriteFile(cpu,fd,saveAddr+pos,MemCardHle::SECTOR,true,noop)==0,
            "async sector write accepted");
    memCards.clearQueued();
    require(memCards.closeFile(fd)==fd,"close save file");
    state=info();
    auto& card=state["cards"][0];
    require(card.value("free",-1)==13&&card["files"].size()==1,"two blocks used, 13 free");
    auto& file=card["files"][0];
    require(file.value("name","")==saveName&&file.value("size",0)==0x4000&&
            file.value("blocks",0)==2,"directory entry size, chain and blocks");
    require(file.value("title","")=="London Test Save","save title decoded from SC header");
    S image=readFile(cardFile);
    const B* dir0=(const B*)image.data()+0x80;
    const B* dir1=(const B*)image.data()+0x100;
    require(MemCardHle::rd32(dir0)==0x51&&MemCardHle::rd32(dir1)==0x53&&
            MemCardHle::rd16(dir0+8)==1&&MemCardHle::rd16(dir1+8)==0xffff,
        "directory chain states and next pointers");
    require(memcmp(image.data()+0x2000,payload.data(),0x2000)==0 &&
            memcmp(image.data()+0x4000,payload.data()+0x2000,0x2000)==0,
        "payload written to card data blocks");
    require(memCards.eraseFile("bu00:"+saveName,noop)==1 &&
            memCards.undeleteFile("bu00:"+saveName,noop)==1,
        "erase and undelete restore a save");
    state=info();
    require(state["cards"][0]["files"].size()==1&&state["cards"][0].value("free",-1)==13,
        "undelete restored directory entry");
    std::cout<<"PASS memory card HLE create, sector writes, directory chain and CRC\n";

    // Reload the image from disk (fresh runtime state) and read the bytes back.
    memCards.configure(root);
    U rfd=memCards.openFile("bu00:"+saveName,0x8001u,noop);
    require(rfd>=2,"reopen saved file after reload");
    for(U pos=0;pos<payload.size();pos+=MemCardHle::SECTOR)
        require(memCards.readWriteFile(cpu,rfd,0x40000+pos,MemCardHle::SECTOR,false,noop)==0,
            "async sector read accepted");
    memCards.clearQueued();
    require(memCards.closeFile(rfd)==rfd,"close read file");
    require(memcmp(cpu.ram+0x40000,payload.data(),payload.size())==0,
        "save bytes survive runtime reload");
    std::cout<<"PASS memory card save bytes persist and reload from .mcd\n";

    // Launcher switches persist in launcher.json: off hides the card, on
    // reloads the existing save, and the second card is independent.
    J settings=J::object();
    settings["memoryCard"]=false;
    require(call("settings",settings.dump())==0,"disable memory card mode");
    state=info();
    require(!state["cards"][0].value("present",true)&&state["cards"][0]["files"].empty(),
        "disabled memory card mode hides the card");
    require(state["cards"][0].value("free",-1)==0,"disabled card reports no free blocks");
    settings["memoryCard"]=true;
    settings["memoryCard2"]=true;
    require(call("settings",settings.dump())==0,"enable both memory cards");
    state=info();
    require(state["cards"][0].value("present",false)&&
            state["cards"][0].value("formatted",false)&&
            state["cards"][0].value("free",-1)==13&&state["cards"][0]["files"].size()==1,
        "re-enabled card reloads the saved game");
    require(state["cards"][1].value("present",false)&&
            state["cards"][1].value("formatted",false)&&
            state["cards"][1].value("free",-1)==15&&state["cards"][1]["files"].empty(),
        "second card formatted independently");
    require(fs::exists(root/"memcards"/"card2.mcd"),"second card image created");
    settings["memoryCard2"]=false;
    call("settings",settings.dump());
    state=info();
    require(!state["cards"][1].value("present",true)&&state["cards"][0]["files"].size()==1,
        "turning card 2 off keeps card 1 intact");
    std::cout<<"PASS memory card mode switches, second card and persistence\n";

    // Capacity: six more two-block saves leave one block; a 2-block save is
    // rejected with "insufficient blocks" while a 1-block save still fits.
    for(int n=0;n<6;n++){
        S name="BISLUS-00000"+std::to_string(n)+"CARD";
        U f=memCards.openFile("bu00:"+name,0x8001u|MemCardHle::MODE_CREATE|(2u<<16),noop);
        require(f>=2,"two-block save allocation "+std::to_string(n));
        require(memCards.closeFile(f)==f,"close allocated save");
    }
    state=info();
    require(state["cards"][0].value("free",-1)==1&&state["cards"][0]["files"].size()==7,
        "seven saves leave one free block");
    U full=memCards.openFile("bu00:BISLPS-01787FULL",0x8001u|MemCardHle::MODE_CREATE|(2u<<16),noop);
    require(full==0xffffffffu&&memCards.lastError==0x1c,"full card rejects a two-block save");
    U one=memCards.openFile("bu00:BISLPS-01787ONE",0x8001u|MemCardHle::MODE_CREATE|(1u<<16),noop);
    require(one>=2,"one-block save fits in the last block");
    require(memCards.closeFile(one)==one,"close one-block save");
    state=info();
    require(state["cards"][0].value("free",-1)==0&&state["cards"][0]["files"].size()==8,
        "card full with eight saves");
    U dupe=memCards.openFile("bu00:BISLPS-01787ONE",0x8001u|MemCardHle::MODE_CREATE|(1u<<16),noop);
    require(dupe==0xffffffffu&&memCards.lastError==0x11,"duplicate file name rejected");
    require(memCards.eraseFile("bu00:BISLPS-01787ONE",noop)==1,"erase one-block save");
    state=info();
    require(state["cards"][0].value("free",-1)==1&&state["cards"][0]["files"].size()==7,
        "erased block counted as free again");
    require(memCards.renameFile("bu00:"+saveName,"bu00:BISLPS-01787NEW",noop)==1,"rename save");
    state=info();
    bool renamed=false;
    for(auto& f:state["cards"][0]["files"])if(f.value("name","")=="BISLPS-01787NEW")renamed=true;
    require(renamed,"renamed save listed under new name");
    require(memCards.renameFile("bu00:BISLPS-01787NEW","bu00:"+saveName,noop)==1,"rename save back");
    std::cout<<"PASS memory card capacity, free blocks, duplicate, erase and rename\n";

    // Launcher host management: export/format/import round-trip and corrupt
    // images rejected without touching the current card.
    fs::path exported=root/"memcard-export-test.mcd";
    fs::remove(exported);
    require(call("cardExport","0|"+utf(exported))==0,"host cardExport");
    require(fs::file_size(exported)==MemCardHle::IMAGE&&readFile(exported)==readFile(cardFile),
        "exported image matches the card file");
    require(call("cardFormat","0")==0,"host cardFormat");
    state=info();
    require(state["cards"][0].value("free",-1)==15&&state["cards"][0]["files"].empty(),
        "format clears directory");
    require(call("cardImport","0|"+utf(exported))==0,"host cardImport");
    state=info();
    require(state["cards"][0].value("free",-1)==1&&state["cards"][0]["files"].size()==7,
        "imported image restores cards and saves");
    require(readFile(cardFile)==readFile(exported),"import writes the exact image");
    fs::path bad=root/"bad-card.mcd";
    writeFile(bad,S(0x100,'x'));
    require(call("cardImport","0|"+utf(bad))<0&&S(out.data()).find("128")!=S::npos,
        "import rejects a file that is not 128 KiB");
    writeFile(bad,S(MemCardHle::IMAGE,'\0'));
    require(call("cardImport","0|"+utf(bad))<0,"import rejects an image without MC header");
    require(readFile(cardFile)==readFile(exported),"failed import leaves the card untouched");
    require(call("cardFormat","2")<0,"invalid card slot rejected");
    require(call("cardExport","0")<0,"export requires a slot and path");
    require(call("cardImport","0|"+utf(root/"missing-card.mcd"))<0,"missing import file rejected");
    fs::remove(exported);
    fs::remove(bad);
    std::cout<<"PASS memory card export, format, import and corrupt image rejection\n";
    return 0;
}
