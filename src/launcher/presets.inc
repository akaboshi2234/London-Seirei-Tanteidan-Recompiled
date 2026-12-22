    // Presets include display and gameplay settings. Keep the last manual combination separate.
    enum ViewMode { Manual, Classic, Modern };
    ViewMode viewMode=Manual;
    json manualView=json::object();
    bool eco=true;
    bool touchOn=true,useTouchSize=false,useTouchAlpha=false,useTouchY=false;

    json picture()const{
        return {{"xpBonus",xpBonus},{"encounterRate",encounterRate},{"vsync",vsync},{"aspect",aspect},{"crt",crt},{"crtStrength",crtStrength}};
    }
    void loadPicture(const json& data){
        xpBonus=data.value("xpBonus",xpBonus);
        encounterRate=data.value("encounterRate",encounterRate);
        if(xpBonus<0||xpBonus>3)xpBonus=0;
        if(encounterRate<0||encounterRate>2)encounterRate=0;
        vsync=data.value("vsync",true);
        aspect=std::clamp(data.value("aspect",4),0,4);
        crt=data.value("crt",false);
        crtStrength=std::clamp(data.value("crtStrength",25),0,100);
    }
    void applyPreset(ViewMode preset){
        aspect=preset==Modern?4:0;
        xpBonus=preset==Modern?2:0;
        encounterRate=preset==Modern?1:0;
    }
    void syncView(){
        SDL_SetRenderVSync(renderer,vsync?1:0);
    }
    void editPicture(){
        viewMode=Manual;
        manualView=picture();
        syncView();store();
    }
    void selectView(ViewMode next){
        if(next==viewMode)return;
        if(viewMode==Manual)manualView=picture();
        if(next==Manual)loadPicture(manualView);
        else{
            vsync=true;
            applyPreset(next);
            crt=false;
            crtStrength=25;
        }
        viewMode=next;
        syncView();store();
    }
    void quickSetup(){
        SeparatorText(tr("quick"));
        const char* names[]={tr("classic"),tr("modern"),tr("custom")};
        const ViewMode modes[]={Classic,Modern,Manual};
        float width=(GetContentRegionAvail().x-2*GetStyle().ItemSpacing.x)/3;
        for(int i=0;i<3;i++){
            if(i)SameLine();
            bool selected=viewMode==modes[i];
            if(selected){
                PushStyleColor(ImGuiCol_Button,ImVec4(.22f,.35f,.24f,1));
                PushStyleColor(ImGuiCol_ButtonHovered,ImVec4(.28f,.42f,.29f,1));
            }
            const Str label=Str(names[i])+"##view-"+std::to_string(i);
            if(Button(label.c_str(),{width,38}))selectView(modes[i]);
            modeButtons[i]=GetItemRectMin();modeButtons[i].x+=10;modeButtons[i].y+=10;
            if(selected){
                auto a=GetItemRectMin(),b=GetItemRectMax();
                GetWindowDrawList()->AddLine({a.x+5,b.y-2},{b.x-5,b.y-2},IM_COL32(219,177,105,255),2);
                PopStyleColor(2);
            }
        }
        TextWrapped("%s",tr(viewMode==Classic?"classicHint":viewMode==Modern?"modernHint":"manualHint"));
        if(viewMode==Modern)TextWrapped("%s 2x   /   %s 50%%",tr("xpReward"),tr("encounterRate"));
        Spacing();
    }
    bool optionalPercent(const char* key,bool& enabled,int& value,int low,int high){
        const Str label=Str(tr(key))+"##"+key;
        bool changed=Checkbox(label.c_str(),&enabled);
        if(enabled){
            SetNextItemWidth(-1);
            Str id=Str("##")+key;
            changed|=SliderInt(id.c_str(),&value,low,high,"%d%%",ImGuiSliderFlags_AlwaysClamp);
        }
        return changed;
    }
    void verifyModes(){
        auto before=picture();
        auto oldView=viewMode;
        auto oldManual=manualView;
        auto savedVolume=volume;
        auto savedKeys=keys;
        auto savedLanguage=language;
        auto shared=state["slots"];
        auto check=[](bool ok){if(!ok)throw std::runtime_error("Quick setup regression");};
        selectView(Manual);
        aspect=3;crt=true;crtStrength=48;xpBonus=3;encounterRate=2;
        editPicture();
        auto customView=picture();
        selectView(Classic);
        check(aspect==0&&!crt&&xpBonus==0&&encounterRate==0);
        selectView(Modern);
        check(aspect==4&&!crt&&xpBonus==2&&encounterRate==1);
        auto modern=picture();
        check(command("init"));
        cfg=state["config"];
        check(cfg["xpBonus"]==2&&cfg["encounterRate"]==1);
        cfg.erase("xpBonus");cfg.erase("encounterRate");
        xpBonus=encounterRate=0;readDisplay();
        check(viewMode==Modern && picture()==modern);
        selectView(Manual);
        check(picture()==customView);
        selectView(Modern);
        for(auto [flag,key]:std::initializer_list<std::pair<bool*,const char*>>{
            {&vsync,"vsync"},{&crt,"crt"}}){
            *flag=!*flag;editPicture();
            auto expected=modern;
            expected[key]=*flag;
            check(viewMode==Manual&&picture()==expected);
            *flag=!*flag;editPicture();
        }
        check(keys==savedKeys&&volume==savedVolume&&language==savedLanguage&&state["slots"]==shared);
        loadPicture(before);manualView=oldManual;viewMode=oldView;syncView();store();
        std::cout<<"PASS classic, modern, custom restore, persistence and independent switches\n";
    }
