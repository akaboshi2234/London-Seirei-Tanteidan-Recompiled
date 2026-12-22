// Standalone Linux integration test for automatic saves and chapter replay.
// Build against a completed build-linux tree and run from a disposable staging
// directory containing generated/, libprogram*.so, translations/, locales/,
// original.iso and an isolated LONDON_TEST_ROOT with disc.iso.
#include <string_view>
#define main london_main
#include "../host.cpp"
#undef main
extern "C" int launch(Host,int){return 0;}
int main(){
    smoke=true;
    setup();
    require(SDL_getenv("LONDON_TEST_ROOT") && root==fs::path(SDL_getenv("LONDON_TEST_ROOT")),"Isolated test root required");
    require(slots.size()==7 && slots[0].dir==root/"autosave" && slots[1].dir==root/"" && slots[2].dir==root/"reserve",
        "Separate automatic slot before legacy slots");
    std::vector<char> out(65536);
    std::vector<B> rgb(230400);
    short pcm[1470];
    auto call=[&](const char* op,const char* arg="0",U keys=0){return dispatch(op,arg,keys,rgb.data(),pcm,out.data());};
    // Slot::main() is macro-renamed by the #define main london_main above.
    auto fileOf=[](const Slot& s){return s.dir/"quick.lstr";};
    require(call("new")==0,"new");
    require(call("save")<0 && !slots.front().exists(),"automatic slot must be read-only");
    for(const char* bad:{"0","00","","-1","x","7","99999999"})
        require(call("save",bad)<0,"invalid or automatic save slot accepted: "+S(bad));
    require(!slots.front().exists(),"rejected saves must not create files");
    require(call("preview","0")<0,"empty autosave has no preview");
    require(call("save","1")==0 && slots[1].exists(),"legacy manual slot");
    std::cout<<"PASS separate automatic slot and manual save guard\n";

    auto& m=game->cpu;
    // Execute the area-load and battle-end instructions once to verify the
    // module exports the matching progress events to the host.
    m.pc=0x8002d5e4;m.next=m.pc+4;m.pending=0;m.r[29]=0x801fff00;
    require(game->run(1)==7,"area hook instruction");
    require((module(game->english).takeEvents()&1u)==1u,"area event export");
    m.pc=0x80014cb0;m.next=m.pc+4;m.pending=0;m.r[1]=0x800b0000;
    require(game->run(1)==7,"battle hook instruction");
    require((module(game->english).takeEvents()&2u)==2u,"battle event export");
    require(word(m.ram+0xaa85c)==0,"battle end instruction clears mode");
    std::cout<<"PASS module progress events\n";

    auto frame=[&](unsigned events=0){game->advanceProgress(events);};
    m.ram[0xab2f8]=0;
    put(m.at(0xaa840),0);put(m.at(0xaa85c),1);m.ram[0xaa60b]=0;
    m.ram[0xba71a]=3;m.ram[0xba71b]=0;
    frame();frame();
    require(chapterSlot(0).exists(),"chapter 0 start snapshot");
    require(!unlockedChapters.contains(0),"chapter 0 not unlocked before completion");
    require(!slots[0].exists(),"no autosave at startup");
    require(call("replay","0")<0,"locked chapter must not replay");
    std::cout<<"PASS chapter start snapshot, no startup autosave, locked replay guard\n";

    m.ram[0xba71a]=5;m.ram[0xba71b]=0;
    frame(1u); // area warp event
    require(slots[0].exists(),"area autosave");
    S first=readFile(fileOf(slots[0]));
    require(call("preview")==0,"autosave thumbnail");
    frame();frame();
    require(readFile(fileOf(slots[0]))==first,"no repeated autosave");
    require(!fs::exists(slots[0].previous()),"no duplicate autosave");
    put(m.at(0xaa85c),0);m.ram[0xaa60b]=255;
    m.ram[0xba71a]=6;m.ram[0xba71b]=0;
    frame(1u);
    require(readFile(fileOf(slots[0]))==first,"fade guard on area autosave");
    put(m.at(0xaa85c),1);m.ram[0xaa60b]=0;
    frame();
    require(readFile(fileOf(slots[0]))!=first,"autosave after fade completes");
    std::cout<<"PASS area autosave, fade guard, no repeat, preview\n";

    // Manual slots 1..6 are independent from the automatic save: saving them
    // never changes slot 0, and the automatic slot refuses manual saves.
    S autoBefore=readFile(fileOf(slots[0]));
    std::vector<S> manualBytes(7);
    for(int i=1;i<=6;i++){
        require(call("save",std::to_string(i).c_str())==0 && slots[i].exists(),
            "manual save slot "+std::to_string(i));
        manualBytes[i]=readFile(fileOf(slots[i]));
        require(readFile(fileOf(slots[0]))==autoBefore,"manual save touched the automatic slot");
    }
    for(const char* bad:{"0","00"})
        require(call("save",bad)<0 && readFile(fileOf(slots[0]))==autoBefore,
            "automatic slot accepted manual overwrite");
    std::cout<<"PASS manual slots 1-6 do not touch the automatic slot\n";

    put(m.at(0xaa85c),6);
    frame();
    S beforeBattle=readFile(fileOf(slots[0]));
    put(m.at(0xaa85c),0); // value stored by the battle-end hook instruction
    frame(2u);
    require(readFile(fileOf(slots[0]))!=beforeBattle,"battle autosave");
    for(int i=1;i<=6;i++)
        require(readFile(fileOf(slots[i]))==manualBytes[i],"autosave touched manual slot "+std::to_string(i));
    S autoAfterBattle=readFile(fileOf(slots[0]));
    require(call("save","0")<0 && readFile(fileOf(slots[0]))==autoAfterBattle,
        "automatic slot accepted overwrite after battle autosave");
    std::cout<<"PASS battle end autosave stays in the automatic slot\n";

    put(m.at(0xaa840),1);put(m.at(0xaa85c),7);m.ram[0xaa60b]=0;
    frame();
    require(unlockedChapters.contains(0),"chapter 0 unlocked on advancing");
    require(!chapterSlot(1).exists(),"chapter 1 snapshot waits for stable field");
    put(m.at(0xaa85c),1);
    frame();
    require(chapterSlot(1).exists(),"chapter 1 start snapshot");
    require(readJson(root/"chapters.json").at("unlocked").size()==1,"unlock persisted");
    unlockedChapters.clear();loadChapters();
    require(unlockedChapters.contains(0),"unlock reloaded from disk");
    std::cout<<"PASS chapter completion unlock and persistence\n";

    put(m.at(0xaa85c),1);m.ram[0xaa60b]=0;put(m.at(0xaa840),1);
    m.ram[0xab2f8]=2;
    frame();
    S preReplayCpu((const char*)&game->cpu,sizeof(Cpu));
    S mainBefore=readFile(fileOf(slots[0]));
    S chapter0Before=readFile(fileOf(chapterSlot(0)));
    S chapter1Before=readFile(fileOf(chapterSlot(1)));
    require(call("replay","0")==0,"replay unlocked chapter");
    require(replayChapter==0,"replay flag set");
    S snapshot=chapterSlot(0).verified(fileOf(chapterSlot(0)));
    std::string_view snapCpu(snapshot.data()+snapshot.size()-sizeof(Cpu),sizeof(Cpu));
    require(!memcmp(snapCpu.data(),&game->cpu,sizeof(Cpu)),"replay restores exact chapter start state");
    require(hasCampaignBackup(),"active main campaign preserved before replay");
    // Arm tracking on the restored chapter start, then change area during replay.
    frame();
    game->cpu.ram[0xba71a]=7;game->cpu.ram[0xba71b]=0;
    frame(1u);
    require(fs::exists(fileOf(replaySlot())),"replay has its own autosave");
    require(readFile(fileOf(slots[0]))==mainBefore,"main autosave untouched by replay");
    require(readFile(fileOf(chapterSlot(0)))==chapter0Before,"chapter 0 snapshot untouched by replay");
    require(readFile(fileOf(chapterSlot(1)))==chapter1Before,"later chapter snapshot untouched by replay");
    require(call("resumeCampaign")==0,"resume main campaign");
    require(replayChapter==-1 && !hasCampaignBackup(),"replay ended and backup consumed");
    require(!memcmp(preReplayCpu.data(),&game->cpu,sizeof(Cpu)),"main campaign progress restored");
    std::cout<<"PASS replay snapshot exactness, isolated autosave, main campaign protected\n";

    // Chapter indices are 0..19: 0 is the Prologue and 19 is the last chapter.
    require(kChapterCount==20,"twenty chapter indices");
    auto& tail=game->cpu;
    put(tail.at(0xaa840),19);put(tail.at(0xaa85c),1);tail.ram[0xaa60b]=0;
    frame();frame();
    require(chapterSlot(19).exists(),"last chapter start snapshot");
    require(!unlockedChapters.contains(19),"last chapter locked before completion");
    require(call("replay","19")<0,"locked last chapter must not replay");
    put(tail.at(0xaa85c),10);
    frame();
    require(unlockedChapters.contains(19),"last chapter unlocked on completion");
    unlockedChapters.clear();loadChapters();
    require(unlockedChapters.contains(0)&&unlockedChapters.contains(19),"first and last unlock persisted");
    put(tail.at(0xaa85c),1);
    frame();
    require(call("replay","19")==0,"replay unlocked last chapter");
    require(replayChapter==19,"replay flag set for last chapter");
    require(call("resumeCampaign")==0,"resume main campaign after last chapter");
    require(call("replay","20")<0,"chapter index 20 must be rejected");
    require(call("replay","-1")<0,"negative chapter index must be rejected");
    std::cout<<"PASS Prologue index 0 and last chapter 19 snapshot, unlock and replay\n";

    // The automatic slot can be loaded through the same command as manual slots.
    S autoPayload=slots[0].verified(fileOf(slots[0]));
    std::string_view autoCpu(autoPayload.data()+autoPayload.size()-sizeof(Cpu),sizeof(Cpu));
    S autoFile=readFile(fileOf(slots[0]));
    S manualFile=readFile(fileOf(slots[1]));
    require(call("load","0")==0 && game && !memcmp(&game->cpu,autoCpu.data(),sizeof(Cpu)),
        "automatic slot must load");
    require(readFile(fileOf(slots[0]))==autoFile && readFile(fileOf(slots[1]))==manualFile,
        "loading the automatic slot must not rewrite saves");
    std::cout<<"PASS automatic slot loads without touching manual saves\n";
    return 0;
}
