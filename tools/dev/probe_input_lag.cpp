// Input latency probe: drives the real launcher App loop headless (SDL dummy
// video/audio) with SDL's virtual gamepad, a synthetic keyboard state or
// pushed key events, injects the press inside the frame wait (a real press
// arrives while the loop sleeps, not at the poll boundary) and reports, per
// press:
//
//   apply  - first playTick whose controls mask carries the button
//   visual - first frame whose 320x240 output differs from the pre-press frame
//   ticks  - press frame -> apply frame -> visual frame
//   ms     - press -> poll, press -> tick end, press -> visible, present return
//
// It also reports loop period, event pump, tick and present time, and a
// uniform-arrival estimate (a press at any point of the frame cycle, sampled
// at the next poll, shown with that frame's present). PROBE_MENU=1 measures
// the launcher menu instead: a key event (PROBE_TIMER=1 pushes it from an SDL
// timer while the loop is already waiting) or the virtual gamepad moves the
// ImGui focus; the frame that drains the event and the frame that changes the
// focused widget are timed.
//
// Run with --smoke so host.cpp main uses the test profile / LONDON_TEST_ROOT.
// PROBE_SCENE=auto|slot4|new (default new), PROBE_EDITION=en|pt-BR|ja,
// PROBE_BUTTON=<SDL_GamepadButton index> (default 1 = east),
// PROBE_DEVICE=gamepad|keyboard (gameplay) or key|pad (menu),
// PROBE_FRAMES, PROBE_PRESS_AT, PROBE_PRESS_EVERY, PROBE_PRESSES, PROBE_HOLD,
// PROBE_PHASE=0..100 (% of the remaining wait before the press),
// PROBE_LOW_LATENCY=0|1 (override the option),
// PROBE_MODEL_VSYNC=0|1 (present blocks until the next 60 Hz vblank),
// PROBE_TIMER=1 (menu key arrives during the wait), PROBE_WINDOW=WxH,
// PROBE_DEBUG=1 (menu ImGui navigation trace).
// Build: swap launcher.cpp.o for this object next to host.cpp.o and the ImGui
// objects (see docs/INPUT-LATENCY.md).
#define launch shipped_launcher_launch
#include "../../src/launcher/launcher.cpp"
#undef launch
#include <iomanip>
#include <cstring>

static double ms(uint64_t a,uint64_t b){return double(int64_t(b-a))/1e6;}
static std::vector<double> sorted(std::vector<double> v){std::sort(v.begin(),v.end());return v;}
static double pct(const std::vector<double>& v,double q){
    return v.empty()?0.0:v[std::min(v.size()-1,size_t(q*double(v.size()-1)))];
}
static double mean(const std::vector<double>& v){double s=0;for(double x:v)s+=x;return v.empty()?0.0:s/v.size();}
static int envInt(const char* name,int def){const char* v=getenv(name);return v&&*v?std::atoi(v):def;}
static const char* envStr(const char* name,const char* def){const char* v=getenv(name);return v&&*v?v:def;}
// Menu timer press: a real key arrival while the loop is already waiting.
static std::atomic<uint64_t> timerPressTs{0};
static SDL_Event timerKeyEvent{};
static Uint32 SDLCALL timerKeyDown(void*,SDL_TimerID,Uint32){
    SDL_PushEvent(&timerKeyEvent);
    timerPressTs.store(SDL_GetTicksNS());
    return 0;
}

struct Hist{std::vector<double> v;void add(double x){v.push_back(x);}double mean()const{return ::mean(v);}
    double p50()const{return pct(sorted(v),0.5);}double p95()const{return pct(sorted(v),0.95);}
    double min()const{return v.empty()?0.0:sorted(v).front();}double max()const{return v.empty()?0.0:sorted(v).back();}};

extern "C" int launch(Host host,int){
    try{
        App app{host};
        // A hidden window never has focus; allow the virtual pad to update.
        SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS,"1");
        if(!SDL_Init(SDL_INIT_VIDEO|SDL_INIT_AUDIO|SDL_INIT_GAMEPAD))throw std::runtime_error(SDL_GetError());
        app.init(true);
        if(const char* ed=getenv("PROBE_EDITION"))if(*ed&&!app.command("edition",ed))
            throw std::runtime_error(app.error);
        if(const char* ll=getenv("PROBE_LOW_LATENCY"))if(*ll)app.lowLatency=std::atoi(ll)!=0;
        if(const char* ws=getenv("PROBE_WINDOW")){
            int w=0,h=0;
            if(std::sscanf(ws,"%dx%d",&w,&h)==2&&w>0&&h>0)SDL_SetWindowSize(app.win,w,h);
        }
        SDL_VirtualJoystickDesc desc;
        SDL_INIT_INTERFACE(&desc);
        desc.type=SDL_JOYSTICK_TYPE_GAMEPAD;
        desc.naxes=SDL_GAMEPAD_AXIS_COUNT;
        desc.nbuttons=SDL_GAMEPAD_BUTTON_COUNT;
        desc.name="Input lag probe";
        if(SDL_AttachVirtualJoystick(&desc)==0)throw std::runtime_error(SDL_GetError());
        app.events();
        if(!app.pad)throw std::runtime_error("Virtual gamepad not opened");
        auto stick=SDL_GetGamepadJoystick(app.pad);
        const bool menuMode=envInt("PROBE_MENU",0)!=0;
        const bool modelVsync=envInt("PROBE_MODEL_VSYNC",0)!=0;
        Str device(envStr("PROBE_DEVICE",menuMode?"key":"gamepad"));
        if(menuMode){
            // Slot 4 is loaded first when available so the launcher owns a
            // real profile, then the session is dropped back to the home page.
            app.start(true,4);
            app.playing=false;app.page="home";app.lastPage.clear();
        }else{
            const Str scene(envStr("PROBE_SCENE","new"));
            const bool load=scene=="slot4"||scene=="auto";
            if(!(load?app.start(true,scene=="slot4"?4:0):app.start(false,0)))throw std::runtime_error(app.error);
        }
        const int frames=envInt("PROBE_FRAMES",menuMode?200:260);
        const int pressAt=envInt("PROBE_PRESS_AT",menuMode?40:90);
        const int pressEvery=envInt("PROBE_PRESS_EVERY",menuMode?30:40);
        const int pressesWanted=envInt("PROBE_PRESSES",menuMode?5:4);
        const int hold=envInt("PROBE_HOLD",1);
        const int phase=envInt("PROBE_PHASE",50);
        const int button=envInt("PROBE_BUTTON",SDL_GAMEPAD_BUTTON_EAST);
        int mask=0,keyIndex=-1;
        for(int i=0;i<App::actionCount;i++)if(app.buttons[i]==button){mask|=App::masks[i];keyIndex=i;}
        if(!mask)throw std::runtime_error("Unmapped gamepad button");
        const bool keyboard=!menuMode&&device=="keyboard";
        const Str edition=menuMode?"menu":app.state.value("portuguese",false)?"pt-BR":
                          app.state.value("english",false)?"en":"ja";
        std::cout<<std::fixed<<std::setprecision(3)
                 <<"probe: mode="<<(menuMode?"menu":keyboard?"keyboard":"gamepad")
                 <<" frames="<<frames<<" press_at="<<pressAt<<" every="<<pressEvery<<" hold="<<hold
                 <<" button="<<button<<" mask="<<mask<<" low_latency="<<(app.lowLatency?1:0)
                 <<" model_vsync="<<(modelVsync?1:0)<<" phase="<<phase<<"%"
                 <<" edition="<<edition<<"\n";
        App::FrameClock clock;clock.reset();
        bool early=false;
        std::array<unsigned char,230400> base{};
        Hist periodH,pumpH,tickH,presentH,pollH,endH,visibleH,applyTicks,visualTicks,displayH,eventsH,menuH,frameRespH,menuRespH,wakeH;
        int presses=0,applied=0,visible=0,missed=0;
        int pressIter=-1,applyIter=-1,visualIter=-1,releaseAt=-1,nextPress=pressAt,inputFrame=-1;
        uint64_t pressTs=0,tickStartTs=0;
        std::vector<uint64_t> framePoll,frameDisplay;
        std::vector<char> framePlaying;
        bool down=false;
        ImGuiID navPrev=0;
        uint64_t displayNext=0;
        for(int n=0;n<frames;n++){
            const uint64_t frameStart=SDL_GetTicksNS();
            uint64_t menuDone=0;
            const bool inputQueued=menuMode&&pressIter>=0&&SDL_HasEvents(SDL_EVENT_FIRST,SDL_EVENT_LAST);
            app.events();
            const uint64_t polled=SDL_GetTicksNS();
            eventsH.add(ms(frameStart,polled));
            if(inputQueued&&!SDL_HasEvents(SDL_EVENT_FIRST,SDL_EVENT_LAST)&&pressIter>=0&&inputFrame<0){
                inputFrame=n;
                frameRespH.add(ms(pressTs,frameStart));
                menuRespH.add(ms(pressTs,polled));
            }
            SDL_SetRenderDrawColor(app.renderer,0,0,0,255);
            SDL_RenderClear(app.renderer);
            int controls=0;
            bool appliedThisFrame=false;
            if(app.playing){
                controls=app.input();
                tickStartTs=SDL_GetTicksNS();
                app.frame(0);
                tickH.add(ms(tickStartTs,SDL_GetTicksNS()));
                pumpH.add(ms(frameStart,tickStartTs));
                if(pressIter>=0&&applyIter<0&&(controls&mask)){
                    applyIter=n;applied++;
                    appliedThisFrame=true;
                    applyTicks.add(double(n-pressIter-1));
                    pollH.add(ms(pressTs,polled));
                    endH.add(ms(pressTs,SDL_GetTicksNS()));
                }
            }else{
                const uint64_t m0=SDL_GetTicksNS();
                app.menu();
                menuDone=SDL_GetTicksNS();
                menuH.add(ms(m0,menuDone));
            }
            bool changed=false;
            if(menuMode){
                // The launcher UI reacts by moving keyboard/gamepad focus to
                // the next widget; the focused item id changes in that frame.
                const ImGuiID navNow=GetCurrentContext()->NavId;
                if(navPrev&&navNow!=navPrev)changed=true;
                navPrev=navNow;
                if(envInt("PROBE_DEBUG",0)&&pressIter>=0)
                    std::cout<<"  dbg n="<<n<<" nav="<<navNow<<" just="<<GetCurrentContext()->NavJustMovedToId
                             <<" navactive="<<GetIO().NavActive<<" navvisible="<<GetIO().NavVisible<<"\n";
            }
            if(pressIter>=0&&visualIter<0){
                if(menuMode){
                    if(changed){
                        visualIter=n;visible++;
                        visualTicks.add(double(n-pressIter));
                    }
                }
                else if(memcmp(base.data(),app.rgb.data(),base.size())!=0){
                    visualIter=n;visible++;
                    visualTicks.add(double(n-pressIter));
                    if(n>applyIter)std::cout<<"  visual arrived "<<(n-applyIter)<<" tick(s) after apply\n";
                }
            }
            const uint64_t presentCall=SDL_GetTicksNS();
            uint64_t presentReturn;
            if(modelVsync){
                // Model a 60 Hz display: swap blocks until the next vblank and
                // the frame is scanned out at that vblank.
                if(displayNext<=presentCall)displayNext=frameStart+App::FrameClock::tick;
                while(displayNext<presentCall)displayNext+=App::FrameClock::tick;
                SDL_DelayPrecise(displayNext-presentCall);
                SDL_RenderPresent(app.renderer);
                presentReturn=SDL_GetTicksNS();
                displayNext+=App::FrameClock::tick;
            }else{
                SDL_RenderPresent(app.renderer);
                presentReturn=SDL_GetTicksNS();
            }
            presentH.add(ms(presentCall,presentReturn));
            framePoll.push_back(frameStart);
            frameDisplay.push_back(presentReturn);
            framePlaying.push_back(app.playing?1:0);
            if(appliedThisFrame)displayH.add(ms(pressTs,presentReturn));
            clock.observe(frameStart,presentCall,presentReturn);
            // Release / resolve the press.
            if(down&&releaseAt>=0&&n>=releaseAt){
                if(menuMode&&device=="pad"){
                    SDL_SetJoystickVirtualButton(stick,SDL_GAMEPAD_BUTTON_DPAD_DOWN,false);
                    SDL_UpdateJoysticks();
                }else if(menuMode){
                    SDL_Event up{};up.type=SDL_EVENT_KEY_UP;up.key.windowID=SDL_GetWindowID(app.win);
                    up.key.scancode=SDL_SCANCODE_DOWN;up.key.key=SDLK_DOWN;up.key.down=false;
                    SDL_PushEvent(&up);
                }else if(keyboard){
                    const_cast<bool*>(SDL_GetKeyboardState(nullptr))[app.keys[keyIndex]]=false;
                }else{
                    SDL_SetJoystickVirtualButton(stick,SDL_GamepadButton(button),false);
                    SDL_UpdateJoysticks();
                }
                down=false;
            }
            if(pressIter>=0&&(visualIter>=0||n>=pressIter+60)){
                if(visualIter>=0)visibleH.add(ms(pressTs,presentReturn));
                else missed++;
                presses++;pressIter=-1;applyIter=-1;visualIter=-1;
                nextPress=n+pressEvery;
            }
            // Pacing, mirroring App::run with the same FrameClock.
            const uint64_t period=(app.playing||!app.eco)?App::FrameClock::tick:App::FrameClock::idle;
            const bool allowLate=app.lowLatency&&app.playing&&modelVsync&&clock.late;
            const uint64_t deadline=clock.frameDeadline(presentReturn,period,allowLate,early);
            early=false;
            auto inject=[&](){
                base=app.rgb;
                pressIter=n;applyIter=-1;visualIter=-1;inputFrame=-1;releaseAt=n+hold;
                if(menuMode&&device=="pad"){
                    SDL_SetJoystickVirtualButton(stick,SDL_GAMEPAD_BUTTON_DPAD_DOWN,true);
                    SDL_UpdateJoysticks();
                }else if(menuMode){
                    SDL_Event ev{};ev.type=SDL_EVENT_KEY_DOWN;ev.key.windowID=SDL_GetWindowID(app.win);
                    ev.key.scancode=SDL_SCANCODE_DOWN;ev.key.key=SDLK_DOWN;ev.key.down=true;
                    SDL_PushEvent(&ev);
                }else if(keyboard){
                    const_cast<bool*>(SDL_GetKeyboardState(nullptr))[app.keys[keyIndex]]=true;
                }else{
                    SDL_SetJoystickVirtualButton(stick,SDL_GamepadButton(button),true);
                    SDL_UpdateJoysticks();
                }
                pressTs=SDL_GetTicksNS();
                down=true;
                std::cout<<"press n="<<n<<" waited_ms="<<ms(frameStart,pressTs)
                         <<" until_slot_ms="<<(deadline>pressTs?ms(pressTs,deadline):0.0)<<"\n";
            };
            const bool wantPress=pressIter<0&&!down&&presses<pressesWanted&&n>=nextPress;
            const bool timerPress=wantPress&&menuMode&&device!="pad"&&envInt("PROBE_TIMER",0)!=0;
            if(deadline>presentReturn){
                const uint64_t now=SDL_GetTicksNS();
                if(timerPress){
                    // The key event arrives from an SDL timer while the loop is
                    // already inside the wait: this is the real wake latency.
                    base=app.rgb;
                    pressIter=n;applyIter=-1;visualIter=-1;inputFrame=-1;releaseAt=n+hold;
                    timerKeyEvent={};
                    timerKeyEvent.type=SDL_EVENT_KEY_DOWN;
                    timerKeyEvent.key.windowID=SDL_GetWindowID(app.win);
                    timerKeyEvent.key.scancode=SDL_SCANCODE_DOWN;timerKeyEvent.key.key=SDLK_DOWN;
                    timerKeyEvent.key.down=true;
                    timerPressTs.store(0);
                    const uint64_t part=(deadline-now)*uint64_t(phase)/100;
                    const Uint32 delayMs=Uint32(std::max<uint64_t>(1,(part+500000)/1000000));
                    SDL_AddTimer(delayMs,timerKeyDown,nullptr);
                    down=true;
                    uint64_t woke;
                    if(app.lowLatency&&!app.playing){
                        early=App::FrameClock::waitInput(deadline);
                        woke=SDL_GetTicksNS();
                    }else{
                        SDL_DelayPrecise(deadline-now);
                        woke=SDL_GetTicksNS();
                    }
                    pressTs=timerPressTs.load()?timerPressTs.load():woke;
                    wakeH.add(ms(pressTs,woke));
                    std::cout<<"press n="<<n<<" (timer +"<<delayMs<<"ms) woke_early="<<(early?1:0)
                             <<" wake_ms="<<ms(pressTs,woke)<<std::endl;
                    if(!timerPressTs.load()){ // wait too short for the timer: drop
                        pressIter=-1;down=false;early=false;
                    }
                }else if(wantPress){
                    // Sleep into the idle wait, press, then resume the wait.
                    const uint64_t part=(deadline-now)*uint64_t(phase)/100;
                    if(part)SDL_DelayPrecise(part);
                    inject();
                    if(app.lowLatency&&!app.playing)early=App::FrameClock::waitInput(deadline);
                    else{
                        const uint64_t left=SDL_GetTicksNS();
                        if(deadline>left)SDL_DelayPrecise(deadline-left);
                    }
                }else if(app.lowLatency&&!app.playing){
                    early=App::FrameClock::waitInput(deadline);
                }else{
                    SDL_DelayPrecise(deadline-now);
                }
            }else if(wantPress){
                inject();
            }
            periodH.add(ms(frameStart,std::max(frameStart,deadline)));
            if(presses>=pressesWanted&&pressIter<0)break;
        }
        // Uniform press timing: a press arrives at any point of the cycle; it
        // is sampled at the next poll and shown with that frame. Need two
        // consecutive gameplay frames with a sane interval (after warm-up).
        std::vector<double> uniformMean,uniformMax;
        for(size_t k=41;k<framePoll.size();k++){
            if(!framePlaying[k]||!framePlaying[k-1])continue;
            const int64_t interval=int64_t(framePoll[k]-framePoll[k-1]);
            const int64_t gap=int64_t(frameDisplay[k]-framePoll[k]);
            if(interval<=0||interval>60000000ll||gap<0)continue;
            uniformMean.push_back((double(gap)+double(interval)/2.0)/1e6);
            uniformMax.push_back((double(gap)+double(interval))/1e6);
        }
        auto us=sorted(uniformMean);
        std::cout<<"summary: presses="<<presses<<" applied="<<applied<<" visible="<<visible<<" no_visible="<<missed
                 <<" loop_ms mean="<<periodH.mean()<<" p50="<<periodH.p50()<<" p95="<<periodH.p95()<<"\n";
        std::cout<<"  uniform_press_to_display_ms (any arrival, sampled next poll) mean="
                 <<mean(us)<<" p50="<<pct(us,0.5)<<" max="<<(us.empty()?0.0:us.back())
                 <<" worst_case="<<(uniformMax.empty()?0.0:*std::max_element(uniformMax.begin(),uniformMax.end()))<<"\n";
        std::cout<<"  tick_ms mean="<<tickH.mean()<<" p95="<<tickH.p95()<<" max="<<tickH.max()
                 <<" pump_ms mean="<<pumpH.mean()<<" p95="<<pumpH.p95()
                 <<" present_ms mean="<<presentH.mean()<<" p95="<<presentH.p95()
                 <<" events_ms mean="<<eventsH.mean()<<" p95="<<eventsH.p95()
                 <<" menu_ms mean="<<menuH.mean()<<" p95="<<menuH.p95()<<"\n";
        if(!menuMode)std::cout<<"  press_to_poll_ms mean="<<pollH.mean()<<" p50="<<pollH.p50()<<" max="<<pollH.max()
                 <<" press_to_tick_end_ms mean="<<endH.mean()<<" p50="<<endH.p50()<<" max="<<endH.max()<<"\n";
        if(!menuMode)std::cout<<"  press_to_present_ms (frame with controls applied on screen) mean="<<displayH.mean()
                 <<" p50="<<displayH.p50()<<" max="<<displayH.max()<<"\n";
        if(applyTicks.v.size())std::cout<<"  skipped_ticks (press->apply): mean="<<applyTicks.mean()<<" max="<<applyTicks.max()<<"\n";
        else if(!menuMode)std::cout<<"  skipped_ticks: n/a (no press applied)\n";
        std::cout<<"  press_to_visible_ms mean="<<visibleH.mean()<<" p50="<<visibleH.p50()<<" max="<<visibleH.max()
                 <<"  visible_frame_delta mean="<<visualTicks.mean()<<" max="<<visualTicks.max()<<"\n";
        if(menuMode)std::cout<<"  press_to_input_frame_ms (wait wake, event drained) mean="<<frameRespH.mean()<<" p50="<<frameRespH.p50()
                 <<" max="<<frameRespH.max()<<"  press_to_event_ms mean="<<menuRespH.mean()<<" max="<<menuRespH.max()<<"\n";
        if(wakeH.v.size())std::cout<<"  timer_wake_ms (key arrives during wait) mean="<<wakeH.mean()
                 <<" p50="<<wakeH.p50()<<" max="<<wakeH.max()<<"\n";
        return 0;
    }catch(const std::exception& e){
        std::cerr<<"ERROR: "<<e.what()<<"\n";
        return 1;
    }
}
