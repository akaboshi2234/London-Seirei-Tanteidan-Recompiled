// Deterministic battle-speed checks against real battle save fixtures.
//
// The fixtures are private (created from the player's own disc) and live
// outside the repository, like other local gameplay fixtures:
//
//   LONDON_TEST_ROOT=/path/to/profile  (with qa_states/<fixture>/quick.lstr)
//
// Build and run from the prepared play directory (the same layout as
// tools/dev/test_battle.cpp):
//   c++ -Wno-deprecated-declarations -std=c++20 -O2 -Ivendor \
//       -Ivendor/imgui -Ivendor/imgui/backends \
//       tools/dev/test_battle_speed.cpp \
//       build-linux/CMakeFiles/LondonRecompiled.dir/{src/launcher/*.o,vendor/imgui/*.o,vendor/imgui/backends/*.o} \
//       -lSDL3 -o build-linux/play/test_battle_speed
//   cd build-linux/play
//   SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy \
//       LONDON_TEST_ROOT=... ./test_battle_speed check en p24_battle
//
// What `check` verifies:
//  1. Option parsing: faithful defaults (normal, no autobattle), every valid
//     value, and invalid fallback.
//  2. Music clock: 300 displayed battle frames with no input at Normal, 2x,
//     4x and Instant emit bit-identical PCM (735 stereo frames per displayed
//     frame) while the emulated game frames advance 1x/2x/4x/up-to-16x. The
//     background music therefore keeps its exact speed and pitch.
//  3. Battle progression: autobattle finishes the same real battle in about
//     1x, 1/2, 1/4 and at most 1/8 of the displayed frames, with the same
//     party/outcome state and no stuck battle.
//
// `japanify <src-state-dir> <dst-root>` re-signs an existing battle fixture
// for the Japanese edition (meta english=false) so the same checks run on the
// Japanese module: `check ja <fixture>` against the new LONDON_TEST_ROOT.
#define main london_main
#include "../../host.cpp"
#undef main
extern "C" int launch(Host,int){return 0;}

struct RunResult{
    int frames=0,battleFrames=0,exitFrame=-1,startMode=-1,finalMode=-1;
    unsigned long long gameFrames=0,samples=0;
    double wallMs=0;
    S pcmHash,outcome;
};
static long long msNow(){
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}
static S outcomeState(){
    S s;
    for(int i=0;i<4;i++){
        const B* r=game->cpu.ram+0xb5ac0+200*i;
        char b[80];
        snprintf(b,sizeof b,"%d:%d:%d:%d:%d;",i,int(word(r+30)>>16),
            int(r[4]|(r[5]<<8)),int(r[6]|(r[7]<<8)),int(r[28]));
        s+=b;
    }
    const B* e=game->cpu.ram+0xb5d18;
    char b[48];snprintf(b,sizeof b,"enemy:%d",int((short)(e[30]|(e[31]<<8))));
    s+=b;
    return s;
}
static RunResult runBattle(const S& fixture,int speed,bool autoOn,int maxFrames){
    RunResult rr;
    resetBattleState();
    {
        auto candidate=std::make_unique<Game>(requested);
        Slot sl{root/"qa_states"/fixture,false};
        candidate->load(sl);
        game=std::move(candidate);
        replayChapter=-1;
    }
    applyGameplayOptions(J{{"battleSpeed",speed},{"autobattle",autoOn}});
    resetBattleState();
    std::vector<B> rgb(230400,0);
    std::array<short,1470> pcm{};
    std::vector<char> out(65536);
    rr.startMode=game->modeValue();
    picosha2::hash256_one_by_one pcmHasher;
    bool wasBattle=rr.startMode==6;
    const long long start=msNow();
    for(int f=0;f<maxFrames;f++){
        const int rc=dispatch("playTick","320",0,rgb.data(),pcm.data(),out.data());
        require(rc>=0,out.data());
        const int mode=game->modeValue();
        if(mode==6){wasBattle=true;rr.battleFrames++;}
        pcmHasher.process((const unsigned char*)pcm.data(),(const unsigned char*)pcm.data()+2940);
        rr.samples+=735;
        rr.frames=f+1;
        if(wasBattle&&mode!=6){rr.exitFrame=f+1;break;}
    }
    rr.wallMs=double(msNow()-start);
    rr.finalMode=game->modeValue();
    rr.gameFrames=battleKeyFrame;
    pcmHasher.finish();
    rr.pcmHash=picosha2::get_hash_hex_string(pcmHasher);
    rr.outcome=outcomeState();
    applyGameplayOptions(J::object());
    resetBattleState();
    return rr;
}
static void checkEdition(const S& fixture){
    applyGameplayOptions(J::object());
    require(battleSpeedOption==0&&!autoBattleOption,"Faithful default options");
    for(int s=0;s<=3;++s){
        applyGameplayOptions(J{{"battleSpeed",s},{"autobattle",s%2==0}});
        require(battleSpeedOption==s&&autoBattleOption==(s%2==0),"Battle speed option value");
    }
    applyGameplayOptions(J{{"battleSpeed",9},{"autobattle","yes"}});
    require(battleSpeedOption==0&&!autoBattleOption,"Invalid battle speed fallback");
    std::cout<<"PASS options: defaults, 0..3 and invalid fallback\n";

    // 1. Music / sound clock is untouched: the PCM stream of an idle real
    // battle depends only on the number of displayed frames, never on the
    // battle-speed multiplier.
    constexpr int musicFrames=300;
    RunResult idle[4];
    for(int s=0;s<=3;s++){
        idle[s]=runBattle(fixture,s,false,musicFrames);
        require(idle[s].frames==musicFrames&&idle[s].startMode==6,"Idle battle fixture");
        require(idle[s].samples==(unsigned long long)musicFrames*735,"Audio tick length");
    }
    for(int s=1;s<=3;s++){
        require(idle[s].pcmHash==idle[0].pcmHash,
            S("PCM differs at speed ")+std::to_string(s)+" ("+idle[s].pcmHash+") vs normal ("+idle[0].pcmHash+")");
    }
    require(idle[0].gameFrames==musicFrames&&idle[2].gameFrames==(unsigned long long)musicFrames*4,
        "Game frames did not advance with battle speed");
    std::cout<<"PASS music clock: "<<musicFrames<<" displayed frames, PCM "
             <<idle[0].pcmHash.substr(0,16)<<"... identical at Normal/2x/4x/Instant, "
             <<idle[0].samples<<" stereo samples (735/frame)\n";

    // 2. Real battle progression with autobattle at every speed.
    RunResult autoRun[4];
    for(int s=0;s<=3;s++){
        autoRun[s]=runBattle(fixture,s,true,20000);
        require(autoRun[s].exitFrame>0&&autoRun[s].finalMode!=6,
            S("Battle did not finish at speed ")+std::to_string(s));
        require(autoRun[s].outcome==autoRun[0].outcome,
            S("Battle outcome differs at speed ")+std::to_string(s));
    }
    const int n=autoRun[0].exitFrame;
    auto near=[&](int got,int want){return std::abs(got-want)<=2;};
    require(near(autoRun[1].exitFrame,n/2),"2x battle frames");
    require(near(autoRun[2].exitFrame,n/4),"4x battle frames");
    require(autoRun[3].exitFrame<=n/8,"Instant battle frames");
    std::cout<<"PASS battle speed: autobattle frames Normal="<<n
             <<" 2x="<<autoRun[1].exitFrame<<" 4x="<<autoRun[2].exitFrame
             <<" Instant="<<autoRun[3].exitFrame<<" (same outcome)\n";
}
int main(int argc,char** argv){
    try{
        if(argc<2){
            std::cerr<<"usage: test_battle_speed <check en|pt-BR|ja> <fixture>\n"
                       "       test_battle_speed japanify <src-state-dir> <dst-root>\n";
            return 2;
        }
        const S mode=argv[1];
        smoke=true; fullDiscVerify=false; setup();
        std::vector<char> out(65536);
        auto op=[&](const S& action,const S& arg=""){
            const int rc=dispatch(action.c_str(),arg.c_str(),0,nullptr,nullptr,out.data());
            require(rc>=0,S(action)+": "+out.data());
        };
        if(mode=="japanify"){
            require(argc>=4,"japanify needs source state dir and destination root");
            Slot sl{fs::path(argv[2]),false};
            const S payload=sl.verified(fs::path(argv[2])/"quick.lstr");
            const size_t metaLen=payload.size()-magic.size()-sizeof(Cpu);
            S meta=payload.substr(magic.size(),metaLen);
            const size_t pos=meta.find("\"english\":true");
            require(pos!=S::npos,"Save is not an English-edition fixture");
            meta.replace(pos,14,"\"english\":false");
            const S np=magic+meta+payload.substr(magic.size()+metaLen);
            const S data=np+mac(sl.key(),np);
            const fs::path dst=fs::path(argv[3])/"qa_states"/fs::path(argv[2]).filename();
            fs::create_directories(dst);
            writeFile(dst/"quick.lstr",data);
            writeFile(dst/"profile.key",sl.key());
            std::cout<<"PASS japanify: wrote "<<dst.string()<<"\n";
            return 0;
        }
        require(mode=="check"&&argc>=4,"check needs edition and fixture");
        const S edition=argv[2];
        require(edition=="en"||edition=="pt-BR"||edition=="ja","edition must be en, pt-BR or ja");
        if(edition=="pt-BR")require(!ptLines.empty(),"pt-BR package missing");
        op("edition",edition);
        checkEdition(argv[3]);
        return 0;
    }catch(const std::exception& e){
        std::cerr<<"FAIL "<<e.what()<<"\n";
        return 1;
    }
}
