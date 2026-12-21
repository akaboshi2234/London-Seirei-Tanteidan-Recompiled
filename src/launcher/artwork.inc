    SDL_Texture *cover{},*detective{};
    ImFont* displayFont{};
    bool triedArt=false,refreshCampaign=true;
    SDL_Texture* chapterArt{};
    int lastChapter=-1;
    std::array<SDL_Texture*,4> cast{};
    Str roster;
    // Use the same 72x116 crop of FONT/LOAD.TIM with or without a save.
    // PTY/T/SHJ.TIM row 0 is a different, mauve field costume.
    void drawDetective(ImDrawList* d,float cx,float cy,float scale){
        d->AddImage((ImTextureID)(intptr_t)detective,{cx-77*scale,cy-124*scale},
                    {cx+77*scale,cy+124*scale},{0,0},{72.f/232.f,1});
    }
    void drawParty(ImDrawList* d,float x,float y,float scale){
        float zoom=scale*(roster.size()==3?2.15f:3.1f);
        for(size_t i=0;i<roster.size();i++){
            float cx=x+(float(i)-(roster.size()-1)*.5f)*40*zoom;
            float bottom=y+26*zoom;
            if(roster[i]=='0'){
                drawDetective(d,cx,y,zoom*52/248);
                continue;
            }
            d->AddEllipseFilled({cx,bottom-3*zoom},{15*zoom,2.5f*zoom},IM_COL32(0,0,0,70));
            d->AddImage((ImTextureID)(intptr_t)cast[roster[i]-'0'],{cx-20*zoom,bottom-64*zoom},{cx+20*zoom,bottom});
        }
    }
    void loadArt(){
#ifndef __ANDROID__
        if((triedArt&&!refreshCampaign)||!state.value("ready",false)||state.value("busy",false))return;
        refreshCampaign=false;
        auto decode=[&](const char* key,int w,int h)->SDL_Texture*{
            std::vector<unsigned char> pixels(w*h*4);
            if(host("art",key,0,pixels.data(),nullptr,output)!=0)return nullptr;
            if(Str(key)=="load"){
                // Fade only the dark fringe connected to the outside of the
                // loading sprite. Keep dark interior pixels and the title intact.
                std::vector<int> edge;
                std::vector<bool> visited(w*h);
                auto visit=[&](int k){
                    if(visited[k])return;
                    visited[k]=true;
                    auto p=pixels.data()+4*k;
                    int light=std::max({p[0],p[1],p[2]});
                    if(light>=58)return;
                    p[3]=std::clamp((light-25)*8,0,255);
                    edge.push_back(k);
                };
                visit(0);
                for(size_t i=0;i<edge.size();i++){
                    int k=edge[i];
                    if(k%w)visit(k-1);
                    if(k%w+1<w)visit(k+1);
                    if(k>=w)visit(k-w);
                    if(k+w<w*h)visit(k+w);
                }
            }
            auto tex=SDL_CreateTexture(renderer,SDL_PIXELFORMAT_RGBA32,SDL_TEXTUREACCESS_STATIC,w,h);
            if(!tex)return nullptr;
            if(!SDL_UpdateTexture(tex,nullptr,pixels.data(),w*4)){
                SDL_DestroyTexture(tex);return nullptr;
            }
            SDL_SetTextureBlendMode(tex,SDL_BLENDMODE_BLEND);
            SDL_SetTextureScaleMode(tex,SDL_SCALEMODE_NEAREST);
            return tex;
        };
        if(!triedArt){
            triedArt=true;
            cover=decode("title",320,240);
            detective=decode("load",232,116);
            for(int i=1;i<4;i++)cast[i]=decode(("member"+std::to_string(i)).c_str(),40,64);
        }
        if(host("campaign","",0,nullptr,nullptr,output)!=0)return;
        Str data=output;
        int chapter=std::stoi(data);
        if(chapter!=lastChapter){
            if(chapterArt)SDL_DestroyTexture(chapterArt);
            chapterArt=chapter<0?nullptr:decode(("chapter"+std::to_string(chapter)).c_str(),320,240);
            lastChapter=chapter;
        }
        roster.clear();
        for(char id:data.substr(data.find(':')+1))
            if(id>='0'&&id<='3'&&(id=='0'?detective:cast[id-'0']))roster+=id;
#endif
    }
    static constexpr ImU32 brass=IM_COL32(208,166,96,255);
    static constexpr ImU32 ivory=IM_COL32(255,235,192,255);
    static void jewel(ImDrawList* d,float x,float y,float r,ImU32 c){
        d->AddQuadFilled({x-r,y},{x,y-r},{x+r,y},{x,y+r},c);
    }
    void backdrop(ImVec2 size,float split){
        auto d=GetWindowDrawList();
        auto o=GetWindowPos();
        float x=o.x,y=o.y,r=x+size.x,b=y+size.y;
        d->AddRectFilledMultiColor(o,{r,b},IM_COL32(36,66,54,255),IM_COL32(13,33,30,255),
            IM_COL32(10,24,23,255),IM_COL32(16,37,32,255));
        auto hair=IM_COL32(201,166,100,100);
        for(float inset:{12.f,16.f})d->AddRect({x+inset,y+inset},{r-inset,b-inset},hair);
        for(float xx:{x+14,r-14})for(float yy:{y+14,b-14})jewel(d,xx,yy,5,brass);
        if(!split)return;
        float mid=x+split, cx=(x+mid)/2,cy=(y+b)/2;
        d->AddLine({mid,y+40},{mid,b-40},hair);
        for(float yy:{y+40,b-40})jewel(d,mid,yy,4,brass);
        float scale=std::min({(split-82)/440.f,(size.y-100)/540.f,1.45f});
        auto title=[&](const char* text,float dy,float pt,ImU32 color,ImFont* f){
            auto font=f?f:GetFont();
            float height=pt*scale;
            auto len=font->CalcTextSizeA(height,10000,0,text).x;
            d->AddText(font,height,{cx-len/2,cy+dy*scale},color,text);
        };
        title("London",-268,75,ivory,displayFont);
        title("Seirei Tanteidan",-192,30,brass,displayFont);
        float top=cy-135*scale,bottom=cy+195*scale,half=220*scale;
        auto picture=chapterArt?chapterArt:cover;
        if(picture&&page=="home"){
            d->AddRectFilled({cx-half-8,top-8},{cx+half+8,bottom+8},IM_COL32(12,24,19,255));
            for(float v:{2.f,8.f})d->AddRect({cx-half-v,top-v},{cx+half+v,bottom+v},brass);
            d->AddImage((ImTextureID)(intptr_t)picture,{cx-half,top},{cx+half,bottom});
            for(float xx:{cx-half-5,cx+half+5})for(float yy:{top-5,bottom+5})jewel(d,xx,yy,6,brass);
        }else{
            float yy=(top+bottom)/2;
            for(float radius:{143.f,150.f})d->AddCircle({cx,yy},radius*scale,hair,100);
            for(int i=0;i<60;i++){
                float a=i*6.2831853f/60,dx=std::cos(a)*scale,dy=std::sin(a)*scale;
                float h=i%5?138:131;
                d->AddLine({cx+dx*h,yy+dy*h},{cx+dx*143,yy+dy*143},i%5?hair:brass);
            }
            if(!roster.empty()&&roster!="0")drawParty(d,cx,yy,scale);
            else if(detective)drawDetective(d,cx,yy,scale);
            else{
                d->AddLine({cx,yy},{cx-52*scale,yy-39*scale},brass,4);
                d->AddLine({cx,yy},{cx+85*scale,yy-55*scale},brass,3);
                jewel(d,cx,yy,8,ivory);
            }
        }
        title("R E C O M P I L E D",226,18,ivory,nullptr);
        for(float sign:{-1.f,1.f}){
            float yy=cy+236*scale;
            d->AddLine({cx+sign*95*scale,yy},{cx+sign*180*scale,yy},hair);
            jewel(d,cx+sign*180*scale,yy,4,brass);
        }
    }
    bool action(const char* key){
        // Show the localized label but seed the ImGui ID with the action key,
        // so identical translations for two actions can never share an ID.
        const Str label=Str(tr(key))+"##"+key;
        if(page!="home")return Button(label.c_str(),{-1,40});
        const std::string_view id(key);
        bool primary=id=="play"||id=="resume";
        PushStyleVar(ImGuiStyleVar_ButtonTextAlign,{0,.5f});
        PushStyleVar(ImGuiStyleVar_FramePadding,{44,6});
        if(primary){
            PushStyleColor(ImGuiCol_Button,ImVec4(.88f,.70f,.39f,1));
            PushStyleColor(ImGuiCol_ButtonHovered,ImVec4(1,.84f,.54f,1));
            PushStyleColor(ImGuiCol_ButtonActive,ImVec4(.78f,.57f,.29f,1));
            PushStyleColor(ImGuiCol_Text,ImVec4(.075f,.15f,.12f,1));
        }
        bool pressed=Button(label.c_str(),{-1,primary?54.f:41.f});
        auto a=GetItemRectMin(),b=GetItemRectMax();
        auto d=GetWindowDrawList();
        auto c=primary?GetColorU32(ImGuiCol_Text):GetColorU32(ImVec4(.85f,.7f,.44f,1));
        float x=a.x+22,y=(a.y+b.y)*.5f;
        if(primary)d->AddTriangleFilled({x-5,y-8},{x-5,y+8},{x+7,y},c);
        else if(id=="quit"){
            d->PathArcTo({x,y},7,-1,4.14f);d->PathStroke(c,0,1.6f);
            d->AddLine({x,y-9},{x,y},c,1.6f);
        }else if(id=="settings"){
            for(int i=-1;i<=1;i++){
                d->AddLine({x-8,y+i*6},{x+8,y+i*6},c,1.4f);
                d->AddCircleFilled({x+(i?-3:3),y+i*6},2.6f,c);
            }
        }else if(id=="language"){
            d->AddCircle({x,y},8,c,24,1.5f);
            d->AddEllipse({x,y},{3.5f,8},c,0,20,1.2f);
            d->AddLine({x-8,y},{x+8,y},c);
        }else if(id=="music"){
            d->AddCircleFilled({x-4.5f,y+6},3.8f,c,18);
            d->AddLine({x-1.0f,y+6},{x-1.0f,y-8},c,1.7f);
            d->AddLine({x-1.0f,y-8},{x+6.5f,y-5.8f},c,1.8f);
            d->AddLine({x+6.5f,y-5.8f},{x+6.5f,y+1},c,1.7f);
        }else if(id=="controls"||id=="about"){
            d->AddRect({x-9,y-6},{x+9,y+6},c,3,0,1.5f);
            if(id=="controls"){
                d->AddLine({x-7,y},{x-1,y},c);d->AddLine({x-4,y-3},{x-4,y+3},c);
                d->AddCircleFilled({x+4,y},2,c);
            }else{
                for(int i=-1;i<=1;i++)d->AddCircleFilled({x+i*5,y-2},1.2f,c);
                d->AddLine({x-5,y+2},{x+5,y+2},c);
            }
        }else if(id=="saves"){
            d->AddRect({x-7,y-8},{x+7,y+8},c,1,0,1.5f);
            d->AddRect({x-4,y+1},{x+4,y+8},c);d->AddLine({x-4,y-4},{x+3,y-4},c,2);
        }else if(id=="import"){
            d->AddLine({x,y-8},{x,y+3},c,2);
            d->AddTriangleFilled({x-5,y-1},{x+5,y-1},{x,y+5},c);
            d->AddLine({x-8,y+8},{x+8,y+8},c,2);
        }else if(id=="continue"){
            d->AddCircle({x,y},8,c,22,1.5f);d->AddLine({x,y},{x,y-5},c,1.5f);
            d->AddLine({x,y},{x+4,y+2},c,1.5f);
        }else d->AddRectFilled({x-6,y-6},{x+6,y+6},c);
        if(IsItemHovered()||IsItemFocused())jewel(d,b.x-17,y,4,c);
        if(primary)PopStyleColor(4);
        PopStyleVar(2);
        return pressed;
    }
