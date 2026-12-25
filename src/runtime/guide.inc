// ---------------------------------------------------------------------------
// Guia de Londres (enemy guide / Pokédex). Observation only: watches the battle
// mode the game itself uses (0xaa85c == 6), the monster records the battle
// loads at 0xbe3b0 (8 slots, raw MONS.DAT copies) and the active enemy unit
// copied into the fourth 0xC8 party record at 0xB5D18 (species id at +20,
// signed HP at +30). Encounter = first battle tick that has the species;
// defeat = that enemy unit reaching HP <= 0 (or the battle ending right after
// it did). Stats are read once, from the original MONS.DAT table, on the first
// defeat. The sprite is the real enemy battle sheet the game reads from the
// SC. archive at battle start (a PS1 TIM); the largest opaque connected frame
// that fits 160x180 (clear of the atlas border) is the stable representative.
// Everything lives in the profile, never in game saves.
// ---------------------------------------------------------------------------
struct GuideFrame { int w=0,h=0; bool front=false; std::vector<B> rgba; };
struct GuideStats { int hp=-1, sp=-1, atk=-1, def=-1; };
struct GuideEntry {
    int id=0;
    S name;
    bool defeated=false;
    long long seenAt=0, defeatAt=0;
    int seenChapter=-1, defeatChapter=-1;
    GuideStats stats;
    int sprW=0, sprH=0;
    bool front=false;
};
static std::map<int,GuideEntry> guideEntries;
static bool guideLoaded=false;
static bool guideMonsLoaded=false;
static bool guideNamesLoaded=false;
static std::array<std::array<B,84>,81> guideMonsRaw{};
static std::array<bool,81> guideMonsOk{};
static std::map<int,S> guideNameCache;
static GuideFrame guidePendingFrame;
static bool guidePendingFrameOk=false;
static bool guideWantEnemySheet=false;
static std::set<int> guideBattleIds;
static bool guideInBattle=false;
static int guideLastEnemyId=-1, guideLastEnemyHp=0;
static constexpr int guideSchemaVersion=2;

static fs::path guideJsonPath(){return root/"london-guide.json";}
static fs::path guideSpriteDir(){return root/"london-guide";}
static long long guideNow(){
    return (long long)std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
}
static bool guideReadDiscFile(const S& name,S& out){
    static J files; static bool filesOk=false;
    if(!filesOk){
        try{
            auto doc=readJson(runtimeDir/"generated"/"disc.json");
            if(doc.contains("files")&&doc["files"].is_object()){files=doc["files"];filesOk=true;}
        }catch(const std::exception&){}
    }
    if(!filesOk||!files.contains(name))return false;
    try{
        U lba=files.at(name).at(0).get<U>();
        size_t size=files.at(name).at(1).get<size_t>();
        if(size==0||size>(8u<<20))return false;
        std::ifstream iso(japanDisc(),std::ios::binary);
        if(!iso)return false;
        iso.seekg(uint64_t(lba)*2048ull);
        out.resize(size);
        return bool(iso.read(out.data(),std::streamsize(size)));
    }catch(const std::exception&){return false;}
}
static void guideMonsLoad(){
    if(guideMonsLoaded)return;
    guideMonsLoaded=true;
    S data;
    if(!guideReadDiscFile("BTL/D/MONS.DAT",data)||data.size()<81*84)return;
    for(int i=0;i<81;i++){
        memcpy(guideMonsRaw[size_t(i)].data(),data.data()+size_t(i)*84,84);
        guideMonsOk[size_t(i)]=true;
    }
}
static bool guideMonsValid(int id){return id>=1&&id<=80&&guideMonsOk[size_t(id)];}
static S guideCpToUtf8(unsigned cp){
    S out;
    if(cp<0x80)out+=char(cp);
    else if(cp<0x800){out+=char(0xC0|(cp>>6));out+=char(0x80|(cp&0x3F));}
    else{out+=char(0xE0|(cp>>12));out+=char(0x80|((cp>>6)&0x3F));out+=char(0x80|(cp&0x3F));}
    return out;
}
static S guideDecodePtField(const S& bytes){
    S out;
    for(unsigned char c:bytes){
        unsigned cp=0;
        if(c<0x80)cp=c;
        else for(const auto& g:ptPkg.glyphs)if(g.code==c){cp=g.cp;break;}
        if(cp)out+=guideCpToUtf8(cp);
    }
    return out;
}
static void guideNamesLoad(){
    if(guideNamesLoaded)return;
    guideNamesLoaded=true;
    for(const auto& e:ptPkg.itemEntries){
        if(e.file!="BTL/D/MONS.DAT"||e.width!=20||e.off%84)continue;
        int id=int(e.off/84);
        if(id<1||id>80)continue;
        S name=guideDecodePtField(e.pt);
        if(!name.empty())guideNameCache[id]=name;
    }
    if(!guideNameCache.empty())return;
    guideMonsLoad();
    for(int id=1;id<=80;id++){
        if(!guideMonsOk[size_t(id)])continue;
        const char* p=(const char*)guideMonsRaw[size_t(id)].data();
        size_t n=0;while(n<20&&p[n])n++;
        if(!n)continue;
        S raw(p,n);
        char* conv=SDL_iconv_string("UTF-8","CP932",raw.c_str(),raw.size()+1);
        if(conv){S s(conv);SDL_free(conv);if(!s.empty())guideNameCache[id]=s;}
    }
}
static S guideSpeciesName(int id){
    guideNamesLoad();
    auto it=guideNameCache.find(id);
    if(it!=guideNameCache.end())return it->second;
    return "Inimigo #"+std::to_string(id);
}

// Decode a PS1 TIM (4bpp or 8bpp) and pick one stable frame: the largest
// connected opaque region that fits 160x180 fully inside the atlas (prefers
// components not touching the atlas border; ties: topmost, then leftmost),
// with a 1 px transparent border. This is a real frame of the enemy's own
// battle sheet.
static bool guideTimFrame(const S& data,GuideFrame& out){
    if(data.size()<32)return false;
    auto rd16=[&](size_t o)->unsigned{return unsigned(B(data[o]))|(unsigned(B(data[o+1]))<<8);};
    auto rd32=[&](size_t o)->unsigned{
        return unsigned(B(data[o]))|(unsigned(B(data[o+1]))<<8)|
               (unsigned(B(data[o+2]))<<16)|(unsigned(B(data[o+3]))<<24);
    };
    if(rd32(0)!=0x10)return false;
    unsigned flags=rd32(4);
    int bpp=int(flags&7);
    bool hasClut=(flags&8)!=0;
    if(bpp!=0&&bpp!=1)return false;
    size_t off=8;
    std::array<B,256*4> pal{};
    for(int i=0;i<256;i++){pal[size_t(i)*4]=B(i);pal[size_t(i)*4+1]=B(i);pal[size_t(i)*4+2]=B(i);pal[size_t(i)*4+3]=255;}
    if(hasClut){
        unsigned clen=rd32(off);
        if(clen<12||off+clen>data.size())return false;
        unsigned colors=(clen-12)/2;
        if(colors>256)colors=256;
        for(unsigned i=0;i<colors;i++){
            unsigned v=rd16(off+12+i*2);
            pal[size_t(i)*4+0]=B((v&31)*255/31);
            pal[size_t(i)*4+1]=B(((v>>5)&31)*255/31);
            pal[size_t(i)*4+2]=B(((v>>10)&31)*255/31);
            pal[size_t(i)*4+3]=i==0?0:255;
        }
        off+=clen;
    }
    if(off+12>data.size())return false;
    unsigned ilen=rd32(off);
    unsigned iw=rd16(off+8),ih=rd16(off+10);
    if(ilen<12||off+ilen>data.size()||iw==0||ih==0)return false;
    const B* px=(const B*)data.data()+off+12;
    size_t avail=data.size()-(off+12);
    int w=bpp==0?int(iw)*4:int(iw)*2,h=int(ih);
    if(w<=0||h<=0||w>512||h>512)return false;
    std::vector<B> rgba(size_t(w)*size_t(h)*4,0);
    for(int y=0;y<h;y++){
        size_t row=size_t(y)*iw*2;
        for(int x=0;x<w;x++){
            unsigned idx=0;
            if(bpp==0){
                if(row+size_t(x/2)>=avail)continue;
                B b=px[row+size_t(x/2)];
                idx=(b>>(4*(x&1)))&15;
            }else{
                if(row+size_t(x)>=avail)continue;
                idx=px[row+size_t(x)];
            }
            if(idx==0)continue;
            size_t p=size_t(idx)*4;
            B* d=rgba.data()+(size_t(y)*size_t(w)+size_t(x))*4;
            d[0]=pal[p];d[1]=pal[p+1];d[2]=pal[p+2];d[3]=255;
        }
    }
    struct Comp{int n=0,minx=0,miny=0,maxx=0,maxy=0;};
    std::vector<Comp> comps;
    std::vector<B> seen(size_t(w)*size_t(h),0);
    std::vector<int> stack;
    for(int y=0;y<h;y++)for(int x=0;x<w;x++){
        size_t i=size_t(y)*size_t(w)+size_t(x);
        if(seen[i]||!rgba[i*4+3])continue;
        Comp c;c.minx=c.maxx=x;c.miny=c.maxy=y;
        seen[i]=1;stack.clear();stack.push_back(int(i));
        while(!stack.empty()){
            int cur=stack.back();stack.pop_back();
            int cx=cur%w,cy=cur/w;++c.n;
            if(cx<c.minx)c.minx=cx;if(cx>c.maxx)c.maxx=cx;
            if(cy<c.miny)c.miny=cy;if(cy>c.maxy)c.maxy=cy;
            static constexpr int dx[4]={1,-1,0,0},dy[4]={0,0,1,-1};
            for(int k=0;k<4;k++){
                int nx=cx+dx[k],ny=cy+dy[k];
                if(nx<0||ny<0||nx>=w||ny>=h)continue;
                size_t ni=size_t(ny)*size_t(w)+size_t(nx);
                if(seen[ni]||!rgba[ni*4+3])continue;
                seen[ni]=1;stack.push_back(int(ni));
            }
        }
        comps.push_back(c);
    }
    constexpr int maxW=160,maxH=180;
    int first=-1,best=-1; long bestScore=-1;
    for(size_t k=0;k<comps.size();k++){
        const auto& c=comps[k];
        int cw=c.maxx-c.minx+1,ch=c.maxy-c.miny+1;
        if(cw>maxW||ch>maxH||c.n<60)continue;
        // The front frame is the first (top-left) frame of the enemy sheet.
        if(first<0||c.miny<comps[size_t(first)].miny||
           (c.miny==comps[size_t(first)].miny&&c.minx<comps[size_t(first)].minx))
            first=int(k);
        bool touches=c.minx<=0||c.miny<=0||c.maxx>=w-1||c.maxy>=h-1;
        long score=(long(c.n)<<2)+(touches?0:1);
        if(score>bestScore||(score==bestScore&&best>=0&&
            (c.miny<comps[size_t(best)].miny||(c.miny==comps[size_t(best)].miny&&c.minx<comps[size_t(best)].minx)))){
            best=int(k);bestScore=score;
        }
    }
    bool front=false;
    if(first>=0){best=first;front=true;}
    if(best<0){
        for(size_t k=0;k<comps.size();k++){
            const auto& c=comps[k];
            int cw=c.maxx-c.minx+1,ch=c.maxy-c.miny+1;
            if(cw>maxW||ch>maxH||c.n<20)continue;
            if(best<0||c.n>comps[size_t(best)].n)best=int(k);
        }
        if(best<0)return false;
    }
    auto c=comps[size_t(best)];
    out.front=front;
    int cw=c.maxx-c.minx+1,ch=c.maxy-c.miny+1;
    out.w=cw+2;out.h=ch+2;
    out.rgba.assign(size_t(out.w)*size_t(out.h)*4,0);
    for(int yy=0;yy<ch;yy++)for(int xx=0;xx<cw;xx++){
        size_t sx=size_t(c.minx+xx),sy=size_t(c.miny+yy);
        if(sx>=size_t(w)||sy>=size_t(h))continue;
        memcpy(out.rgba.data()+(size_t(yy+1)*size_t(out.w)+size_t(xx+1))*4,
               rgba.data()+(sy*size_t(w)+sx)*4,4);
    }
    return true;
}
static bool guideWritePendingSprite(int id,GuideEntry& g){
    if(!guidePendingFrameOk||guidePendingFrame.w<=0||guidePendingFrame.h<=0)return false;
    std::error_code ec;
    fs::create_directories(guideSpriteDir(),ec);
    try{
        writeFile(guideSpriteDir()/("spr_"+std::to_string(id)+".rgba"),
                  S((const char*)guidePendingFrame.rgba.data(),guidePendingFrame.rgba.size()));
    }catch(const std::exception&){return false;}
    g.sprW=guidePendingFrame.w;g.sprH=guidePendingFrame.h;
    g.front=guidePendingFrame.front;
    return true;
}
static bool guideUpdateSprite(int id,GuideEntry& g){
    if(!guidePendingFrameOk)return false;
    if(g.sprW>0&&g.front)return false;
    if(g.sprW>0&&!guidePendingFrame.front)return false;
    return guideWritePendingSprite(id,g);
}
static void guideSave(){
    J list=J::array();
    for(const auto& [id,g]:guideEntries){
        J e={{"id",g.id},{"name",g.name},{"seenAt",g.seenAt},{"seenChapter",g.seenChapter},
             {"defeated",g.defeated},{"front",g.front}};
        if(g.defeated){
            e["defeatAt"]=g.defeatAt;e["defeatChapter"]=g.defeatChapter;
            e["stats"]={{"hp",g.stats.hp},{"sp",g.stats.sp},{"atk",g.stats.atk},{"def",g.stats.def}};
        }
        if(g.sprW>0&&g.sprH>0){e["spriteW"]=g.sprW;e["spriteH"]=g.sprH;}
        list.push_back(e);
    }
    J doc={{"schema","london-guide-enemies-v1"},{"version",guideSchemaVersion},
           {"scope","profile"},{"entries",list}};
    S text=doc.dump(1);
    try{
        if(fs::exists(guideJsonPath()))
            writeFile(fs::path(guideJsonPath().string()+".bak"),readFile(guideJsonPath(),4<<20));
        writeFile(guideJsonPath(),text);
    }catch(const std::exception&){}
}
static void guideLoad(){
    if(guideLoaded)return;
    guideLoaded=true;
    guideEntries.clear();
    auto parseFile=[&](const fs::path& p)->bool{
        if(!fs::exists(p))return false;
        try{
            J doc=J::parse(readFile(p,4<<20));
            if(!doc.is_object()||!doc.contains("entries")||!doc["entries"].is_array())return false;
            int version=doc.value("version",1);
            std::map<int,GuideEntry> parsed;
            for(const auto& e:doc["entries"]){
                GuideEntry g;
                g.id=e.value("id",0);
                if(g.id<1||g.id>80)continue;
                g.name=e.value("name",S{});
                g.defeated=e.value("defeated",false);
                g.seenAt=e.value("seenAt",(long long)0);
                g.seenChapter=e.value("seenChapter",-1);
                g.defeatAt=e.value("defeatAt",(long long)0);
                g.defeatChapter=e.value("defeatChapter",-1);
                g.sprW=e.value("spriteW",0);g.sprH=e.value("spriteH",0);
                g.front=e.value("front",false);
                if(version<guideSchemaVersion){g.sprW=0;g.sprH=0;}
                if(e.contains("stats")&&e["stats"].is_object()){
                    const auto& s=e["stats"];
                    g.stats.hp=s.value("hp",-1);g.stats.sp=s.value("sp",-1);
                    g.stats.atk=s.value("atk",-1);g.stats.def=s.value("def",-1);
                }
                if(g.name.empty())g.name=guideSpeciesName(g.id);
                if(g.sprW<=0||g.sprH<=0){
                    g.sprW=0;g.sprH=0;
                }else{
                    // Drop a stale sprite file left by an interrupted write.
                    std::error_code ec;
                    auto file=guideSpriteDir()/("spr_"+std::to_string(g.id)+".rgba");
                    if(!fs::exists(file,ec)||fs::file_size(file,ec)!=size_t(g.sprW)*size_t(g.sprH)*4){
                        g.sprW=0;g.sprH=0;
                    }
                }
                parsed[g.id]=g;
            }
            guideEntries=std::move(parsed);
            return true;
        }catch(const std::exception&){return false;}
    };
    if(!parseFile(guideJsonPath()))parseFile(fs::path(guideJsonPath().string()+".bak"));
}
static void guideMarkSeen(int id,int chapter){
    if(id<1||id>80)return;
    guideLoad();guideMonsLoad();
    if(!guideMonsValid(id))return;
    auto it=guideEntries.find(id);
    if(it==guideEntries.end()){
        GuideEntry g;g.id=id;g.name=guideSpeciesName(id);
        g.seenAt=guideNow();g.seenChapter=chapter;
        guideWritePendingSprite(id,g);
        guideEntries[id]=std::move(g);
        guideSave();
        return;
    }
    if(guideUpdateSprite(id,it->second))guideSave();
}
static void guideMarkDefeated(int id,int chapter){
    if(id<1||id>80)return;
    guideLoad();guideMonsLoad();
    if(!guideMonsValid(id))return;
    auto it=guideEntries.find(id);
    if(it==guideEntries.end()){
        guideMarkSeen(id,chapter);
        it=guideEntries.find(id);
        if(it==guideEntries.end())return;
    }
    auto& g=it->second;
    if(g.defeated)return;                    // only the first defeat feeds the stats
    g.defeated=true;g.defeatAt=guideNow();g.defeatChapter=chapter;
    const auto& raw=guideMonsRaw[size_t(id)];
    g.stats.hp=int(raw[24])|(int(raw[25])<<8);   // MONS max HP
    g.stats.sp=int(raw[26])|(int(raw[27])<<8);   // MONS max SP
    g.stats.atk=int(raw[44]);                    // MONS attack (verified: 0=battle attack)
    g.stats.def=int(raw[52]);                    // MONS defense (verified: 0=battle defense)
    guideUpdateSprite(id,g);
    guideSave();
}
static void guideNoteDiscOpen(const S& key){
    if(key=="BTL/D/MONS.DAT"){
        guideWantEnemySheet=true;
        guidePendingFrameOk=false;
        guidePendingFrame=GuideFrame{};
    }
}
static void guideNoteDiscRead(U lba,const S& data,bool englishModule){
    if(!guideWantEnemySheet||data.size()<32)return;
    if(B(data[0])!=0x10||B(data[1])!=0||B(data[2])!=0||B(data[3])!=0)return;
    // The enemy battle sheet is a raw read inside the SC. archive (party
    // textures in PTY/T are named-file reads and are ignored here).
    bool inSc=false;
    try{
        auto& files=module(englishModule).files;
        auto it=files.find("SC.");
        if(it!=files.end()){
            U scLba=it->at(0).get<U>();
            size_t scSize=it->at(1).get<size_t>();
            U scEnd=scLba+U((scSize+2047)/2048);
            inSc=lba>=scLba&&lba<scEnd;
        }
    }catch(const std::exception&){}
    if(!inSc)return;
    GuideFrame f;
    if(guideTimFrame(data,f)){
        guidePendingFrame=std::move(f);
        guidePendingFrameOk=true;
        guideWantEnemySheet=false;
    }
}
static void guideObserve(const B* ram,int mode,int chapter){
    if(mode==6){
        if(!guideInBattle){
            guideInBattle=true;guideBattleIds.clear();guideLastEnemyId=-1;guideLastEnemyHp=0;
        }
        guideLoad();guideMonsLoad();
        for(int slot=0;slot<8;slot++){
            const B* rec=ram+0xbe3b0+size_t(slot)*84;
            int id=rec[20];
            if(!guideMonsValid(id))continue;
            if(memcmp(rec+20,guideMonsRaw[size_t(id)].data()+20,64)!=0)continue;
            guideBattleIds.insert(id);
            guideMarkSeen(id,chapter);
        }
        const B* rt=ram+0xb5d18;
        int id=int(rt[20])|(int(rt[21])<<8);
        if(guideMonsValid(id)){
            int hp=int((short)(unsigned(rt[30])|(unsigned(rt[31])<<8)));
            guideBattleIds.insert(id);
            guideMarkSeen(id,chapter);
            guideLastEnemyId=id;guideLastEnemyHp=hp;
            if(hp<=0)guideMarkDefeated(id,chapter);
        }
    }else if(guideInBattle){
        guideInBattle=false;
        if(guideLastEnemyId>=1&&guideLastEnemyHp<=0)
            for(int id:guideBattleIds)guideMarkDefeated(id,chapter);
        guideBattleIds.clear();guideLastEnemyId=-1;guideLastEnemyHp=0;
        guideWantEnemySheet=false;
        guidePendingFrameOk=false;
        guidePendingFrame=GuideFrame{};
    }
}
static J guideStateJson(){
    guideLoad();guideMonsLoad();
    J entries=J::array();
    int seen=0,defeated=0;
    for(int id=1;id<=80;id++){
        auto it=guideEntries.find(id);
        bool isSeen=it!=guideEntries.end();
        J e={{"id",id},{"seen",isSeen}};
        if(isSeen){
            const auto& g=it->second;++seen;
            e["name"]=g.name;e["defeated"]=g.defeated;
            e["seenAt"]=g.seenAt;e["seenChapter"]=g.seenChapter;
            if(g.defeated){
                ++defeated;
                e["defeatAt"]=g.defeatAt;e["defeatChapter"]=g.defeatChapter;
                e["stats"]={{"hp",g.stats.hp},{"sp",g.stats.sp},{"atk",g.stats.atk},{"def",g.stats.def}};
            }
            if(g.sprW>0&&g.sprH>0)e["sprite"]={{"w",g.sprW},{"h",g.sprH}};
        }
        entries.push_back(e);
    }
    return J{{"schema","london-guide-enemies-v1"},{"version",guideSchemaVersion},{"scope","profile"},
             {"total",80},{"seen",seen},{"defeated",defeated},{"entries",entries}};
}
