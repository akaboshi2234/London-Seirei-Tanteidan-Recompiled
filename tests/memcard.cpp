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

    // ------------------------------------------------ card/save formats & backup
    // Keep the original card and sentinel save/autosave files: importing,
    // formatting and single-save conversions must never touch them.
    const fs::path keep=root/"keep-card.mcd";
    fs::remove(keep);
    require(call("cardExport","0|"+utf(keep))==0,"cardExport keep");
    S keepBytes=readFile(keep);
    fs::create_directories(root/"autosave");
    writeFile(root/"autosave"/"quick.lstr",S("AUTOSAVE"));
    writeFile(root/"quick.lstr",S("MANUAL"));
    const S autoBefore=readFile(root/"autosave"/"quick.lstr");
    const S manualBefore=readFile(root/"quick.lstr");

    auto mcsSave=[&](const S& name,const S& title,U blocks)->S{
        U size=blocks*MemCardHle::BLOCK;
        S bytes(0x80+size,'\0');
        auto w32=[&](size_t o,U v){for(int i=0;i<4;i++)bytes[o+i]=char(v>>(8*i));};
        w32(0,0x51);w32(4,size);
        bytes[8]=char(0xff);bytes[9]=char(0xff);
        memcpy(bytes.data()+10,name.data(),std::min<size_t>(20,name.size()));
        unsigned char x=0;
        for(int i=0;i<0x7f;i++)x^=(unsigned char)bytes[i];
        bytes[0x7f]=char(x);
        for(size_t i=0;i<size;i++)bytes[0x80+i]=char((i*41+7)&0xff);
        bytes[0x80]='S';bytes[0x81]='C';bytes[0x82]=char(0x11);bytes[0x83]=char(blocks);
        memcpy(bytes.data()+0x84,title.data(),std::min<size_t>(0x40,title.size()));
        return bytes;
    };
    const fs::path bak=root/"memcards"/"card1.mcd.bak";

    // Backup before formatting and before importing another card/GME.
    fs::remove(bak);
    require(call("cardFormat","0")==0,"format with backup");
    require(fs::exists(bak)&&readFile(bak)==keepBytes,"format kept a .bak copy of the old card");
    require(call("cardImport","0|"+utf(keep))==0,"restore card from raw");
    S bakBytes=readFile(bak);
    require(bakBytes.size()==size_t(MemCardHle::IMAGE)&&
            bakBytes[0]=='M'&&bakBytes[1]=='C'&&
            MemCardHle::frameOk((const B*)bakBytes.data()),
        "import kept a formatted .bak copy before overwriting");

    // GME (DexDrive) = 0F40h header + the 128 KiB card image.
    const fs::path gme=root/"card.gme";
    fs::remove(gme);
    require(call("cardExport","0|"+utf(gme))==0,"GME export");
    S gmeBytes=readFile(gme);
    require(gmeBytes.size()==size_t(0xF40)+MemCardHle::IMAGE,"GME size");
    require(S(gmeBytes.data(),12)==S("123-456-STD\0",12),"GME signature");
    require(gmeBytes.substr(0xF40)==readFile(cardFile),"GME embeds the exact card image");
    require(call("cardFormat","0")==0&&call("cardImport","0|"+utf(gme))==0,"GME import");
    state=info();
    require(state["cards"][0]["files"].size()==7&&state["cards"][0].value("free",-1)==1,
        "GME restores the card");
    fs::path badGme=root/"bad-card.gme";
    writeFile(badGme,S(size_t(0xF40)+MemCardHle::IMAGE,'x'));
    S cardBefore=readFile(cardFile);
    require(call("cardImport","0|"+utf(badGme))<0,"bad GME rejected");
    require(readFile(cardFile)==cardBefore,"failed GME leaves card untouched");
    std::cout<<"PASS card .gme export/import and backup before overwrite\n";

    // Export one multi-block save as MCS (directory frame + blocks) and PSV
    // (0x84 header + blocks); bytes must match the card payload.
    const fs::path mcsOut=root/"save.mcs",psvOut=root/"save.psv";
    fs::remove(mcsOut);fs::remove(psvOut);
    require(call("cardExportSave","0|"+saveName+"|"+utf(mcsOut))==0,"MCS export");
    require(call("cardExportSave","0|"+saveName+"|"+utf(psvOut))==0,"PSV export");
    S mcsBytes=readFile(mcsOut),psvBytes=readFile(psvOut);
    require(mcsBytes.size()==0x80+0x4000,"MCS size (dir frame + 2 blocks)");
    require(MemCardHle::frameOk((const B*)mcsBytes.data())&&
            MemCardHle::rd32((const B*)mcsBytes.data())==0x51&&
            MemCardHle::rd32((const B*)mcsBytes.data()+4)==0x4000&&
            mcsBytes.substr(10,20).starts_with(saveName)&&
            mcsBytes.substr(0x80)==payload,"MCS directory frame and blocks");
    require(psvBytes.size()==0x84+0x4000,"PSV size (header + 2 blocks)");
    const B* ph=(const B*)psvBytes.data();
    require(ph[0]==0&&ph[1]=='V'&&ph[2]=='S'&&ph[3]=='P'&&
            MemCardHle::rd32(ph+0x38)==0x14&&MemCardHle::rd32(ph+0x3c)==1&&
            MemCardHle::rd32(ph+0x40)==0x4000&&MemCardHle::rd32(ph+0x44)==0x84,
        "PSV header fields");
    require(S((const char*)ph+0x64,saveName.size())==saveName,"PSV identifier");
    require(psvBytes.substr(0x84)==payload,"PSV data blocks");
    require(call("cardExportSave","0|"+saveName+"|"+utf(root/"save.gme"))<0,
        "single-save export rejects GME");
    std::cout<<"PASS per-save .mcs/.psv export with directory CRC and headers\n";

    // Reimport MCS into a blank card and load it through the BIOS file calls.
    require(call("cardFormat","0")==0,"format before MCS import");
    require(call("cardImport","0|"+utf(mcsOut))==0,"MCS import");
    state=info();
    require(state["cards"][0].value("free",-1)==13&&
            state["cards"][0]["files"].size()==1&&
            state["cards"][0]["files"][0].value("name","")==saveName&&
            state["cards"][0]["files"][0].value("blocks",0)==2&&
            state["cards"][0]["files"][0].value("title","")=="London Test Save",
        "MCS imported as a two-block save with title");
    memCards.configure(root);
    U mfd=memCards.openFile("bu00:"+saveName,0x8001u,noop);
    require(mfd>=2,"open imported MCS save through BIOS");
    for(U pos=0;pos<payload.size();pos+=MemCardHle::SECTOR)
        require(memCards.readWriteFile(cpu,mfd,0x50000+pos,MemCardHle::SECTOR,false,noop)==0,
            "BIOS read imported MCS");
    memCards.clearQueued();
    require(memCards.closeFile(mfd)==mfd,"close imported MCS");
    require(memcmp(cpu.ram+0x50000,payload.data(),payload.size())==0,
        "MCS round-trip loads identical save bytes in the game BIOS");
    require(call("cardImport","0|"+utf(mcsOut))<0,"duplicate MCS name rejected");

    // PSV reimport into a blank card, same BIOS load.
    require(call("cardFormat","0")==0,"format before PSV import");
    require(call("cardImport","0|"+utf(psvOut))==0,"PSV import");
    memCards.configure(root);
    U pfd=memCards.openFile("bu00:"+saveName,0x8001u,noop);
    require(pfd>=2,"open imported PSV save through BIOS");
    for(U pos=0;pos<payload.size();pos+=MemCardHle::SECTOR)
        require(memCards.readWriteFile(cpu,pfd,0x60000+pos,MemCardHle::SECTOR,false,noop)==0,
            "BIOS read imported PSV");
    memCards.clearQueued();
    require(memCards.closeFile(pfd)==pfd,"close imported PSV");
    require(memcmp(cpu.ram+0x60000,payload.data(),payload.size())==0,
        "PSV round-trip loads identical save bytes in the game BIOS");
    std::cout<<"PASS .mcs/.psv import and BIOS save/load round-trip\n";

    // Importing a second single save keeps the first one and backs up the card;
    // existing manual/autosave files are untouched.
    S beforeSecond=readFile(cardFile);
    S second=mcsSave("BISLPS-01787TWO","Second Save",1);
    fs::path secondPath=root/"second.mcs";
    writeFile(secondPath,second);
    require(call("cardImport","0|"+utf(secondPath))==0,"second single save import");
    state=info();
    require(state["cards"][0]["files"].size()==2&&state["cards"][0].value("free",-1)==12,
        "single-save import preserves existing saves");
    require(readFile(bak)==beforeSecond,"single-save import kept a .bak copy");
    require(readFile(root/"autosave"/"quick.lstr")==autoBefore&&
            readFile(root/"quick.lstr")==manualBefore,
        "card operations preserve manual saves and autosave");
    require(memCards.eraseFile("bu00:"+saveName,noop)==1,"erase imported save");
    std::cout<<"PASS single-save import preserves saves/autosave and creates backup\n";

    // Validation: CRC/directory/chain on cards and header/size/CRC on saves.
    S corrupt=keepBytes;
    corrupt[0x80+0x7f]=char(corrupt[0x80+0x7f]^1);
    fs::path badCard=root/"bad-card.mcd";
    writeFile(badCard,corrupt);
    cardBefore=readFile(cardFile);
    require(call("cardImport","0|"+utf(badCard))<0&&
            S(out.data()).find("CRC")!=S::npos,"corrupted directory CRC rejected");
    require(readFile(cardFile)==cardBefore,"corrupted card CRC leaves card untouched");
    corrupt=keepBytes;
    // Point the first in-use directory entry to itself and fix its CRC:
    // CRC passes but the chain is invalid (self-loop/two blocks required).
    {
        B* f=(B*)corrupt.data()+0x80;
        if(MemCardHle::rd32(f)==0x51){
            f[8]=0;f[9]=0;
            MemCardHle::seal(f);
        }
    }
    writeFile(badCard,corrupt);
    require(call("cardImport","0|"+utf(badCard))<0,"self-referencing chain rejected");

    S badMcs=mcsBytes;
    badMcs[0x7f]=char(badMcs[0x7f]^1);
    fs::path badSave=root/"bad.mcs";
    writeFile(badSave,badMcs);
    require(call("cardImport","0|"+utf(badSave))<0&&
            S(out.data()).find("CRC")!=S::npos,"MCS CRC mismatch rejected");
    badMcs=mcsBytes;
    badMcs.pop_back();
    writeFile(badSave,badMcs);
    require(call("cardImport","0|"+utf(badSave))<0,"truncated MCS rejected");
    S badPsv=psvBytes;
    badPsv[0x3c]=char(2);
    fs::path badPsvPath=root/"bad.psv";
    writeFile(badPsvPath,badPsv);
    require(call("cardImport","0|"+utf(badPsvPath))<0,"PS2/non-PS1 PSV rejected");
    badPsv=psvBytes;
    badPsv.pop_back();
    writeFile(badPsvPath,badPsv);
    require(call("cardImport","0|"+utf(badPsvPath))<0,"truncated PSV rejected");
    badPsv=psvBytes;
    badPsv[0x40]=char(1);
    writeFile(badPsvPath,badPsv);
    require(call("cardImport","0|"+utf(badPsvPath))<0,"PSV size mismatch rejected");
    require(call("cardImport","0|"+utf(root/"not-a-save.txt"))<0,"unsupported format rejected");
    std::cout<<"PASS card/save CRC, chain, size and header validation\n";

    // Restore the original card and confirm everything is back.
    require(call("cardImport","0|"+utf(keep))==0,"restore original card");
    require(readFile(cardFile)==keepBytes,"original card bytes restored");
    state=info();
    require(state["cards"][0]["files"].size()==7&&state["cards"][0].value("free",-1)==1,
        "original saves preserved after format/import tests");
    for(auto& p:{keep,gme,badGme,mcsOut,psvOut,secondPath,badCard,badSave,badPsvPath})
        fs::remove(p);
    std::cout<<"PASS full card/save format matrix with original saves intact\n";
    return 0;
}
