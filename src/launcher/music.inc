// Music player page (menu section "music"). Included inside struct App after
// artwork.inc, so it shares tr(), host(), sound, state and the style helpers.
    int musicVolume=80,musicRepeat=0,musicSelected=0,musicCurrent=-1;
    bool musicShuffle=false,musicPlaying=false,musicPaused=false,musicPumpAfter=false;
    double musicPos=0,musicDur=0,musicAccum=0;
    Uint64 musicTick=0;
    Str musicError;
    std::vector<ImVec2> trackPoints;
    // Local download/export ("Baixar"): host.cpp renders WAV files into a
    // folder picked by the player; this page only polls progress and shows it.
    json musicExportState=json::object();
    Uint64 musicExportPolled=0;
    bool musicConfirmOpen=false,musicConfirmJustOpened=false;
    json musicConflicts=json::array();
    Str musicConfirmDir;
    int musicConfirmTrack=-1;
    Str musicTestFolder; // smoke: bypasses the native folder picker
    Str musicLastDir;
    std::vector<ImVec2> musicDownloadPoints;
    ImVec2 musicDownloadAllPoint{},musicCancelPoint{},musicReplacePoint{},musicRenamePoint{};
    bool musicDownloadAllDrawn=false;
    Str musicChosenUri;
    bool musicCopyDone=false;
    std::set<int> musicDownloaded;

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
        if(!silent)clearAudio();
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
        clearAudio();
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
            clearAudio();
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
        clearAudio();
    }
    void musicPump(){
        if(!musicPlaying||playing)return;
        const Uint64 now=SDL_GetTicksNS();
        if(!musicTick){musicTick=now;return;}
        double dt=double(now-musicTick)/1e9;
        musicTick=now;
        if(musicPaused)return;
        if(dt>0.25)dt=0.25;
        musicAccum+=dt*london::audio::sourceRate;
        while(musicAccum>=256.0){
            if(sound&&SDL_GetAudioStreamQueued(sound)>audioBlockBytes()*(enhancedAudio?3:8)){musicAccum=0;break;}
            const int frames=int(std::min<double>(london::audio::tickFrames,musicAccum));
            const int n=host("musicMix",std::to_string(frames).c_str(),enhancedAudio&&musicRepeat==2,rgb.data(),pcm.data(),output);
            if(n<0){musicError=output;musicStop(true);return;}
            if(n<=0){musicAccum=0;break;}
            queueAudio(n,musicVolume,enhancedAudio);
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
    // ------------------------------------------------------------ music export
    bool musicExportActive()const{
        return musicExportState.is_object()&&musicExportState.value("active",false);
    }
    void musicPollExport(bool force=false){
        const Uint64 now=SDL_GetTicks();
        if(!force&&musicExportPolled&&now-musicExportPolled<100)return;
        musicExportPolled=now;
        if(host("musicExportState","",0,rgb.data(),pcm.data(),output)>=0){
            auto j=json::parse(output,nullptr,false);
            if(j.is_object())musicExportState=std::move(j);
        }
    }
    Str musicDefaultDir(){
#ifdef __ANDROID__
        // Staging export inside the app's own storage; the chosen SAF tree is
        // written by GameActivity.copyMusicFiles() after the export finishes.
        if(char* pref=SDL_GetPrefPath("LondonRecompiled","London")){
            auto u=(fs::u8path(pref)/"Music").u8string();
            SDL_free(pref);
            return Str((const char*)u.data(),u.size());
        }
#endif
        Str base;
        if(const char* music=SDL_GetUserFolder(SDL_FOLDER_MUSIC);music&&*music)base=music;
        else if(const char* docs=SDL_GetUserFolder(SDL_FOLDER_DOCUMENTS);docs&&*docs)base=docs;
        else if(const char* home=SDL_getenv("HOME");home&&*home)base=home;
        else if(const char* profile=SDL_getenv("USERPROFILE");profile&&*profile)base=profile;
        else base=".";
        auto u=(fs::u8path(base)/"London Seirei Tanteidan").u8string();
        return Str((const char*)u.data(),u.size());
    }
    static Str musicPathText(const fs::path& p){
        auto u=p.u8string();
        return Str((const char*)u.data(),u.size());
    }
    void musicChooseFolder(int track){
        musicFolderPickTrack=track;
        if(smokeRun&&!musicTestFolder.empty()){
            std::lock_guard guard(lockPath);
            musicFolderPicked=musicTestFolder;
            return;
        }
#ifdef __ANDROID__
        // SAF tree picker; the exported WAVs are copied into the chosen tree by
        // GameActivity.copyMusicFiles() once the export finishes.
        london::update::androidChooseMusicFolder();
        return;
#endif
        const Str suggested=musicLastDir.empty()?musicDefaultDir():musicLastDir;
        std::error_code ec;
        fs::path start=fs::u8path(suggested);
        if(!fs::is_directory(start,ec)){
            const fs::path parent=start.parent_path();
            start=fs::is_directory(parent,ec)?parent:fs::path();
        }
        static Str dialogStart;
        dialogStart=start.empty()?Str():musicPathText(start);
        SDL_ShowOpenFolderDialog(musicFolderSelected,nullptr,win,dialogStart.empty()?nullptr:dialogStart.c_str(),false);
    }
    bool musicRequestExport(const Str& folder,int track,bool overwrite,bool unique){
        json req;
        req["dir"]=folder;
        if(track<0)req["tracks"]="all";
        else req["tracks"]=json::array({track});
        req["overwrite"]=overwrite;
        req["unique"]=unique;
        req["label"]=Str(tr("musicTrack"));
        if(!command("musicExportStart",req.dump())){
            musicPollExport(true);
            return false;
        }
        musicLastDir=folder;
        musicCopyDone=false;
        musicPollExport(true);
        if(musicExportState.is_object()&&musicExportState.value("needs_confirm",false)){
            musicConflicts=musicExportState.value("conflicts",json::array());
            musicConfirmDir=folder;
            musicConfirmTrack=track;
            musicConfirmOpen=true;
            musicConfirmJustOpened=true;
        }
        return true;
    }
    void musicConsumeFolder(){
        Str folder;int track=-1;
        {
            std::lock_guard guard(lockPath);
            if(!musicFolderPicked.empty()){
                folder=std::move(musicFolderPicked);musicFolderPicked.clear();
                track=musicFolderPickTrack;musicFolderPickTrack=-1;
            }
        }
        if(!folder.empty())musicRequestExport(folder,track,false,false);
#ifdef __ANDROID__
        const Str uri=london::update::androidTakeMusicFolder();
        if(!uri.empty()){
            musicChosenUri=uri;musicCopyDone=false;
            musicStore();
            const int pending=musicFolderPickTrack;
            musicFolderPickTrack=-1;
            musicRequestExport(musicDefaultDir(),pending,false,false);
        }
#endif
    }
    static Str musicTreeName(const Str& uri){
        auto slash=uri.rfind('/');
        Str name=slash==Str::npos?uri:uri.substr(slash+1);
        auto colon=name.rfind("%3A");
        if(colon!=Str::npos)name=name.substr(colon+3);
        else if((colon=name.rfind("%3a"))!=Str::npos)name=name.substr(colon+3);
        for(auto& c:name)if(c=='%'){c=' ';}
        return name;
    }
    void musicFinishAndroidCopy(){
#ifdef __ANDROID__
        if(musicCopyDone||musicExportActive())return;
        if(!musicExportState.value("finished",false))return;
        const int index=musicExportState.value("index",-1);
        const int total=musicExportState.value("total",0);
        const Str dir=musicExportState.value("dir",Str{});
        if(!musicChosenUri.empty()&&!dir.empty()){
            london::update::androidCopyMusic(musicChosenUri,dir);
            notice=trf("musicDownloadedAt",musicTreeName(musicChosenUri).c_str());
        }
        musicCopyDone=true;
        if(total>1){for(int i=0;i<total;++i)musicDownloaded.insert(i);}
        else if(index>=0)musicDownloaded.insert(index);
#endif
    }
    void musicOpenFolder(const Str& dir){
#ifdef __ANDROID__
        if(!musicChosenUri.empty()){london::update::androidOpenMusicFolder(musicChosenUri);return;}
#endif
        Str path=dir;
        for(char& c:path)if(c=='\\')c='/';
        Str url="file://";
        if(path.empty()||path[0]!='/')url+="/";
        for(unsigned char c:path){
            if(c<=0x20||c=='#'||c=='%'||c=='?'||c>=0x7f){
                char b[4];snprintf(b,sizeof b,"%%%02X",c);url+=b;
            }else url.push_back(char(c));
        }
        if(!SDL_OpenURL(url.c_str()))notice=tr("musicDownloadOpenFailed");
    }
    void musicPage(){
        musicConsumeFolder();
        musicPollExport();
        musicFinishAndroidCopy();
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
        const bool exportActive=musicExportActive();
        musicDownloadAllDrawn=false;
        {
            TextColored(gold,"%s",tr("musicPlaylist"));
            const Str dlLabel=Str(tr("musicDownloadAll"));
            const float dlW=std::max(112.f,CalcTextSize(dlLabel.c_str()).x+26.f);
            SameLine();
            SetCursorPosX(GetCursorPosX()+std::max(0.f,GetContentRegionAvail().x-dlW));
            PushFont(nullptr,15.f);
            PushStyleColor(ImGuiCol_Text,ImVec4(1,.85f,.6f,1));
            BeginDisabled(exportActive);
            if(Button((dlLabel+"##musicDownloadAll").c_str(),{dlW,22}))musicChooseFolder(-1);
            EndDisabled();
            PopStyleColor();
            PopFont();
            musicDownloadAllPoint={GetItemRectMin().x+dlW*0.5f,GetItemRectMin().y+11.f};
            musicDownloadAllDrawn=true;
        }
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
            footH+=22.f; // download status line under the playlist
            const float avail=GetContentRegionAvail().y-footH-66.f;
            int visibleRows=int(std::floor((avail-14.f)/baseRowH));
            visibleRows=std::clamp(visibleRows,3,8);
            const float listH=float(visibleRows)*baseRowH+14.f;
            PushStyleColor(ImGuiCol_ChildBg,ImVec4(.045f,.1f,.083f,.72f));
            PushStyleColor(ImGuiCol_Border,ImVec4(.64f,.51f,.32f,.42f));
            PushStyleVar(ImGuiStyleVar_ChildRounding,6.f);
            PushStyleVar(ImGuiStyleVar_WindowPadding,{4,4});
            BeginChild("##musictracks",{0,listH},ImGuiChildFlags_Borders|ImGuiChildFlags_AlwaysUseWindowPadding);
            {
                const ImGuiIO& io=GetIO();
                if(IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) &&
                   IsMouseDragging(ImGuiMouseButton_Left) && io.MouseDelta.y!=0.f)
                    SetScrollY(GetScrollY()-io.MouseDelta.y);
            }
            trackPoints.clear();
            trackPoints.reserve(size_t(n));
            musicDownloadPoints.clear();
            musicDownloadPoints.reserve(size_t(n));
            const float wrapW=GetContentRegionAvail().x;
            const float dlW=58.f,dlGap=6.f;
            const float rowW=std::max(120.f,wrapW-dlW-dlGap);
            for(int i=0;i<n;++i){
                const auto& t=tracks[size_t(i)];
                PushID(i);
                const Str title=musicTrackTitle(t,i);
                const Str comp=musicComposerLine(t);
                ImFont* f=GetFont();
                const float fontSz=GetFontSize();
                const float numW=30.f, pad=10.f, durW=CalcTextSize("00:00").x;
                const float textW=std::max(60.f,rowW-numW-pad*2-durW-8.f);
                const ImVec2 titleSz=f?f->CalcTextSizeA(fontSz,FLT_MAX,textW,title.c_str()):CalcTextSize(title.c_str());
                const float compH=f?f->CalcTextSizeA(fontSz-4.f,FLT_MAX,textW,comp.c_str()).y:fontSz;
                const float rowH=4.f+titleSz.y+1.0f+std::max(fontSz-4.f,compH)+4.f;
                const bool sel=(i==musicSelected);
                if(Selectable("##row",sel,0,{rowW,rowH})){musicSelected=i;musicPlayIndex(i);}
                const ImVec2 a=GetItemRectMin(),b=GetItemRectMax();
                auto dl=GetWindowDrawList();
                trackPoints.push_back({a.x+rowW*0.5f,a.y+rowH*0.5f});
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
                // Per-track "Baixar": opens the folder picker for this track.
                const float btnH=std::min(rowH-8.f,36.f);
                SameLine(0,dlGap);
                SetCursorPosY(GetCursorPosY()+std::max(0.f,(rowH-btnH)*0.5f));
                PushFont(nullptr,15.f);
                PushStyleColor(ImGuiCol_Text,ImVec4(1,.85f,.6f,1));
                BeginDisabled(exportActive);
                const Str dlLabel=musicDownloaded.count(i)?Str(tr("musicDownloaded")):Str(tr("musicDownload"));
                if(Button((dlLabel+"##dl").c_str(),{dlW,btnH}))musicChooseFolder(i);
                EndDisabled();
                PopStyleColor();
                PopFont();
                const ImVec2 bp=GetItemRectMin();
                musicDownloadPoints.push_back({bp.x+dlW*0.5f,bp.y+btnH*0.5f});
                PopID();
            }
            EndChild();
            PopStyleVar(2);
            PopStyleColor(2);
        }
        // ---- Download/export status: hint, live progress or last result
        {
            const bool active=musicExportActive();
            const Str exError=musicExportState.value("error",Str{});
            const bool finished=musicExportState.value("finished",false);
            const bool cancelled=musicExportState.value("cancelled",false);
            const int count=musicExportState.value("count",0);
            const int total=musicExportState.value("total",0);
            const Str exDir=musicExportState.value("dir",Str{});
            PushStyleVar(ImGuiStyleVar_ItemSpacing,{8,2});
            PushFont(nullptr,15.f);
            if(active){
                const float pct=float(std::clamp(musicExportState.value("percent",0.0),0.0,100.0));
                {
                    const ImVec2 bp=GetCursorScreenPos();
                    const float bw=150.f,bh=12.f;
                    auto* dl=GetWindowDrawList();
                    dl->AddRectFilled(bp,{bp.x+bw,bp.y+bh},IM_COL32(15,36,29,255),3.f);
                    if(pct>0.f)dl->AddRectFilled(bp,{bp.x+bw*(pct/100.f),bp.y+bh},IM_COL32(233,189,112,255),3.f);
                    dl->AddRect(bp,{bp.x+bw,bp.y+bh},IM_COL32(184,148,100,150),3.f,0,1.f);
                    Dummy({bw,bh});
                }
                SameLine(0,6);
                const int done=musicExportState.value("done",0);
                const Str label=Str(tr("musicDownloading"))+" "+std::to_string(done)+" / "+std::to_string(total)
                    +"  ("+std::to_string(int(pct+0.5f))+"%)";
                TextDisabled("%s",label.c_str());
                if(IsItemHovered()&&!musicExportState.value("file",Str{}).empty())
                    SetTooltip("%s",musicExportState.value("file",Str{}).c_str());
                const float bw=std::max(68.f,CalcTextSize(tr("musicDownloadCancel")).x+20.f);
                SameLine();
                SetCursorPosX(GetCursorPosX()+std::max(0.f,GetContentRegionAvail().x-bw));
                if(Button((Str(tr("musicDownloadCancel"))+"##musicCancelExport").c_str(),{bw,20})){
                    host("musicExportCancel","",0,rgb.data(),pcm.data(),output);
                    musicPollExport(true);
                }
                musicCancelPoint={GetItemRectMin().x+bw*0.5f,GetItemRectMin().y+10.f};
            }else if(finished&&!exError.empty()){
                PushStyleColor(ImGuiCol_Text,ImVec4(1,.62f,.5f,1));
                TextWrapped("%s",exError.c_str());
                PopStyleColor();
            }else if(finished&&cancelled){
                Str msg=tr("musicDownloadCancelled");
                if(count>0)msg+="  ("+trf("musicDownloadSaved",count)+")";
                TextColored(gold,"%s",msg.c_str());
            }else if(finished&&count>0&&!exDir.empty()){
                const fs::path p=fs::u8path(exDir);
                const Str baseName=musicPathText(p.filename());
                const Str msg=trf("musicDownloadSaved",count)+" — "+(baseName.empty()?exDir:baseName);
                TextColored(gold,"%s",msg.c_str());
                if(IsItemHovered())SetTooltip("%s",exDir.c_str());
                const Str openLabel=Str(tr("musicDownloadOpen"));
                const float bw=std::max(78.f,CalcTextSize(openLabel.c_str()).x+20.f);
                SameLine();
                SetCursorPosX(GetCursorPosX()+std::max(0.f,GetContentRegionAvail().x-bw));
                if(Button((openLabel+"##musicOpenFolder").c_str(),{bw,20}))musicOpenFolder(exDir);
            }else{
                TextDisabled("%s",tr("musicDownloadNote"));
            }
            PopFont();
            PopStyleVar();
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
        // ---- Overwrite confirmation when files already exist in the folder
        const Str confirmTitle=Str(tr("musicDownloadExistsTitle"))+"##musicOverwrite";
        if(musicConfirmJustOpened){
            OpenPopup(confirmTitle.c_str());
            musicConfirmJustOpened=false;
        }
        SetNextWindowSizeConstraints({420,0},{680,FLT_MAX});
        PushStyleColor(ImGuiCol_TitleBg,ImVec4(.055f,.135f,.108f,1));
        PushStyleColor(ImGuiCol_TitleBgActive,ImVec4(.075f,.17f,.135f,1));
        PushStyleColor(ImGuiCol_Border,ImVec4(.72f,.58f,.34f,.72f));
        if(BeginPopupModal(confirmTitle.c_str(),&musicConfirmOpen,ImGuiWindowFlags_AlwaysAutoResize|ImGuiWindowFlags_NoSavedSettings)){
            TextWrapped("%s",tr("musicDownloadExistsBody"));
            int listed=0;
            if(musicConflicts.is_array())for(const auto& c:musicConflicts){
                if(listed++>=4){TextDisabled("...");break;}
                if(c.is_string())TextUnformatted(c.get_ref<const Str&>().c_str());
            }
            Spacing();
            TextWrapped("%s",tr("musicDownloadRights"));
            Separator();
            auto dialogButton=[&](const char* label,const char* id,bool primary,ImVec2& point){
                const float bw=std::max(110.f,CalcTextSize(label).x+30.f);
                if(primary){
                    PushStyleColor(ImGuiCol_Button,ImVec4(.88f,.70f,.39f,1));
                    PushStyleColor(ImGuiCol_ButtonHovered,ImVec4(1,.84f,.54f,1));
                    PushStyleColor(ImGuiCol_ButtonActive,ImVec4(.78f,.57f,.29f,1));
                    PushStyleColor(ImGuiCol_Text,ImVec4(.075f,.15f,.12f,1));
                }
                const bool pressed=Button((Str(label)+"##"+id).c_str(),{bw,36});
                if(primary)PopStyleColor(4);
                point={GetItemRectMin().x+bw*.5f,GetItemRectMin().y+18};
                return pressed;
            };
            const bool replacePressed=dialogButton(tr("musicDownloadReplace"),"musicReplace",false,musicReplacePoint);
            SameLine();
            const bool renamePressed=dialogButton(tr("musicDownloadRename"),"musicRename",true,musicRenamePoint);
            SameLine();
            const bool cancelPressed=dialogButton(tr("musicDownloadCancel"),"musicCancelReplace",false,musicCancelPoint);
            if(replacePressed){
                musicConfirmOpen=false;CloseCurrentPopup();
                musicRequestExport(musicConfirmDir,musicConfirmTrack,true,false);
            }else if(renamePressed){
                musicConfirmOpen=false;CloseCurrentPopup();
                musicRequestExport(musicConfirmDir,musicConfirmTrack,false,true);
            }else if(cancelPressed){
                musicConfirmOpen=false;CloseCurrentPopup();
            }
            EndPopup();
        }
        PopStyleColor(3);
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
        // Local download/export through the real buttons: per-track "Baixar",
        // "Baixar todas", live progress, cancel, overwrite confirmation and an
        // SDL-decoded WAV. The native folder dialog is bypassed with a test
        // folder (the same path its callback delivers).
        {
            const Str testFolder="generated/export-smoke";
            std::error_code ec;
            fs::remove_all(fs::u8path(testFolder),ec);
            musicStop(true);
            musicTestFolder=testFolder;
            musicLastDir.clear();
            musicExportState=json::object();
            musicConfirmOpen=false;musicConfirmJustOpened=false;
            musicSelected=0;
            page="music";menu();menu();
            if(musicDownloadPoints.size()!=27)throw std::runtime_error("Music download row buttons");
            if(!musicDownloadAllDrawn)throw std::runtime_error("Music download all button");
            auto clickUi=[&](ImVec2 pt){
                auto& io=GetIO();
                io.AddMousePosEvent(pt.x,pt.y);io.AddMouseButtonEvent(0,true);menu();
                io.AddMousePosEvent(pt.x,pt.y);io.AddMouseButtonEvent(0,false);menu();
                menu();
            };
            auto waitExport=[&](int limitMs){
                for(int waited=0;waited<limitMs&&musicExportActive();waited+=10){SDL_Delay(10);menu();}
                musicPollExport(true);
                if(musicExportActive())throw std::runtime_error("Music download did not finish in smoke");
            };
            // 1) Play a track and click "Baixar" on track 2 (0:58) while it
            //    keeps playing: export runs off-thread and playback advances.
            if(!musicPlayIndex(2))throw std::runtime_error(musicError);
            for(int i=0;i<4;i++){SDL_Delay(20);menu();}
            const double playBefore=musicPos;
            clickUi(musicDownloadPoints[1]);
            waitExport(30000);
            for(int i=0;i<6;i++){SDL_Delay(20);menu();}
            if(!musicPlaying||musicPaused||musicPos<=playBefore||!musicError.empty())
                throw std::runtime_error("Music playback did not continue during export");
            if(sound&&SDL_GetAudioStreamQueued(sound)<=0)
                throw std::runtime_error("Music audio queue empty during export");
            musicStop(true);
            if(musicExportState.value("error",Str{}).size()||musicExportState.value("count",0)!=1||
               !musicExportState.value("finished",false))
                throw std::runtime_error("Music download one failed: "+musicExportState.value("error",Str{}));
            const Str oneFile=testFolder+"/02 - Faixa 02.wav";
            if(!fs::is_regular_file(fs::u8path(oneFile)))
                throw std::runtime_error("Music download one file missing");
            {
                SDL_AudioSpec spec{};Uint8* buf=nullptr;Uint32 len=0;
                if(!SDL_LoadWAV(oneFile.c_str(),&spec,&buf,&len)||!buf){
                    const Str err=SDL_GetError();
                    if(buf)SDL_free(buf);
                    throw std::runtime_error("Music download WAV load: "+err);
                }
                const bool ok=spec.freq==44100&&spec.channels==2&&spec.format==SDL_AUDIO_S16&&len>500000;
                SDL_free(buf);
                if(!ok)throw std::runtime_error("Music download WAV format");
            }
            menu();
            snap("generated/ui-music-download.bmp");
            if(childScrollMax>4.f)throw std::runtime_error("Music download status overflowed the page by "+std::to_string(int(childScrollMax))+" px");
            // 2) "Baixar todas" into a fresh folder: live progress, screenshot, then cancel.
            musicTestFolder=testFolder+"/all";
            clickUi(musicDownloadAllPoint);
            bool allStarted=false;
            for(int i=0;i<800&&!allStarted;++i){
                SDL_Delay(5);menu();
                if(musicExportActive()&&musicExportState.value("total",0)==27)allStarted=true;
            }
            if(!allStarted)throw std::runtime_error("Music download all did not start");
            for(int i=0;i<3000&&musicExportState.value("done",0)<1;++i){SDL_Delay(5);menu();}
            SDL_Delay(20);menu();
            if(!musicExportActive())throw std::runtime_error("Music download all finished before progress check");
            snap("generated/ui-music-download-progress.bmp");
            clickUi(musicCancelPoint);
            for(int i=0;i<1500&&musicExportActive();++i){SDL_Delay(5);menu();}
            musicPollExport(true);
            if(musicExportActive())throw std::runtime_error("Music download cancel ignored");
            if(musicExportState.value("count",0)!=27&&!musicExportState.value("cancelled",false))
                throw std::runtime_error("Music download all neither cancelled nor complete");
            musicTestFolder=testFolder;
            // 3) Per-row "Baixar" again: conflict opens the confirmation modal.
            clickUi(musicDownloadPoints[1]);
            menu();menu();
            if(!musicConfirmOpen)throw std::runtime_error("Music overwrite dialog did not open");
            snap("generated/ui-music-download-conflict.bmp");
            clickUi(musicReplacePoint);
            menu();menu();
            if(musicConfirmOpen)throw std::runtime_error("Music overwrite dialog did not close");
            waitExport(30000);
            if(musicExportState.value("error",Str{}).size()||musicExportState.value("count",0)!=1)
                throw std::runtime_error("Music overwrite failed: "+musicExportState.value("error",Str{}));
            // 4) Conflict again, choose "Salvar com outro nome" -> unique file.
            clickUi(musicDownloadPoints[1]);
            menu();menu();
            if(!musicConfirmOpen)throw std::runtime_error("Music rename dialog did not open");
            clickUi(musicRenamePoint);
            menu();menu();
            waitExport(30000);
            if(musicExportState.value("error",Str{}).size()||musicExportState.value("count",0)!=1||
               !fs::is_regular_file(fs::u8path(testFolder+"/02 - Faixa 02 (2).wav")))
                throw std::runtime_error("Music rename export failed");
            // 5) Nothing left running; page returns to the normal layout.
            musicTestFolder.clear();
            fs::remove_all(fs::u8path(testFolder),ec);
            musicExportState=json::object();
            musicSelected=0;
            menu();menu();
            if(childScrollMax>4.f)throw std::runtime_error("Music page overflow after download");
            std::cout<<"PASS music download UI: row Baixar, Baixar todas, progress, cancel, overwrite modal, rename\n";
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
