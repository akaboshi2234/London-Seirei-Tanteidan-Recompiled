// Music player page (menu section "music"). Included inside struct App after
// artwork.inc, so it shares tr(), host(), sound, state and the style helpers.
    int musicVolume=80,musicRepeat=0,musicSelected=0,musicCurrent=-1;
    bool musicShuffle=false,musicPlaying=false,musicPaused=false,musicPumpAfter=false;
    double musicPos=0,musicDur=0,musicAccum=0;
    Uint64 musicTick=0;
    Str musicError;
    std::vector<ImVec2> trackPoints;

    static Str musicFmtTime(double sec){
        int s=int(std::floor(std::max(0.0,sec)+0.5));
        char b[32];snprintf(b,sizeof b,"%d:%02d",s/60,s%60);return b;
    }
    Str musicTrackTitle(const json& t,int index){
        if(t.contains("title")&&t["title"].is_string()&&!t["title"].get_ref<const Str&>().empty())
            return t["title"].get<Str>();
        char b[80];snprintf(b,sizeof b,"%s %02d",tr("musicTrack"),index+1);return b;
    }
    Str musicComposerLine(const json& t){
        Str out;
        if(t.contains("composers")&&t["composers"].is_array())
            for(auto& c:t["composers"]){if(!out.empty())out+=" · ";out+=c.get<Str>();}
        return out;
    }
    int musicTrackCount()const{
        if(!state.contains("music")||!state["music"].contains("tracks"))return 0;
        return int(state["music"]["tracks"].size());
    }
    void musicStore(){store();}
    void musicStop(bool silent=false){
        if(musicPlaying||musicPaused||musicCurrent>=0)
            host("musicStop","0",0,rgb.data(),pcm.data(),output);
        musicPlaying=false;musicPaused=false;musicCurrent=-1;
        musicPos=musicDur=musicAccum=0;musicTick=0;
        if(!silent&&sound)SDL_ClearAudioStream(sound);
    }
    bool musicPlayIndex(int index){
        const int n=musicTrackCount();
        if(index<0||index>=n){musicError=tr("musicBadTrack");return false;}
        const int rc=host("musicPlay",std::to_string(index).c_str(),0,rgb.data(),pcm.data(),output);
        if(rc<0){musicError=output;musicPlaying=false;musicPaused=false;return false;}
        musicCurrent=index;musicSelected=index;
        musicPlaying=true;musicPaused=false;musicError.clear();
        musicPos=0;musicAccum=0;musicTick=SDL_GetTicksNS();
        musicDur=state["music"]["tracks"][index].value("duration",0.0);
        if(sound)SDL_ClearAudioStream(sound);
        return true;
    }
    int musicNextIndex(int dir){
        const int n=musicTrackCount();
        if(n<=0)return -1;
        if(musicShuffle&&n>1){
            static std::mt19937 rng(static_cast<unsigned>(SDL_GetPerformanceCounter()^(Uint64(std::random_device{}())<<1)));
            std::uniform_int_distribution<int> d(0,n-1);
            int pick=musicCurrent;
            for(int tries=0;tries<24&&pick==musicCurrent;++tries)pick=d(rng);
            if(pick==musicCurrent)pick=(musicCurrent+1)%n;
            return pick;
        }
        int next=musicCurrent+dir;
        if(next>=n)next=0;
        if(next<0)next=n-1;
        return next;
    }
    void musicAdvance(){
        const int n=musicTrackCount();
        if(n<=0){musicStop(true);return;}
        if(musicRepeat==2){musicPlayIndex(musicCurrent);return;}
        if(!musicShuffle&&musicRepeat==0&&musicCurrent+1>=n){musicStop();return;}
        const int next=musicNextIndex(1);
        if(next<0||(next==musicCurrent&&n==1)){musicStop();return;}
        if(next==musicCurrent){musicPlayIndex(musicCurrent);return;}
        musicPlayIndex(next);
    }
    void musicToggle(){
        if(musicPlaying){
            musicPaused=!musicPaused;
            musicTick=SDL_GetTicksNS();musicAccum=0;
            if(sound)SDL_ClearAudioStream(sound);
            return;
        }
        if(musicCurrent>=0)musicPlayIndex(musicCurrent);
        else musicPlayIndex(musicSelected);
    }
    void musicPrevTrack(){
        if(musicPlaying&&musicPos>3.0){musicSeek(0);return;}
        const int i=musicNextIndex(-1);
        if(i>=0)musicPlayIndex(i);
    }
    void musicNextTrack(){
        const int i=musicNextIndex(1);
        if(i>=0)musicPlayIndex(i);
    }
    void musicSeek(double target){
        if(!musicPlaying)return;
        target=std::clamp(target,0.0,std::max(0.0,musicDur));
        if(host("musicSeek",std::to_string(target).c_str(),0,rgb.data(),pcm.data(),output)<0){
            musicError=output;return;
        }
        musicPos=target;musicAccum=0;
        if(sound)SDL_ClearAudioStream(sound);
    }
    void musicPump(){
        if(!musicPlaying||playing)return;
        const Uint64 now=SDL_GetTicksNS();
        if(!musicTick){musicTick=now;return;}
        double dt=double(now-musicTick)/1e9;
        musicTick=now;
        if(musicPaused)return;
        if(dt>0.25)dt=0.25;
        musicAccum+=dt*44100.0;
        while(musicAccum>=256.0){
            if(sound&&SDL_GetAudioStreamQueued(sound)>2940*8){musicAccum=0;break;}
            int frames=int(std::min<double>(735.0,musicAccum));
            if(frames<256)frames=256;
            const int n=host("musicMix",std::to_string(frames).c_str(),0,rgb.data(),pcm.data(),output);
            if(n<0){musicError=output;musicStop(true);return;}
            if(n<=0){musicAccum=0;break;}
            const float gain=musicVolume/100.f;
            for(int i=0;i<n*2;i++)pcm[i]=static_cast<short>(std::lround(pcm[i]*gain));
            if(sound)SDL_PutAudioStreamData(sound,pcm.data(),n*4);
            musicAccum-=n;
        }
        if(host("musicState","0",0,rgb.data(),pcm.data(),output)>=0){
            auto j=json::parse(output,nullptr,false);
            if(j.is_object()){
                musicPos=j.value("pos",musicPos);
                musicDur=j.value("dur",musicDur);
                if(j.value("ended",false)||musicPos>=musicDur+0.02)musicAdvance();
            }
        }
    }
    void musicPage(){
        auto& m=state["music"];
        const bool ready=m.value("ready",false);
        const ImVec4 gold{1,.77f,.44f,1};
        if(!musicError.empty()){
            TextColored(ImVec4(1,.62f,.5f,1),"%s",musicError.c_str());
        }
        if(!ready){
            TextWrapped("%s",tr("musicUnavailable"));
            const Str err=m.value("error",Str{});
            if(!err.empty())TextColored(ImVec4(1,.66f,.52f,1),"%s",err.c_str());
            Separator();
            BeginDisabled(state["busy"].get<bool>());
            if(Button((Str(tr("musicRetry"))+"##musicRetry").c_str(),{-1,40})){
                if(command("musicReload","rebuild"))notice=tr("musicRetryDone");
            }
            EndDisabled();
            TextWrapped("%s",tr("musicOptional"));
            return;
        }
        const auto& tracks=m["tracks"];
        const int n=int(tracks.size());
        musicSelected=std::clamp(musicSelected,0,std::max(0,n-1));
        const bool have=musicCurrent>=0&&musicCurrent<n;
        const int showIndex=have?musicCurrent:musicSelected;
        const auto& shownTrack=tracks[size_t(showIndex)];

        // ---- Now playing panel: dark green card, brass frame, disc ornament
        PushStyleColor(ImGuiCol_ChildBg,ImVec4(.055f,.135f,.108f,.96f));
        PushStyleColor(ImGuiCol_Border,ImVec4(.72f,.58f,.34f,.78f));
        PushStyleVar(ImGuiStyleVar_ChildRounding,8.f);
        PushStyleVar(ImGuiStyleVar_ChildBorderSize,1.4f);
        PushStyleVar(ImGuiStyleVar_WindowPadding,{14,10});
        BeginChild("##musicnow",{0,0},ImGuiChildFlags_AutoResizeY|ImGuiChildFlags_Borders|ImGuiChildFlags_AlwaysUseWindowPadding);
        {
            const auto wp=GetWindowPos();
            auto dl=GetWindowDrawList();
            const float cx=wp.x+40,cy=wp.y+44;
            dl->AddCircleFilled({cx,cy},26,IM_COL32(14,36,29,255),40);
            dl->AddCircle({cx,cy},26,IM_COL32(206,168,100,190),40,1.6f);
            dl->AddCircle({cx,cy},16,IM_COL32(206,168,100,95),36,1.1f);
            dl->AddCircleFilled({cx,cy},5,IM_COL32(240,196,118,255));
            dl->AddLine({cx+22,cy-25},{cx+22,cy-39},IM_COL32(240,196,118,255),2.0f);
            dl->AddCircleFilled({cx+18,cy-24},3.4f,IM_COL32(240,196,118,255),12);
            Dummy({58,48});
            SameLine();
            BeginGroup();
            PushTextWrapPos(0.0f);
            TextColored(gold,"%s",tr("musicNowPlaying"));
            PushFont(displayFont,20);
            const Str title=musicTrackTitle(shownTrack,showIndex);
            TextWrapped("%s",title.c_str());
            PopFont();
            const Str comp=musicComposerLine(shownTrack);
            TextWrapped("%s: %s",tr("musicComposer"),comp.c_str());
            PopTextWrapPos();
            EndGroup();
        }
        EndChild();
        PopStyleVar(3);
        PopStyleColor(2);
        Spacing();

        // ---- Transport, seek and settings (compact rows)
        PushStyleVar(ImGuiStyleVar_ItemSpacing,{10,6});
        PushStyleVar(ImGuiStyleVar_FramePadding,{8,4});
        {
            const float gap=GetStyle().ItemSpacing.x;
            const float bw=(GetContentRegionAvail().x-2*gap)/3.f;
            BeginDisabled(n==0);
            if(Button((Str(tr("musicPrev"))+"##musicPrev").c_str(),{bw,34}))musicPrevTrack();
            SameLine();
            const char* playKey=musicPlaying&&!musicPaused?"musicPause":"musicPlay";
            if(Button((Str(tr(playKey))+"##"+playKey).c_str(),{bw,34}))musicToggle();
            SameLine();
            if(Button((Str(tr("musicNext"))+"##musicNext").c_str(),{bw,34}))musicNextTrack();
            EndDisabled();
        }
        {
            const double dur=shownTrack.value("duration",0.0);
            const double curPos=std::clamp(have?musicPos:0.0,0.0,std::max(0.0,dur));
            const Str posStr=musicFmtTime(curPos),durStr=musicFmtTime(dur);
            const float tw=CalcTextSize("00:00").x;
            const float sw=std::max(60.f,GetContentRegionAvail().x-2*tw-20.f);
            TextDisabled("%s",posStr.c_str());
            SameLine(0,6);
            float pos=float(curPos);
            SetNextItemWidth(sw);
            BeginDisabled(n==0||!have||!musicPlaying);
            if(SliderFloat("##musicpos",&pos,0.f,float(std::max(0.01,dur)),"",ImGuiSliderFlags_AlwaysClamp))musicSeek(pos);
            EndDisabled();
            SameLine(0,6);
            TextDisabled("%s",durStr.c_str());
        }
        {
            const float labelW=std::max(86.f,CalcTextSize(tr("musicRepeatLabel")).x+12.f);
            TextUnformatted(tr("volume"));
            SameLine(labelW);
            SetNextItemWidth(-1);
            if(SliderInt("##musicvol",&musicVolume,0,100,"%d%%"))musicStore();
            const char* repeats[]={tr("musicRepeatOff"),tr("musicRepeatAll"),tr("musicRepeatOne")};
            TextUnformatted(tr("musicRepeatLabel"));
            SameLine(labelW);
            SetNextItemWidth(-1);
            if(Combo("##musicrepeat",&musicRepeat,repeats,3))musicStore();
            TextUnformatted(tr("musicShuffle"));
            SameLine(labelW);
            if(Checkbox("##musicshuffle",&musicShuffle))musicStore();
        }
        PopStyleVar(2);
        TextColored(gold,"%s",tr("musicPlaylist"));
        {
            ImFont* f0=GetFont();
            const float fs0=GetFontSize();
            const float wrapW0=GetContentRegionAvail().x;
            const float baseRowH=4.f+CalcTextSize("Faixa 01").y+1.f+(f0?f0->CalcTextSizeA(fs0-4.f,FLT_MAX,0.f,"Yukinori Kikuchi").y:fs0)+4.f;
            // Reserve the footnote block measured at its real wrapped height so
            // the whole page fits the window without an outer scrollbar.
            float footH=22.f;
            for(const char* key:{"musicTitlesNote","musicCreditsNote","musicPassNote","musicLocalNote"}){
                const char* txt=tr(key);
                footH+=(f0?f0->CalcTextSizeA(16.f,FLT_MAX,wrapW0,txt).y:18.f)+4.f;
            }
            const float avail=GetContentRegionAvail().y-footH-66.f;
            int visibleRows=int(std::floor((avail-14.f)/baseRowH));
            visibleRows=std::clamp(visibleRows,3,8);
            const float listH=float(visibleRows)*baseRowH+14.f;
            PushStyleColor(ImGuiCol_ChildBg,ImVec4(.045f,.1f,.083f,.72f));
            PushStyleColor(ImGuiCol_Border,ImVec4(.64f,.51f,.32f,.42f));
            PushStyleVar(ImGuiStyleVar_ChildRounding,6.f);
            PushStyleVar(ImGuiStyleVar_WindowPadding,{4,4});
            BeginChild("##musictracks",{0,listH},ImGuiChildFlags_Borders|ImGuiChildFlags_AlwaysUseWindowPadding);
            trackPoints.clear();
            trackPoints.reserve(size_t(n));
            const float wrapW=GetContentRegionAvail().x;
            for(int i=0;i<n;++i){
                const auto& t=tracks[size_t(i)];
                PushID(i);
                const Str title=musicTrackTitle(t,i);
                const Str comp=musicComposerLine(t);
                ImFont* f=GetFont();
                const float fontSz=GetFontSize();
                const float numW=30.f, pad=10.f, durW=CalcTextSize("00:00").x;
                const float textW=std::max(60.f,wrapW-numW-pad*2-durW-8.f);
                const ImVec2 titleSz=f?f->CalcTextSizeA(fontSz,FLT_MAX,textW,title.c_str()):CalcTextSize(title.c_str());
                const float compH=f?f->CalcTextSizeA(fontSz-4.f,FLT_MAX,textW,comp.c_str()).y:fontSz;
                const float rowH=4.f+titleSz.y+1.0f+std::max(fontSz-4.f,compH)+4.f;
                const bool sel=(i==musicSelected);
                if(Selectable("##row",sel,0,{wrapW,rowH})){musicSelected=i;musicPlayIndex(i);}
                const ImVec2 a=GetItemRectMin(),b=GetItemRectMax();
                auto dl=GetWindowDrawList();
                trackPoints.push_back({a.x+wrapW*0.5f,a.y+rowH*0.5f});
                const bool activeRow=(i==musicCurrent&&(musicPlaying||musicPaused));
                if(activeRow)dl->AddRectFilled({a.x,a.y+2},{a.x+3,b.y-2},IM_COL32(233,189,112,255));
                dl->PushClipRect({a.x,a.y},{b.x,b.y},true);
                char num[8];snprintf(num,sizeof num,"%02d",i+1);
                dl->AddText(ImVec2(a.x+pad,a.y+4),IM_COL32(205,174,124,225),num);
                const ImU32 titleCol=GetColorU32(sel?ImVec4(1,.95f,.82f,1):ImVec4(.98f,.93f,.81f,1));
                const ImVec2 titlePos(a.x+pad+numW,a.y+4);
                const ImVec2 compPos(a.x+pad+numW,a.y+4+titleSz.y+1.f);
                const ImVec2 durPos(b.x-pad-durW,a.y+4);
                if(f)dl->AddText(f,fontSz,titlePos,titleCol,title.c_str(),nullptr,textW);
                if(f)dl->AddText(f,fontSz-4.f,compPos,GetColorU32(ImGuiCol_TextDisabled),comp.c_str(),nullptr,textW);
                const Str durStr=musicFmtTime(t.value("duration",0.0));
                dl->AddText(durPos,GetColorU32(ImGuiCol_TextDisabled),durStr.c_str());
                if(activeRow){
                    const ImU32 hc=IM_COL32(233,189,112,255);
                    const float gy=compPos.y+fontSz*0.48f;
                    const float gx=b.x-pad-durW-16.f;
                    if(musicPaused){
                        dl->AddRectFilled({gx-6,gy-6},{gx-2,gy+6},hc);
                        dl->AddRectFilled({gx+2,gy-6},{gx+6,gy+6},hc);
                    }else{
                        dl->AddTriangleFilled({gx-5,gy-6},{gx-5,gy+6},{gx+6,gy},hc);
                    }
                }
                dl->PopClipRect();
                PopID();
            }
            EndChild();
            PopStyleVar(2);
            PopStyleColor(2);
        }
        // ---- Selected track facts + pending notices
        {
            const auto& t=tracks[size_t(musicSelected)];
            char line[512];
            const Str psf=t.value("psf",Str{});
            if(psf.empty())
                snprintf(line,sizeof line,"%s %d/%d  ·  SOUND.PAC #%d  ·  %d %s",
                    tr("musicTrack"),musicSelected+1,n,t.value("entry",0),t.value("note_ons",0),tr("musicNotes"));
            else
                snprintf(line,sizeof line,"%s %d/%d  ·  SOUND.PAC #%d  ·  %d %s  ·  %s",
                    tr("musicTrack"),musicSelected+1,n,t.value("entry",0),t.value("note_ons",0),tr("musicNotes"),psf.c_str());
            PushStyleVar(ImGuiStyleVar_ItemSpacing,{8,4});
            PushFont(nullptr,16.f);
            TextDisabled("%s",line);
            TextWrapped("%s",tr("musicTitlesNote"));
            TextWrapped("%s",tr("musicCreditsNote"));
            TextWrapped("%s",tr("musicPassNote"));
            TextWrapped("%s",tr("musicLocalNote"));
            PopFont();
            PopStyleVar();
        }
    }
    // Smoke coverage for the music page: playlist, click-to-play, real audio
    // nodes advancing, pause/resume, prev/next, shuffle, repeat-one, end-of-list
    // handling, long accented titles without clipping, and stopping music when
    // the game starts.
    void verifyMusic(){
        if(!state.contains("music")||!state["music"].value("ready",false))
            throw std::runtime_error("Music library not ready in smoke: "+state.value("music",json::object()).value("error",Str{}));
        const auto& m=state["music"];
        if(m.value("count",0)!=27||m["tracks"].size()!=27)throw std::runtime_error("Music track count in launcher");
        musicStop(true);
        musicSelected=0;musicShuffle=false;musicRepeat=0;
        page="music";
        menu();menu();
        if(trackPoints.size()!=27)throw std::runtime_error("Music playlist rows");
        if(trackPoints[0].x<=0||trackPoints[0].y<=0)throw std::runtime_error("Music row points");
        // Click a playlist row: pointer press+release like the menu() click helper.
        {
            const auto pt=trackPoints[1];
            auto& io=GetIO();
            io.AddMousePosEvent(pt.x,pt.y);
            io.AddMouseButtonEvent(0,true);
            menu();
            io.AddMousePosEvent(pt.x,pt.y);
            io.AddMouseButtonEvent(0,false);
            menu();
        }
        if(musicCurrent!=1||!musicPlaying||musicPaused)throw std::runtime_error("Music playlist click did not start track");
        if(musicDur<5.0)throw std::runtime_error("Music duration in launcher");
        // Let real time pass so the pump mixes audio into the SDL stream.
        for(int i=0;i<10;i++){SDL_Delay(25);menu();}
        const int queued1=sound?int(SDL_GetAudioStreamQueued(sound)):0;
        if(queued1<=0)throw std::runtime_error("Music produced no queued audio");
        if(musicPos<0.12)throw std::runtime_error("Music position did not advance: "+std::to_string(musicPos));
        // Pause holds the position; resume advances it.
        musicToggle();
        if(!musicPaused)throw std::runtime_error("Music pause");
        const double held=musicPos;
        for(int i=0;i<4;i++){SDL_Delay(20);menu();}
        if(std::abs(musicPos-held)>0.08)throw std::runtime_error("Music advanced while paused");
        musicToggle();
        if(musicPaused||!musicPlaying)throw std::runtime_error("Music resume");
        for(int i=0;i<5;i++){SDL_Delay(25);menu();}
        if(musicPos<=held)throw std::runtime_error("Music did not resume");
        // next / prev
        musicNextTrack();
        if(musicCurrent!=2)throw std::runtime_error("Music next");
        musicPrevTrack();
        if(musicCurrent!=1)throw std::runtime_error("Music prev");
        SDL_Delay(35);menu();
        musicPrevTrack(); // near start: returns to the previous track
        if(musicCurrent!=0)throw std::runtime_error("Music prev track");
        // Shuffle picks a different track
        musicShuffle=true;
        musicNextTrack();
        if(musicCurrent<0||musicCurrent==0)throw std::runtime_error("Music shuffle");
        musicShuffle=false;
        // Repeat one: seeking near the end restarts the same track
        if(!musicPlayIndex(26))throw std::runtime_error(musicError); // prologue cue 8.59 s
        musicSeek(musicDur-0.25);
        musicRepeat=2;
        for(int i=0;i<18&&musicRepeat==2;++i){SDL_Delay(35);menu();}
        if(musicCurrent!=26||!musicPlaying||musicPos>3.0)throw std::runtime_error("Music repeat one");
        // Repeat all wraps the last track to the first
        musicRepeat=1;
        musicSeek(musicDur-0.25);
        for(int i=0;i<18&&musicCurrent==26;++i){SDL_Delay(35);menu();}
        if(musicCurrent!=0||!musicPlaying)throw std::runtime_error("Music repeat all wrap");
        // Repeat off stops at the end of the last track
        musicRepeat=0;
        if(!musicPlayIndex(26))throw std::runtime_error(musicError);
        musicSeek(musicDur-0.25);
        for(int i=0;i<20&&musicPlaying;++i){SDL_Delay(35);menu();}
        if(musicPlaying||musicCurrent!=-1)throw std::runtime_error("Music end of list");
        // Screenshots for review (normal and a long accented title).
        if(!musicPlayIndex(2))throw std::runtime_error(musicError);
        SDL_Delay(30);
        GetIO().AddMousePosEvent(0,0);
        menu();
        snap("generated/ui-music.bmp");
        {
            auto saved=state["music"]["tracks"][0]["title"];
            state["music"]["tracks"][0]["title"]="Uma melodia longuíssima de teste — Aventura na Londres vitoriana com acentuação, travessão e parênteses (continuação do subtítulo)";
            if(!musicPlayIndex(0))throw std::runtime_error(musicError);
            SDL_Delay(25);menu();
            snap("generated/ui-music-long.bmp");
            state["music"]["tracks"][0]["title"]=saved;
            musicSelected=0;
        }
        // Starting the game stops the music so the two never overlap.
        if(!start(false,0))throw std::runtime_error("Music smoke start: "+error);
        if(musicPlaying||musicPaused||musicCurrent!=-1)throw std::runtime_error("Music kept playing into the game");
        if(musicStateRaw().find("\"loaded\":false")==Str::npos)
            throw std::runtime_error("Host still has a music player while playing");
        command("stop");
        playing=false;page="home";
        musicStop(true);
        notice.clear();error.clear();
        std::cout<<"PASS music page: 27 rows, click-to-play, real PCM queued, pause/resume, prev/next, shuffle, repeat, long title\n";
    }
    Str musicStateRaw(){
        if(host("musicState","0",0,rgb.data(),pcm.data(),output)<0)return "";
        return output;
    }
    void snap(const char* name){
        auto surf=SDL_RenderReadPixels(renderer,nullptr);
        if(!surf)return;
        SDL_SaveBMP(surf,name);
        SDL_DestroySurface(surf);
    }
