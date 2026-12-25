    int crtStrength=25;
    int screenLook=0;       // 0 Sharp, 1 CRT Soft, 2 LCD Grid, 3 Warm Composite
    bool dither=true;       // PS1 15-bit RGB555 + 4x4 ordered dither
    int textureFilter=0;    // 0 nearest, 1 bilinear
    bool ssaa=false;        // 2x presentation buffer, downscaled to the window
    int touchSize=100,touchAlpha=82,touchY=0;
    void readDisplay(){
        auto number=[&](const char* key,int def,int low,int high){
            return std::clamp(cfg.value(key,def),low,high);
        };
        loadPicture(cfg);
        viewMode=ViewMode(std::clamp(cfg.value("viewMode",1),0,2));
        if(cfg.contains("manualView") && cfg["manualView"].is_object()){
            loadPicture(cfg["manualView"]);
            manualView=picture();
            loadPicture(cfg);
        }else manualView=picture();
        if(viewMode!=Manual)applyPreset(viewMode);
        eco=cfg.value("eco",true);
        lowLatency=true; // always on; legacy saved false is ignored
        touchOn=cfg.value("touchOn",true);
        touchSize=number("touchSize",100,65,105);
        touchAlpha=number("touchAlpha",82,20,100);
        touchY=number("touchY",0,-12,7);
        useTouchSize=cfg.value("useTouchSize",touchSize!=100);
        useTouchAlpha=cfg.value("useTouchAlpha",touchAlpha!=82);
        useTouchY=cfg.value("useTouchY",touchY!=0);
    }
    static void dither15(unsigned char* pixels,int w,int h){
        static const int matrix[4][4]={{-4,0,-3,1},{2,-2,3,-1},{-3,1,-4,0},{3,-1,2,-2}};
        for(int y=0;y<h;++y){
            unsigned char* row=pixels+size_t(y)*w*3;
            for(int x=0;x<w;++x){
                const int d=matrix[y&3][x&3];
                for(int c=0;c<3;++c){
                    const int v=std::clamp(int(row[x*3+c])+d,0,255);
                    const int q=std::clamp((v+4)>>3,0,31);
                    row[x*3+c]=static_cast<unsigned char>((q<<3)|(q>>2));
                }
            }
        }
    }
    static void softBlur(unsigned char* pixels,int w,int h,int strength){
        if(strength<=0)return;
        const int s=std::clamp(strength,0,100);
        std::vector<unsigned char> row(size_t(w)*3);
        for(int y=0;y<h;++y){
            unsigned char* line=pixels+size_t(y)*w*3;
            row.assign(line,line+size_t(w)*3);
            for(int x=0;x<w;++x){
                const int l=std::max(0,x-1),r=std::min(w-1,x+1);
                for(int c=0;c<3;++c){
                    const int b=(row[size_t(l)*3+c]+2*row[size_t(x)*3+c]+row[size_t(r)*3+c])/4;
                    line[x*3+c]=static_cast<unsigned char>((row[x*3+c]*(100-s)+b*s)/100);
                }
            }
        }
    }
    static void warmComposite(unsigned char* pixels,int w,int h,int strength){
        if(strength<=0)return;
        const int s=std::clamp(strength,0,100);
        softBlur(pixels,w,h,s/3);
        for(int i=0;i<w*h;++i){
            const int r=pixels[i*3],g=pixels[i*3+1],b=pixels[i*3+2];
            pixels[i*3]=static_cast<unsigned char>(std::clamp(r+(r*s*8/10000),0,255));
            pixels[i*3+1]=static_cast<unsigned char>(std::clamp(g,0,255));
            pixels[i*3+2]=static_cast<unsigned char>(std::clamp(b-(b*s*14/10000),0,255));
        }
    }
    void postProcess(unsigned char* pixels,int w,int h){
        if(screenLook==1)softBlur(pixels,w,h,crtStrength);
        else if(screenLook==3)warmComposite(pixels,w,h,crtStrength);
        if(dither)dither15(pixels,w,h);
    }
    void scanlines(SDL_FRect dest,float scale,int rows=240){
        if((screenLook!=1 && screenLook!=2) || !crtStrength || scale<2)return;
        std::array<SDL_FRect,800> lines;
        const int count=std::clamp(rows,1,800);
        for(int y=0;y<count;++y)
            lines[y]={dest.x,roundf(dest.y+y*scale),dest.w,std::max(1.f,floorf(scale/3))};
        SDL_SetRenderDrawBlendMode(renderer,SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(renderer,0,0,0,Uint8(crtStrength*255/100));
        SDL_RenderFillRects(renderer,lines.data(),count);
        if(screenLook==2){
            std::array<SDL_FRect,560> cols;
            const int count=std::clamp(int(std::lround(dest.w/scale)),1,560);
            for(int x=0;x<count;++x)
                cols[x]={roundf(dest.x+x*scale),dest.y,std::max(1.f,floorf(scale/3)),dest.h};
            SDL_RenderFillRects(renderer,cols.data(),count);
        }
    }
    static SDL_FRect fitGame(SDL_Rect area,int width,int height=240){
        // A 16:9 frame is 426.67 pixels wide at 240p. Undo the source
        // rounding when the viewport matches, without cropping the edges.
        if(area.w<=0||area.h<=0)return {};
        int w=area.w,h=area.h;
        const double ideal=double(height)*w/h;
        if(std::lround(ideal)!=width){
            if(ideal>width)w=int(std::lround(h*double(width)/height));
            else h=int(std::lround(w*double(height)/width));
        }
        return {float(area.x+(area.w-w)/2),float(area.y+(area.h-h)/2),float(w),float(h)};
    }
    bool percent(const char* key,int& value,int low,int high){
        TextUnformatted(tr(key));
        SetNextItemWidth(-1);
        Str id=Str("##")+key;
        return SliderInt(id.c_str(),&value,low,high,"%d%%",ImGuiSliderFlags_AlwaysClamp);
    }
    void verifyDisplay(){
#ifndef __ANDROID__
        auto previousSize=size;
        auto previousCustom=custom;
        int oldMode=mode;
        mode=0;size=6;custom={960,720};video();
        int width=0,height=0;
        SDL_GetWindowSize(win,&width,&height);
        if(width!=960||height!=720)throw std::runtime_error("Custom window size");
        mode=oldMode;size=previousSize;custom=previousCustom;video();
#endif
        screenLook=1;crtStrength=32;dither=true;textureFilter=0;ssaa=false;
        editPicture();
        if(!command("init"))throw std::runtime_error(error);
        cfg=state["config"];readDisplay();
        for(SDL_Rect area: {SDL_Rect{0,0,1920,1080},SDL_Rect{0,0,1366,768},
            SDL_Rect{0,0,1920,1200},SDL_Rect{0,0,2520,1080},SDL_Rect{0,0,3840,2160},
            SDL_Rect{0,0,1440,1080},SDL_Rect{0,0,160,120}}){
            auto r=fitGame(area,viewWidth(4,area.w,area.h));
            if(r.x||r.y||r.w!=area.w||r.h!=area.h)throw std::runtime_error("Game viewport");
        }
        auto classic=fitGame({0,0,1920,1080},320);
        auto narrow=fitGame({0,0,800,800},320);
        if(classic.x!=240||classic.y||classic.w!=1440||classic.h!=1080||
           narrow.y!=100||narrow.h!=600||narrow.w!=800)throw std::runtime_error("4:3 fit");
        if(viewHeight(4,400,900)!=720||viewHeight(4,1200,900)!=240)
            throw std::runtime_error("Tall view height");
        std::cout<<"PASS full viewport and proportional 4:3 fallback\n";
        if(screenLook!=1||crtStrength!=32||!dither)
            throw std::runtime_error("Display settings");
        SDL_ScaleMode scaleMode{};
        for(auto texture:{screen,preview})
            if(!SDL_GetTextureScaleMode(texture,&scaleMode)||scaleMode!=SDL_SCALEMODE_NEAREST)
                throw std::runtime_error("Texture scaling");
        std::cout<<"PASS display settings and nearest pixel scaling\n";
    }
