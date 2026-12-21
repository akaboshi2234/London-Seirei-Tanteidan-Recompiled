// In-game guide section: original walkthrough, lost-item checklist and a
// hand-drawn London map. Data lives in docs/guide (guide.json + one locale
// file per launcher language); nothing here comes from an external guide.
    struct GuideStep{Str id,textKey;std::vector<Str> locations;};
    struct GuideChapter{Str id,titleKey,summaryKey,tipKey;int number=0;std::vector<GuideStep> steps;std::vector<Str> sideCases;};
    struct GuideSide{Str id,titleKey,howKey;json reward=json::object();int chapter=0;};
    struct GuideNode{Str id,kind,parent,gameLabel;float x=0,y=0;};
    struct GuideMetro{Str id,node,nameKey;float x=0,y=0;};
    struct GuidePoi{Str id,node,nameKey;int chapter=0;};
    struct GuideLost{Str id,location,item,howKey;int chapter=0,money=0;bool isMoney=false;};
    struct GuidePickup{Str id,location,item;int chapter=0,qty=1;};
    struct GuideData{
        bool loaded=false;
        Str error;
        json root;
        std::map<Str,json> locales;
        std::vector<Str> languages;
        std::vector<GuideChapter> chapters;
        std::vector<GuideSide> sideCases;
        std::map<Str,int> sideIndex;
        std::vector<GuideNode> nodes;
        std::map<Str,int> nodeIndex;
        std::vector<GuideMetro> metro;
        std::map<Str,int> metroIndex;
        std::vector<GuidePoi> pois;
        std::vector<GuideLost> lost;
        std::vector<GuidePickup> pickups;
        std::vector<Str> items;
        std::vector<std::pair<int,int>> edges;
        std::vector<std::vector<int>> neighbors;
        std::vector<std::pair<int,int>> metroEdges;
        std::vector<std::vector<int>> nodePois,nodeLost,nodePickups;
        std::vector<std::vector<std::pair<int,int>>> nodeSteps;
        float canvasW=1000.f,canvasH=700.f;
    } guide;
    bool guideTried=false;
    json guideState=json::object();
    int guideTab=0,guideChapter=0,guideLostChapter=-1;
    std::array<char,160> guideSearch{};
    int guideMapHover=-1,guideMapHoverPoi=-1,guideMapHoverMetro=-1;
    Str guideMapSel,guideMapCenterId,guideHighlightStep,guideScrollStep;
    float guideMapZoom=1.f;
    ImVec2 guideMapPan{0,0};

    static bool guideKey(const json& j,const char* key,Str& out){
        if(!j.is_object())return false;
        auto it=j.find(key);
        if(it==j.end()||!it->is_string())return false;
        out=it->get<Str>();
        return true;
    }
    static Str guideNum(int n){return std::to_string(n);}
    static unsigned guideNextCp(const Str& s,size_t& i){
        unsigned c=(unsigned char)s[i];
        if(c<0x80){++i;return c;}
        int n=(c>>5)==6?2:(c>>4)==14?3:(c>>3)==30?4:1;
        unsigned cp=n==1?c:c&(0xFFu>>(n+1));
        for(int k=1;k<n&&i+size_t(k)<s.size();++k)cp=(cp<<6)|((unsigned char)s[i+size_t(k)]&0x3Fu);
        i+=size_t(n);
        return cp;
    }
    static void guidePushCp(Str& out,unsigned cp){
        if(cp<0x80)out.push_back(char(cp));
        else if(cp<0x800){out.push_back(char(0xC0|(cp>>6)));out.push_back(char(0x80|(cp&0x3F)));}
        else if(cp<0x10000){out.push_back(char(0xE0|(cp>>12)));out.push_back(char(0x80|((cp>>6)&0x3F)));out.push_back(char(0x80|(cp&0x3F)));}
        else{out.push_back(char(0xF0|(cp>>18)));out.push_back(char(0x80|((cp>>12)&0x3F)));out.push_back(char(0x80|((cp>>6)&0x3F)));out.push_back(char(0x80|(cp&0x3F)));}
    }
    // Lowercase and strip common Latin accents so "relogio" finds "Relógio".
    static Str guideFold(const Str& s){
        Str out;out.reserve(s.size());
        for(size_t i=0;i<s.size();){
            unsigned cp=guideNextCp(s,i);
            unsigned low=cp;
            if(cp>=0x41&&cp<=0x5A)low=cp+32;
            else if(cp>=0xC0&&cp<=0xDE&&cp!=0xD7)low=cp+32;
            switch(low){
            case 0xE0:case 0xE1:case 0xE2:case 0xE3:case 0xE4:case 0xE5:low='a';break;
            case 0xE7:low='c';break;
            case 0xE8:case 0xE9:case 0xEA:case 0xEB:low='e';break;
            case 0xEC:case 0xED:case 0xEE:case 0xEF:low='i';break;
            case 0xF1:low='n';break;
            case 0xF2:case 0xF3:case 0xF4:case 0xF5:case 0xF6:case 0xF8:low='o';break;
            case 0xF9:case 0xFA:case 0xFB:case 0xFC:low='u';break;
            case 0xFD:case 0xFF:low='y';break;
            case 0x153:low='o';break;
            case 0x2018:case 0x2019:low='\'';break;
            case 0x201C:case 0x201D:low='"';break;
            case 0x2013:case 0x2014:low='-';break;
            case 0x3000:low=' ';break;
            }
            guidePushCp(out,low);
        }
        return out;
    }
    void guideLoadState(const json& config){
        guideState=json::object();
        if(config.is_object()&&config.contains("guide")&&config["guide"].is_object())guideState=config["guide"];
        json found=json::array();
        if(guideState.contains("found")&&guideState["found"].is_array())
            for(auto& v:guideState["found"])if(v.is_string()&&!v.get_ref<const Str&>().empty())found.push_back(v.get_ref<const Str&>());
        guideState["found"]=std::move(found);
        int chapter=0;
        if(guideState.contains("chapter")&&guideState["chapter"].is_number_integer())chapter=guideState["chapter"].get<int>();
        guideState["chapter"]=std::clamp(chapter,0,19);
        bool spoilers=false;
        if(guideState.contains("spoilers")&&guideState["spoilers"].is_boolean())spoilers=guideState["spoilers"].get<bool>();
        guideState["spoilers"]=spoilers;
        guideChapter=guideState["chapter"].get<int>();
    }
    bool guideLoad(){
        if(guide.loaded)return true;
        if(guideTried)return false;
        guideTried=true;
        guide=GuideData{};
        try{
            fs::path dir;
            for(const char* candidate:{"docs/guide","../docs/guide","../../docs/guide"}){
                std::error_code ec;
                if(fs::is_regular_file(fs::path(candidate)/"guide.json",ec)){dir=candidate;break;}
            }
            if(dir.empty())throw std::runtime_error("missing guide.json");
            json doc;
            {
                std::ifstream in(dir/"guide.json");
                if(!in)throw std::runtime_error("cannot open guide.json");
                in>>doc;
            }
            if(!doc.is_object())throw std::runtime_error("guide.json must be an object");
            Str schema;
            if(!guideKey(doc,"schema",schema)||schema!="london-guide-v1")
                throw std::runtime_error("unsupported guide schema");
            guide.root=doc;
            if(doc.contains("map")&&doc["map"].is_object()){
                const auto& mp=doc["map"];
                if(mp.contains("canvas")&&mp["canvas"].is_object()){
                    guide.canvasW=mp["canvas"].value("width",1000.f);
                    guide.canvasH=mp["canvas"].value("height",700.f);
                }
            }
            if(guide.canvasW<100.f||guide.canvasH<100.f)throw std::runtime_error("bad map canvas");
            if(!doc.contains("languages")||!doc["languages"].is_array())throw std::runtime_error("missing languages");
            for(auto& l:doc["languages"]){
                if(!l.is_string())throw std::runtime_error("bad language entry");
                Str code=l.get<Str>();
                guide.languages.push_back(code);
                json loc;
                {
                    std::ifstream in(dir/"locales"/(code+".json"));
                    if(!in)throw std::runtime_error("missing guide locale "+code);
                    in>>loc;
                }
                if(!loc.is_object())throw std::runtime_error("bad guide locale "+code);
                for(auto& [k,v]:loc.items())
                    if(!v.is_string())throw std::runtime_error("non-string guide key "+code+":"+k);
                guide.locales[code]=std::move(loc);
            }
            if(!guide.locales.contains("pt-BR"))throw std::runtime_error("missing pt-BR guide locale");
            if(!doc.contains("chapters")||!doc["chapters"].is_array())throw std::runtime_error("missing chapters");
            for(auto& c:doc["chapters"]){
                GuideChapter ch;
                if(!c.is_object()||!guideKey(c,"id",ch.id)||!guideKey(c,"titleKey",ch.titleKey)||
                   !guideKey(c,"summaryKey",ch.summaryKey)||!c.contains("number")||!c["number"].is_number_integer())
                    throw std::runtime_error("bad chapter entry");
                ch.number=c["number"].get<int>();
                if(ch.number!=int(guide.chapters.size()))throw std::runtime_error("chapters must be 0..19 in order");
                if(c.contains("tipKey")&&c["tipKey"].is_string())ch.tipKey=c["tipKey"].get<Str>();
                if(c.contains("steps")&&c["steps"].is_array()){
                    for(auto& s:c["steps"]){
                        GuideStep st;
                        if(!s.is_object()||!guideKey(s,"id",st.id)||!guideKey(s,"textKey",st.textKey))
                            throw std::runtime_error("bad step in "+ch.id);
                        if(s.contains("locations")&&s["locations"].is_array())
                            for(auto& l:s["locations"])if(l.is_string())st.locations.push_back(l.get<Str>());
                        ch.steps.push_back(std::move(st));
                    }
                }
                if(c.contains("sideCases")&&c["sideCases"].is_array())
                    for(auto& sid:c["sideCases"])if(sid.is_string())ch.sideCases.push_back(sid.get<Str>());
                guide.chapters.push_back(std::move(ch));
            }
            if(guide.chapters.size()!=doc.value("chapterCount",int(guide.chapters.size())))
                throw std::runtime_error("chapterCount mismatch");
            if(guide.chapters.empty())throw std::runtime_error("no chapters");
            if(doc.contains("items")&&doc["items"].is_array())
                for(auto& it:doc["items"])if(it.is_string())guide.items.push_back(it.get<Str>());
            if(!doc.contains("sideCases")||!doc["sideCases"].is_array())throw std::runtime_error("missing side cases");
            for(auto& s:doc["sideCases"]){
                GuideSide sc;
                if(!s.is_object()||!guideKey(s,"id",sc.id)||!guideKey(s,"titleKey",sc.titleKey)||
                   !guideKey(s,"howKey",sc.howKey)||!s.contains("chapter")||!s["chapter"].is_number_integer())
                    throw std::runtime_error("bad side case");
                sc.chapter=s["chapter"].get<int>();
                if(s.contains("reward")&&s["reward"].is_object())sc.reward=s["reward"];
                guide.sideIndex[sc.id]=int(guide.sideCases.size());
                guide.sideCases.push_back(std::move(sc));
            }
            if(!doc.contains("map")||!doc["map"].is_object())throw std::runtime_error("missing map");
            const auto& mp=doc["map"];
            if(!mp.contains("nodes")||!mp["nodes"].is_array())throw std::runtime_error("missing map nodes");
            for(auto& n:mp["nodes"]){
                GuideNode node;
                if(!n.is_object()||!guideKey(n,"id",node.id)||!guideKey(n,"kind",node.kind)||
                   !n.contains("x")||!n.contains("y")||!n["x"].is_number()||!n["y"].is_number())
                    throw std::runtime_error("bad map node");
                node.x=n["x"].get<float>();node.y=n["y"].get<float>();
                if(n.contains("parent")&&n["parent"].is_string())node.parent=n["parent"].get<Str>();
                if(n.contains("gameLabel")&&n["gameLabel"].is_string())node.gameLabel=n["gameLabel"].get<Str>();
                if(guide.nodeIndex.contains(node.id))throw std::runtime_error("duplicate map node "+node.id);
                guide.nodeIndex[node.id]=int(guide.nodes.size());
                guide.nodes.push_back(std::move(node));
            }
            if(guide.nodes.empty())throw std::runtime_error("empty map");
            guide.neighbors.resize(guide.nodes.size());
            guide.nodePois.resize(guide.nodes.size());
            guide.nodeLost.resize(guide.nodes.size());
            guide.nodePickups.resize(guide.nodes.size());
            guide.nodeSteps.resize(guide.nodes.size());
            if(mp.contains("edges")&&mp["edges"].is_array()){
                for(auto& e:mp["edges"]){
                    if(!e.is_array()||e.size()!=2||!e[0].is_string()||!e[1].is_string())
                        throw std::runtime_error("bad map edge");
                    auto a=guide.nodeIndex.find(e[0].get<Str>()),b=guide.nodeIndex.find(e[1].get<Str>());
                    if(a==guide.nodeIndex.end()||b==guide.nodeIndex.end())throw std::runtime_error("edge uses unknown node");
                    guide.edges.push_back({a->second,b->second});
                    if(a->second!=b->second){
                        guide.neighbors[a->second].push_back(b->second);
                        guide.neighbors[b->second].push_back(a->second);
                    }
                }
            }
            if(mp.contains("metro")&&mp["metro"].is_array()){
                for(auto& m:mp["metro"]){
                    GuideMetro st;
                    if(!m.is_object()||!guideKey(m,"id",st.id)||!guideKey(m,"nameKey",st.nameKey))
                        throw std::runtime_error("bad metro station");
                    if(m.contains("node")&&m["node"].is_string())st.node=m["node"].get<Str>();
                    guide.metroIndex[st.id]=int(guide.metro.size());
                    guide.metro.push_back(std::move(st));
                }
            }
            if(mp.contains("metroEdges")&&mp["metroEdges"].is_array()){
                for(auto& e:mp["metroEdges"]){
                    if(!e.is_array()||e.size()!=2||!e[0].is_string()||!e[1].is_string())
                        throw std::runtime_error("bad metro edge");
                    auto a=guide.metroIndex.find(e[0].get<Str>()),b=guide.metroIndex.find(e[1].get<Str>());
                    if(a==guide.metroIndex.end()||b==guide.metroIndex.end())throw std::runtime_error("metro edge uses unknown station");
                    guide.metroEdges.push_back({a->second,b->second});
                }
            }
            for(size_t i=0;i<guide.metro.size();i++){
                auto& m=guide.metro[i];
                if(!m.node.empty()){
                    auto it=guide.nodeIndex.find(m.node);
                    if(it==guide.nodeIndex.end())throw std::runtime_error("metro uses unknown node "+m.node);
                    m.x=guide.nodes[it->second].x;m.y=guide.nodes[it->second].y;
                }
            }
            // Stations without a map node sit at the average of their neighbours.
            for(int pass=0;pass<2;pass++){
                for(size_t i=0;i<guide.metro.size();i++){
                    auto& m=guide.metro[i];
                    if(!m.node.empty())continue;
                    float sx=0,sy=0;int n=0;
                    for(auto& e:guide.metroEdges){
                        int other=e.first==int(i)?e.second:e.second==int(i)?e.first:-1;
                        if(other<0)continue;
                        const auto& o=guide.metro[other];
                        if(!o.node.empty()||pass>0){sx+=o.x;sy+=o.y;++n;}
                    }
                    m.x=n?sx/n:guide.canvasW*0.5f;
                    m.y=n?sy/n:guide.canvasH*0.5f;
                }
            }
            if(mp.contains("pois")&&mp["pois"].is_array()){
                for(auto& p:mp["pois"]){
                    GuidePoi poi;
                    if(!p.is_object()||!guideKey(p,"id",poi.id)||!guideKey(p,"node",poi.node)||!guideKey(p,"nameKey",poi.nameKey))
                        throw std::runtime_error("bad poi");
                    poi.chapter=p.value("chapter",0);
                    auto it=guide.nodeIndex.find(poi.node);
                    if(it==guide.nodeIndex.end())throw std::runtime_error("poi uses unknown node "+poi.node);
                    guide.nodePois[it->second].push_back(int(guide.pois.size()));
                    guide.pois.push_back(std::move(poi));
                }
            }
            if(doc.contains("lostItems")&&doc["lostItems"].is_array()){
                for(auto& l:doc["lostItems"]){
                    GuideLost li;
                    if(!l.is_object()||!guideKey(l,"id",li.id)||!guideKey(l,"howKey",li.howKey)||
                       !l.contains("chapter")||!l["chapter"].is_number_integer()||!l.contains("location")||!l["location"].is_string())
                        throw std::runtime_error("bad lost item");
                    li.chapter=l["chapter"].get<int>();
                    li.location=l["location"].get<Str>();
                    if(l.contains("item")&&l["item"].is_string())li.item=l["item"].get<Str>();
                    if(l.contains("money")&&l["money"].is_number_integer()){li.money=l["money"].get<int>();li.isMoney=true;}
                    if(li.item.empty()&&!li.isMoney)throw std::runtime_error("lost item without item/money "+li.id);
                    auto it=guide.nodeIndex.find(li.location);
                    if(it==guide.nodeIndex.end())throw std::runtime_error("lost item uses unknown location "+li.location);
                    guide.nodeLost[it->second].push_back(int(guide.lost.size()));
                    guide.lost.push_back(std::move(li));
                }
            }
            if(doc.contains("pickups")&&doc["pickups"].is_array()){
                for(auto& p:doc["pickups"]){
                    GuidePickup pk;
                    if(!p.is_object()||!guideKey(p,"item",pk.item)||!p.contains("chapter")||!p["chapter"].is_number_integer())
                        throw std::runtime_error("bad pickup");
                    pk.chapter=p["chapter"].get<int>();
                    pk.qty=p.value("qty",1);
                    if(p.contains("location")&&p["location"].is_string())pk.location=p["location"].get<Str>();
                    pk.id="pickup:"+guideNum(int(guide.pickups.size()));
                    if(!pk.location.empty()){
                        auto it=guide.nodeIndex.find(pk.location);
                        if(it==guide.nodeIndex.end())throw std::runtime_error("pickup uses unknown location "+pk.location);
                        guide.nodePickups[it->second].push_back(int(guide.pickups.size()));
                    }
                    guide.pickups.push_back(std::move(pk));
                }
            }
            std::set<Str> itemSet(guide.items.begin(),guide.items.end());
            for(auto& sc:guide.sideCases)
                if(sc.reward.contains("item")&&sc.reward["item"].is_string()&&!itemSet.contains(sc.reward["item"].get<Str>()))
                    throw std::runtime_error("side reward uses unknown item");
            for(size_t ci=0;ci<guide.chapters.size();ci++){
                const auto& ch=guide.chapters[ci];
                for(size_t si=0;si<ch.steps.size();si++){
                    const auto& st=ch.steps[si];
                    for(auto& loc:st.locations){
                        auto it=guide.nodeIndex.find(loc);
                        if(it==guide.nodeIndex.end())throw std::runtime_error("step uses unknown location "+loc);
                        auto& refs=guide.nodeSteps[it->second];
                        std::pair<int,int> ref{int(ci),int(si)};
                        if(std::find(refs.begin(),refs.end(),ref)==refs.end())refs.push_back(ref);
                    }
                }
                for(auto& sid:ch.sideCases)
                    if(!guide.sideIndex.contains(sid))throw std::runtime_error("chapter uses unknown side case "+sid);
            }
            // Parent links and step references must be valid too.
            for(auto& n:guide.nodes)
                if(!n.parent.empty()&&!guide.nodeIndex.contains(n.parent))
                    throw std::runtime_error("node parent unknown for "+n.id);
            guide.loaded=true;
            guide.error.clear();
            return true;
        }catch(const std::exception& e){
            guide.loaded=false;
            guide.error=e.what();
            return false;
        }
    }
    const char* gtr(const Str& key) const{
        if(auto it=guide.locales.find(localeId);it!=guide.locales.end()){
            auto f=it->second.find(key);
            if(f!=it->second.end()&&f->is_string())return f->get_ref<const Str&>().c_str();
        }
        if(auto it=guide.locales.find("pt-BR");it!=guide.locales.end()){
            auto f=it->second.find(key);
            if(f!=it->second.end()&&f->is_string())return f->get_ref<const Str&>().c_str();
        }
        return "?";
    }
    Str gfmt(const Str& key,long long value){
        Str out=gtr(key);
        auto pos=out.find("{n}");
        if(pos!=Str::npos)out.replace(pos,3,std::to_string(value));
        return out;
    }
    Str guideLocName(const Str& id){return gtr("loc."+id+".name");}
    Str guideItemName(const Str& id){return gtr("item."+id+".name");}
    Str guideChapterLabel(int number){
        if(number<=0)return gtr("ui.prologue");
        return gfmt("ui.chapterOf",number);
    }
    int guideCurrentChapter()const{
        int chapter=0;
        if(guideState.is_object()&&guideState.contains("chapter")&&guideState["chapter"].is_number_integer())
            chapter=guideState["chapter"].get<int>();
        return std::clamp(chapter,0,19);
    }
    bool guideShowSpoilers()const{
        return guideState.is_object()&&guideState.contains("spoilers")&&guideState["spoilers"].is_boolean()&&guideState["spoilers"].get<bool>();
    }
    void guideSetSpoilers(bool value){guideState["spoilers"]=value;store();}
    void guideSetCurrentChapter(int number){
        guideState["chapter"]=std::clamp(number,0,19);store();
    }
    bool guideFound(const Str& id)const{
        if(!guideState.contains("found")||!guideState["found"].is_array())return false;
        for(auto& v:guideState["found"])if(v.is_string()&&v.get_ref<const Str&>()==id)return true;
        return false;
    }
    void guideSetFound(const Str& id,bool on){
        json out=json::array();bool had=false;
        if(guideState.contains("found")&&guideState["found"].is_array())
            for(auto& v:guideState["found"]){
                if(!v.is_string())continue;
                const auto& s=v.get_ref<const Str&>();
                if(s==id){had=true;continue;}
                out.push_back(s);
            }
        if(on&&!had)out.push_back(id);
        guideState["found"]=std::move(out);
        store();
    }
    static bool guideWide(unsigned cp){
        // Ignorables and zero-width code points that should not need a glyph.
        return cp<0x21||(cp>=0x7F&&cp<=0xA0)||cp==0xAD||(cp>=0x200B&&cp<=0x200F)||cp==0x2060||cp==0xFEFF||(cp>=0x202A&&cp<=0x202E);
    }
    bool guideMatch(const Str& query,const Str& haystack)const{
        if(query.empty())return true;
        Str q=query;while(!q.empty()&&q.front()==' ')q.erase(q.begin());
        while(!q.empty()&&q.back()==' ')q.pop_back();
        if(q.empty())return true;
        return guideFold(haystack).find(guideFold(q))!=Str::npos;
    }
    Str guideRewardText(const json& reward){
        if(!reward.is_object())return gtr("ui.rewardNone");
        if(reward.contains("pounds")&&reward["pounds"].is_number_integer())
            return gfmt("ui.rewardPounds",reward["pounds"].get<long long>());
        if(reward.contains("item")&&reward["item"].is_string()){
            Str name=guideItemName(reward["item"].get<Str>());
            int qty=reward.value("qty",1);
            if(qty>1)name+=" ×"+std::to_string(qty);
            return name;
        }
        return gtr("ui.rewardNone");
    }
    bool guideChapterBlocked(int chapterIndex)const{
        if(chapterIndex<0||chapterIndex>=int(guide.chapters.size()))return false;
        return guide.chapters[chapterIndex].number>guideCurrentChapter()&&!guideShowSpoilers();
    }
    void guideSelectNode(const Str& id,bool center){
        guideMapSel=id;
        if(center)guideMapCenterId=id;
    }
    void guideCycleNode(int dir){
        if(guide.nodes.empty())return;
        int n=int(guide.nodes.size()),cur=-1;
        for(int i=0;i<n;i++)if(guide.nodes[i].id==guideMapSel){cur=i;break;}
        int next=cur<0?(dir>0?0:n-1):(cur+dir+n)%n;
        guideSelectNode(guide.nodes[next].id,true);
    }
    void guideOpenLocation(const Str& nodeId){
        guideTab=2;
        guideSelectNode(nodeId,true);
    }
    void guideOpenStep(int chapterIndex,const Str& stepId){
        guideTab=0;
        guideChapter=std::clamp(chapterIndex,0,int(guide.chapters.size())-1);
        guideHighlightStep=stepId;
        guideScrollStep=stepId;
    }
    ImU32 guideU32(int r,int g,int b,int a=255){return IM_COL32(r,g,b,a);}
    // Small vector icons shared by the map and its legend.
    void guideGlyph(ImDrawList* d,int shape,ImVec2 p,float r,ImU32 fill,ImU32 border){
        switch(shape){
        case 0:{
            d->AddCircleFilled(p,r,fill,18);
            d->AddCircle(p,r,border,18,1.8f);
            d->AddCircleFilled(p,r*.32f,guideU32(248,224,164),10);
            break;
        }
        case 1:{
            float q=r*.78f;
            d->AddRectFilled({p.x-q,p.y-q},{p.x+q,p.y+q},fill,2.f);
            d->AddRect({p.x-q,p.y-q},{p.x+q,p.y+q},border,2.f,0,1.5f);
            break;
        }
        case 2:{
            ImVec2 pts[6];
            for(int i=0;i<6;i++){
                float a=-3.14159265f/2.f+float(i)*3.14159265f/3.f;
                pts[i]={p.x+std::cos(a)*r,p.y+std::sin(a)*r};
            }
            d->AddConvexPolyFilled(pts,6,fill);
            d->AddPolyline(pts,6,border,ImDrawFlags_Closed,1.6f);
            d->AddCircleFilled(p,r*.25f,guideU32(244,214,160),8);
            break;
        }
        case 3:{
            d->AddQuadFilled({p.x,p.y-r},{p.x+r,p.y},{p.x,p.y+r},{p.x-r,p.y},fill);
            d->AddQuad({p.x,p.y-r},{p.x+r,p.y},{p.x,p.y+r},{p.x-r,p.y},border,1.6f);
            break;
        }
        default:{
            d->AddCircleFilled(p,r,guideU32(12,26,23),18);
            d->AddCircle(p,r,border,18,1.8f);
            d->AddRectFilled({p.x-r*.55f,p.y-1.5f},{p.x+r*.55f,p.y+1.5f},border,1.f);
            break;
        }
        }
    }
    int guideKindShape(const Str& kind)const{
        if(kind=="district")return 0;
        if(kind=="room")return 1;
        if(kind=="underground")return 2;
        return 3;
    }
    void guideDashed(ImDrawList* d,ImVec2 a,ImVec2 b,ImU32 col,float thick,float dash,float gap){
        float dx=b.x-a.x,dy=b.y-a.y,len=std::sqrt(dx*dx+dy*dy);
        if(len<1.f)return;
        dx/=len;dy/=len;
        for(float t=0;t<len;t+=dash+gap){
            float e=std::min(len,t+dash);
            d->AddLine({a.x+dx*t,a.y+dy*t},{a.x+dx*e,a.y+dy*e},col,thick);
        }
    }
    void guideChips(const std::vector<Str>& locations){
        const float gap=GetStyle().ItemSpacing.x;
        float startX=GetCursorScreenPos().x;
        float right=startX+GetContentRegionAvail().x;
        float lastRight=startX;
        bool first=true;
        for(size_t i=0;i<locations.size();i++){
            Str label=guideLocName(locations[i]);
            float w=CalcTextSize(label.c_str()).x+GetStyle().FramePadding.x*2.f;
            if(!first&&lastRight+gap+w<=right)SameLine();
            PushID(int(i));
            PushStyleVar(ImGuiStyleVar_FramePadding,{10,4});
            if(Button(label.c_str()))guideOpenLocation(locations[i]);
            PopStyleVar();
            PopID();
            lastRight=GetItemRectMax().x;
            first=false;
        }
    }
    void guideFlowButtons(const std::vector<int>& indices,const char* idPrefix){
        const float gap=GetStyle().ItemSpacing.x;
        float startX=GetCursorScreenPos().x;
        float right=startX+GetContentRegionAvail().x;
        float lastRight=startX;
        bool first=true;
        for(size_t k=0;k<indices.size();k++){
            int idx=indices[k];
            Str label=guideLocName(guide.nodes[idx].id);
            float w=CalcTextSize(label.c_str()).x+GetStyle().FramePadding.x*2.f;
            if(!first&&lastRight+gap+w<=right)SameLine();
            PushID(idPrefix);
            PushID(int(k));
            PushStyleVar(ImGuiStyleVar_FramePadding,{10,4});
            if(Button(label.c_str()))guideSelectNode(guide.nodes[idx].id,true);
            PopStyleVar();
            PopID();
            PopID();
            lastRight=GetItemRectMax().x;
            first=false;
        }
    }
    void guideCallout(const char* labelKey,const char* text){
        PushStyleVar(ImGuiStyleVar_CellPadding,{10,8});
        if(BeginTable("##guideCallout",1,ImGuiTableFlags_RowBg|ImGuiTableFlags_SizingStretchSame|ImGuiTableFlags_BordersInnerV)){
            TableSetupColumn("c",ImGuiTableColumnFlags_WidthStretch);
            TableNextRow();
            TableSetBgColor(ImGuiTableBgTarget_RowBg0,IM_COL32(68,54,30,205));
            TableNextColumn();
            TextColored({1,.77f,.44f,1},"%s",gtr(labelKey));
            PushTextWrapPos(0.f);
            TextWrapped("%s",text);
            PopTextWrapPos();
            EndTable();
        }
        PopStyleVar();
    }
    void guidePage(){
        const ImVec4 gold{1,.77f,.44f,1};
        if(!guideLoad()){
            TextColored(gold,"%s",tr("guide"));
            TextWrapped("docs/guide/guide.json: %s",guide.error.empty()?"unavailable":guide.error.c_str());
            return;
        }
        // Consistent, readable controls inside the guide (checkbox, search,
        // combo and scrollbars) while keeping the dark green/gold palette.
        PushStyleVar(ImGuiStyleVar_FrameBorderSize,1.0f);
        PushStyleColor(ImGuiCol_FrameBg,ImVec4(.04f,.095f,.08f,1));
        PushStyleColor(ImGuiCol_FrameBgHovered,ImVec4(.07f,.15f,.125f,1));
        PushStyleColor(ImGuiCol_FrameBgActive,ImVec4(.10f,.21f,.17f,1));
        PushStyleColor(ImGuiCol_Border,ImVec4(.74f,.60f,.37f,.9f));
        PushStyleColor(ImGuiCol_CheckMark,ImVec4(.96f,.79f,.46f,1));
        PushStyleColor(ImGuiCol_ScrollbarBg,ImVec4(.03f,.08f,.07f,.35f));
        PushStyleColor(ImGuiCol_ScrollbarGrab,ImVec4(.42f,.38f,.26f,.85f));
        PushStyleColor(ImGuiCol_ScrollbarGrabHovered,ImVec4(.64f,.55f,.35f,.95f));
        PushStyleColor(ImGuiCol_ScrollbarGrabActive,ImVec4(.88f,.70f,.39f,1));
        const float availW=GetContentRegionAvail().x;
        const float gap=GetStyle().ItemSpacing.x;
        static const char* tabKeys[3]={"ui.tab.walkthrough","ui.tab.lostItems","ui.tab.map"};
        const float bw=std::max(80.f,(availW-2.f*gap)/3.f);
        for(int i=0;i<3;i++){
            PushID(i);
            const bool sel=guideTab==i;
            PushStyleColor(ImGuiCol_Button,ImVec4(sel?.88f:.17f,sel?.70f:.32f,sel?.39f:.25f,1));
            PushStyleColor(ImGuiCol_ButtonHovered,ImVec4(sel?1.f:.24f,sel?.84f:.43f,sel?.54f:.34f,1));
            PushStyleColor(ImGuiCol_ButtonActive,ImVec4(sel?.78f:.20f,sel?.57f:.37f,sel?.29f:.29f,1));
            if(sel)PushStyleColor(ImGuiCol_Text,ImVec4(.075f,.15f,.12f,1));
            if(Button(gtr(tabKeys[i]),{bw,38}))guideTab=i;
            PopStyleColor(sel?4:3);
            PopID();
            if(i<2)SameLine();
        }
        if(!IsAnyItemActive()){
            if(IsKeyPressed(ImGuiKey_GamepadL1,false))guideTab=(guideTab+2)%3;
            if(IsKeyPressed(ImGuiKey_GamepadR1,false))guideTab=(guideTab+1)%3;
        }
        Spacing();
        TextDisabled("%s",gtr("ui.subtitle"));
        Spacing();
        const float bodyH=std::max(160.f,GetContentRegionAvail().y);
        BeginChild("##guideBody",{0,bodyH},ImGuiChildFlags_NavFlattened);
        if(guideTab==0)guideWalkthrough();
        else if(guideTab==1)guideLostItems();
        else guideMapTab();
        EndChild();
        PopStyleColor(9);
        PopStyleVar();
    }
    void guideWalkthrough(){
        const ImVec4 gold{1,.77f,.44f,1};
        const float availW=GetContentRegionAvail().x;
        const float gap=GetStyle().ItemSpacing.x;
        int current=guideCurrentChapter();
        if(guideChapter<0||guideChapter>=int(guide.chapters.size()))guideChapter=std::clamp(current,0,int(guide.chapters.size())-1);
        TextUnformatted(gtr("ui.currentChapter"));
        SameLine();
        SetNextItemWidth(std::clamp(availW*.28f,140.f,200.f));
        PushID("guideCurChapter");
        Str curLabel=guideChapterLabel(current);
        if(BeginCombo("##cur",curLabel.c_str())){
            for(int i=0;i<int(guide.chapters.size());i++){
                Str label=guideChapterLabel(i);
                if(Selectable(label.c_str(),i==current)){
                    guideSetCurrentChapter(i);
                    current=i;
                    guideChapter=i;
                    guideScrollStep.clear();
                }
            }
            EndCombo();
        }
        PopID();
        SameLine();
        bool spoilers=guideShowSpoilers();
        if(Checkbox(gtr("ui.spoiler"),&spoilers))guideSetSpoilers(spoilers);
        Spacing();
        const float bodyH=std::max(140.f,GetContentRegionAvail().y);
        const float listW=std::clamp(availW*.24f,126.f,236.f);
        BeginChild("##guideChapters",{listW,bodyH},ImGuiChildFlags_Borders|ImGuiChildFlags_NavFlattened);
        for(int i=0;i<int(guide.chapters.size());i++){
            bool blocked=guide.chapters[i].number>current&&!guideShowSpoilers();
            Str label=guideChapterLabel(i);
            if(blocked)PushStyleColor(ImGuiCol_Text,ImVec4(.69f,.73f,.65f,1));
            if(Selectable(label.c_str(),i==guideChapter,0,{0,30})){
                guideChapter=i;
                guideScrollStep.clear();
                guideHighlightStep.clear();
            }
            if(blocked)PopStyleColor();
        }
        Dummy({0,6});
        EndChild();
        SameLine(0,gap);
        BeginChild("##guideChapterBody",{0,bodyH},ImGuiChildFlags_Borders|ImGuiChildFlags_NavFlattened);
        const auto& ch=guide.chapters[guideChapter];
        if(ch.number>current&&!guideShowSpoilers()){
            Spacing();
            PushFont(nullptr,22);
            TextColored(gold,"%s",guideChapterLabel(ch.number).c_str());
            PopFont();
            Spacing();
            TextWrapped("%s",gtr("ui.spoilerWarning"));
            Spacing();
            if(Button(gtr("ui.spoiler"),{-1,38}))guideSetSpoilers(true);
        }else{
            PushFont(nullptr,24);
            TextColored(gold,"%s",guideChapterLabel(ch.number).c_str());
            PopFont();
            PushFont(nullptr,21);
            PushTextWrapPos(0.f);
            TextWrapped("%s",gtr(ch.titleKey));
            PopTextWrapPos();
            PopFont();
            Spacing();
            PushTextWrapPos(0.f);
            TextWrapped("%s",gtr(ch.summaryKey));
            PopTextWrapPos();
            if(!ch.tipKey.empty()){
                Spacing();
                guideCallout("ui.tip",gtr(ch.tipKey));
            }
            Spacing();
            Separator();
            Spacing();
            TextColored(gold,"%s",gtr("ui.steps"));
            Spacing();
            for(size_t s=0;s<ch.steps.size();s++){
                const auto& st=ch.steps[s];
                const bool target=st.id==guideScrollStep;
                const bool highlight=st.id==guideHighlightStep;
                PushID(int(s));
                PushStyleVar(ImGuiStyleVar_CellPadding,{10,7});
                if(BeginTable("##guideStep",1,ImGuiTableFlags_RowBg|ImGuiTableFlags_SizingStretchSame|ImGuiTableFlags_BordersInnerV)){
                    TableSetupColumn("c",ImGuiTableColumnFlags_WidthStretch);
                    TableNextRow();
                    TableSetBgColor(ImGuiTableBgTarget_RowBg0,highlight?IM_COL32(48,74,50,235):IM_COL32(17,38,32,220));
                    TableNextColumn();
                    PushStyleColor(ImGuiCol_Text,gold);
                    TextUnformatted((std::to_string(s+1)+".").c_str());
                    PopStyleColor();
                    SameLine();
                    PushTextWrapPos(0.f);
                    TextWrapped("%s",gtr(st.textKey));
                    PopTextWrapPos();
                    if(!st.locations.empty()){
                        Spacing();
                        TextDisabled("%s",gtr("ui.located"));
                        guideChips(st.locations);
                    }
                    EndTable();
                }
                PopStyleVar();
                PopID();
                if(target){
                    SetScrollHereY(0.12f);
                    guideScrollStep.clear();
                }
                Spacing();
            }
            if(!ch.sideCases.empty()){
                Spacing();
                Separator();
                Spacing();
                TextColored(gold,"%s",gtr("ui.sideCases"));
                Spacing();
                for(size_t k=0;k<ch.sideCases.size();k++){
                    auto it=guide.sideIndex.find(ch.sideCases[k]);
                    if(it==guide.sideIndex.end())continue;
                    const auto& sc=guide.sideCases[it->second];
                    PushID("side");
                    PushID(int(k));
                    PushStyleVar(ImGuiStyleVar_CellPadding,{10,7});
                    if(BeginTable("##guideSide",1,ImGuiTableFlags_RowBg|ImGuiTableFlags_SizingStretchSame|ImGuiTableFlags_BordersInnerV)){
                        TableSetupColumn("c",ImGuiTableColumnFlags_WidthStretch);
                        TableNextRow();
                        TableSetBgColor(ImGuiTableBgTarget_RowBg0,IM_COL32(24,44,38,225));
                        TableNextColumn();
                        PushFont(nullptr,20);
                        TextColored(gold,"%s",gtr(sc.titleKey));
                        PopFont();
                        PushTextWrapPos(0.f);
                        TextWrapped("%s",gtr(sc.howKey));
                        PopTextWrapPos();
                        Str reward=guideRewardText(sc.reward);
                        TextDisabled("%s: %s",gtr("ui.reward"),reward.c_str());
                        EndTable();
                    }
                    PopStyleVar();
                    PopID();
                    PopID();
                    Spacing();
                }
            }
            Spacing();
            Separator();
            Spacing();
            const float navW=std::max(80.f,(GetContentRegionAvail().x-gap)*.5f);
            BeginDisabled(guideChapter<=0);
            if(Button(("← "+Str(gtr("ui.prev"))).c_str(),{navW,36})){
                guideChapter--;
                guideScrollStep.clear();
                guideHighlightStep.clear();
            }
            EndDisabled();
            SameLine(0,gap);
            BeginDisabled(guideChapter+1>=int(guide.chapters.size()));
            if(Button((Str(gtr("ui.next"))+" →").c_str(),{navW,36})){
                guideChapter++;
                guideScrollStep.clear();
                guideHighlightStep.clear();
            }
            EndDisabled();
            Spacing();
            TextDisabled("%s",gtr("ui.reference"));
        }
        Separator();
        PushTextWrapPos(0.f);
        TextDisabled("%s",gtr("ui.guideSource"));
        PopTextWrapPos();
        Dummy({0,6});
        EndChild();
    }
    void guideLostItems(){
        const ImVec4 gold{1,.77f,.44f,1};
        const float availW=GetContentRegionAvail().x;
        const float gap=GetStyle().ItemSpacing.x;
        TextUnformatted(gtr("ui.search"));
        SameLine();
        SetNextItemWidth(std::clamp(availW*.28f,130.f,280.f));
        InputText("##guideSearch",guideSearch.data(),guideSearch.size());
        SameLine();
        SetNextItemWidth(std::clamp(availW*.2f,110.f,200.f));
        Str chapterPreview=guideLostChapter<0?Str(gtr("ui.filterAll")):guideChapterLabel(guideLostChapter);
        if(BeginCombo("##guideLostChapter",chapterPreview.c_str())){
            if(Selectable(gtr("ui.filterAll"),guideLostChapter<0))guideLostChapter=-1;
            for(int i=0;i<int(guide.chapters.size());i++){
                Str label=guideChapterLabel(i);
                if(Selectable(label.c_str(),guideLostChapter==i))guideLostChapter=i;
            }
            EndCombo();
        }
        int foundLost=0,foundPick=0;
        for(auto& li:guide.lost)if(guideFound(li.id))++foundLost;
        for(auto& pk:guide.pickups)if(guideFound(pk.id))++foundPick;
        SameLine();
        BeginDisabled(foundLost==0&&foundPick==0);
        if(Button(gtr("ui.reset"))){guideState["found"]=json::array();store();foundLost=0;foundPick=0;}
        EndDisabled();
        Spacing();
        Str progress=Str(gtr("ui.progress"))+": "+std::to_string(foundLost)+" / "+std::to_string(guide.lost.size());
        TextColored(gold,"%s",progress.c_str());
        SameLine();
        PushStyleColor(ImGuiCol_PlotHistogram,ImVec4(.91f,.73f,.43f,1));
        ProgressBar(guide.lost.empty()?0.f:float(foundLost)/float(guide.lost.size()),
            {std::clamp(availW*.32f,120.f,240.f),12}, "");
        PopStyleColor();
        Spacing();
        const float bodyH=std::max(140.f,GetContentRegionAvail().y);
        BeginChild("##guideLostList",{0,bodyH},ImGuiChildFlags_Borders|ImGuiChildFlags_NavFlattened);
        const Str query=guideSearch.data();
        auto matchLost=[&](const GuideLost& li,Str& name,Str& how,Str& loc){
            name=li.isMoney?gfmt("ui.rewardPounds",li.money):guideItemName(li.item);
            how=gtr(li.howKey);
            loc=li.location.empty()?guideChapterLabel(li.chapter):guideLocName(li.location);
            if(guideLostChapter>=0&&li.chapter!=guideLostChapter)return false;
            return guideMatch(query,name+" "+how+" "+loc+" "+guideChapterLabel(li.chapter));
        };
        int shownLost=0;
        for(auto& li:guide.lost){
            Str name,how,loc;
            if(!matchLost(li,name,how,loc))continue;
            ++shownLost;
            bool found=guideFound(li.id);
            PushID(li.id.c_str());
            PushStyleVar(ImGuiStyleVar_CellPadding,{10,7});
            if(BeginTable("##guideLostRow",1,ImGuiTableFlags_RowBg|ImGuiTableFlags_SizingStretchSame|ImGuiTableFlags_BordersInnerV)){
                TableSetupColumn("c",ImGuiTableColumnFlags_WidthStretch);
                TableNextRow();
                TableSetBgColor(ImGuiTableBgTarget_RowBg0,found?IM_COL32(15,33,27,210):IM_COL32(21,44,36,228));
                TableNextColumn();
                bool state=found;
                if(Checkbox("##found",&state)){found=state;guideSetFound(li.id,state);}
                SameLine();
                if(found)PushStyleColor(ImGuiCol_Text,ImVec4(.69f,.73f,.65f,1));
                else PushStyleColor(ImGuiCol_Text,ImVec4(.98f,.93f,.81f,1));
                PushFont(nullptr,20);
                TextUnformatted(name.c_str());
                PopFont();
                PopStyleColor();
                SameLine();
                TextDisabled("%s",guideChapterLabel(li.chapter).c_str());
                if(!li.location.empty()){
                    SameLine();
                    PushID("loc");
                    PushStyleVar(ImGuiStyleVar_FramePadding,{9,3});
                    if(Button(loc.c_str()))guideOpenLocation(li.location);
                    PopStyleVar();
                    PopID();
                }
                PushTextWrapPos(0.f);
                TextDisabled("%s",how.c_str());
                PopTextWrapPos();
                EndTable();
            }
            PopStyleVar();
            PopID();
            Spacing();
        }
        if(shownLost==0){
            TextWrapped("%s",gtr(guideLostChapter>=0?"ui.noItems":"ui.noResults"));
            Spacing();
        }
        Separator();
        Spacing();
        Str pickTitle=Str(gtr("ui.pickup"))+" ("+std::to_string(foundPick)+" / "+std::to_string(guide.pickups.size())+")";
        TextColored(gold,"%s",pickTitle.c_str());
        Spacing();
        int shownPick=0;
        for(auto& pk:guide.pickups){
            Str name=guideItemName(pk.item);
            Str loc=pk.location.empty()?guideChapterLabel(pk.chapter):guideLocName(pk.location);
            if(guideLostChapter>=0&&pk.chapter!=guideLostChapter)continue;
            if(!guideMatch(query,name+" "+loc+" "+guideChapterLabel(pk.chapter)))continue;
            ++shownPick;
            bool found=guideFound(pk.id);
            PushID(pk.id.c_str());
            PushStyleVar(ImGuiStyleVar_CellPadding,{10,5});
            if(BeginTable("##guidePickRow",1,ImGuiTableFlags_RowBg|ImGuiTableFlags_SizingStretchSame|ImGuiTableFlags_BordersInnerV)){
                TableSetupColumn("c",ImGuiTableColumnFlags_WidthStretch);
                TableNextRow();
                TableSetBgColor(ImGuiTableBgTarget_RowBg0,found?IM_COL32(15,33,27,210):IM_COL32(19,40,34,225));
                TableNextColumn();
                bool state=found;
                if(Checkbox("##picked",&state)){found=state;guideSetFound(pk.id,state);}
                SameLine();
                if(found)PushStyleColor(ImGuiCol_Text,ImVec4(.69f,.73f,.65f,1));
                else PushStyleColor(ImGuiCol_Text,ImVec4(.98f,.93f,.81f,1));
                TextUnformatted(name.c_str());
                if(pk.qty>1){SameLine(0,4);TextDisabled("×%d",pk.qty);}
                PopStyleColor();
                SameLine();
                TextDisabled("%s",guideChapterLabel(pk.chapter).c_str());
                if(!pk.location.empty()){
                    SameLine();
                    PushID("loc");
                    PushStyleVar(ImGuiStyleVar_FramePadding,{9,3});
                    if(Button(loc.c_str()))guideOpenLocation(pk.location);
                    PopStyleVar();
                    PopID();
                }
                EndTable();
            }
            PopStyleVar();
            PopID();
            Spacing();
        }
        if(shownPick==0){
            TextWrapped("%s",gtr("ui.noResults"));
            Spacing();
        }
        Separator();
        PushTextWrapPos(0.f);
        TextDisabled("%s",gtr("ui.guideSource"));
        PopTextWrapPos();
        Dummy({0,6});
        EndChild();
    }
    float guideLegendHeight(float width){
        const float fs=16.f;
        ImFont* font=GetFont();
        const char* labels[5]={gtr("ui.legend.district"),gtr("ui.legend.room"),gtr("ui.legend.underground"),gtr("ui.legend.other"),gtr("ui.legend.metro")};
        float x=0.f;int rows=1;
        for(int i=0;i<5;i++){
            float w=18.f+font->CalcTextSizeA(fs,FLT_MAX,0,labels[i]).x+16.f;
            if(x>0.f&&x+w>width){++rows;x=0.f;}
            x+=w;
        }
        return rows*26.f+8.f;
    }
    void guideLegend(float width,float height){
        PushStyleVar(ImGuiStyleVar_WindowPadding,{0,0});
        BeginChild("##guideMapLegend",{width,height},ImGuiChildFlags_None,ImGuiWindowFlags_NoScrollbar|ImGuiWindowFlags_NoScrollWithMouse);
        auto* d=GetWindowDrawList();
        ImVec2 o=GetCursorScreenPos();
        ImFont* font=GetFont();
        const float fs=16.f;
        struct Entry{int shape;ImU32 fill,label;const char* text;};
        Entry entries[5]={
            {0,guideU32(30,74,58),guideU32(230,224,205),gtr("ui.legend.district")},
            {1,guideU32(24,52,48),guideU32(230,224,205),gtr("ui.legend.room")},
            {2,guideU32(92,58,34),guideU32(230,224,205),gtr("ui.legend.underground")},
            {3,guideU32(58,40,74),guideU32(230,224,205),gtr("ui.legend.other")},
            {4,guideU32(232,186,110),guideU32(230,224,205),gtr("ui.legend.metro")},
        };
        float x=4.f,y=4.f;
        for(auto& e:entries){
            float tw=font->CalcTextSizeA(fs,FLT_MAX,0,e.text).x;
            float itemW=18.f+tw+16.f;
            if(x>4.f&&x+itemW>width){x=4.f;y+=26.f;}
            ImVec2 p={o.x+x+9.f,o.y+y+10.f};
            guideGlyph(d,e.shape,p,6.f,e.fill,guideU32(214,176,104));
            d->AddText(font,fs,{p.x+11.f,o.y+y+1.f},e.label,e.text);
            x+=itemW;
        }
        EndChild();
        PopStyleVar();
    }
    void guideMapTab(){
        if(!guide.loaded)return;
        const float availW=GetContentRegionAvail().x;
        const float availH=GetContentRegionAvail().y;
        const float gap=GetStyle().ItemSpacing.x;
        if(Button(gtr("ui.zoomOut"),{0,34}))guideMapZoom=std::max(.7f,guideMapZoom/1.2f);
        SameLine();
        if(Button(gtr("ui.zoomIn"),{0,34}))guideMapZoom=std::min(5.f,guideMapZoom*1.2f);
        SameLine();
        if(Button(gtr("ui.resetView"),{0,34})){guideMapZoom=1.f;guideMapPan={0,0};guideMapCenterId.clear();}
        SameLine();
        TextDisabled("%d%%",int(std::lround(guideMapZoom*100.f)));
        Spacing();
        const float bodyH=std::max(160.f,GetContentRegionAvail().y);
        const bool narrow=availW<760.f;
        const float detailsW=narrow?0.f:std::clamp(availW*.3f,240.f,330.f);
        const float mapW=narrow?availW:availW-detailsW-gap;
        const float legendH=guideLegendHeight(mapW);
        float mapH=narrow?std::max(220.f,(bodyH-legendH-gap)*.56f):std::max(180.f,bodyH-legendH-gap);
        if(!narrow&&bodyH-legendH-gap<160.f)mapH=std::max(120.f,bodyH-legendH-gap);
        const float detailH=narrow?std::max(150.f,bodyH-mapH-legendH-2.f*gap):bodyH;
        if(!narrow){
            PushStyleVar(ImGuiStyleVar_WindowPadding,{0,0});
            BeginChild("##guideMapLeft",{mapW,bodyH},ImGuiChildFlags_None,ImGuiWindowFlags_NoScrollbar|ImGuiWindowFlags_NoScrollWithMouse);
            BeginChild("##guideMapBox",{mapW,mapH},ImGuiChildFlags_Borders|ImGuiChildFlags_NavFlattened,ImGuiWindowFlags_NoScrollbar|ImGuiWindowFlags_NoScrollWithMouse);
            guideMapCanvas(GetContentRegionAvail());
            EndChild();
            guideLegend(mapW,legendH);
            EndChild();
            PopStyleVar();
            SameLine(0,gap);
            guideMapDetails(detailsW,detailH);
        }else{
            PushStyleVar(ImGuiStyleVar_WindowPadding,{0,0});
            BeginChild("##guideMapBox",{mapW,mapH},ImGuiChildFlags_Borders|ImGuiChildFlags_NavFlattened,ImGuiWindowFlags_NoScrollbar|ImGuiWindowFlags_NoScrollWithMouse);
            guideMapCanvas(GetContentRegionAvail());
            EndChild();
            PopStyleVar();
            guideLegend(mapW,legendH);
            guideMapDetails(0.f,detailH);
        }
    }
    void guideMapCanvas(ImVec2 size){
        ImVec2 origin=GetCursorScreenPos();
        ImVec2 rectMax={origin.x+size.x,origin.y+size.y};
        InvisibleButton("##guideMapSurface",size,ImGuiButtonFlags_MouseButtonLeft|ImGuiButtonFlags_MouseButtonRight|ImGuiButtonFlags_MouseButtonMiddle);
        const bool hovered=IsItemHovered();
        const bool active=IsItemActive();
        const bool focused=IsItemFocused();
        auto& io=GetIO();
        auto* d=GetWindowDrawList();
        const ImVec4 gold4{1,.77f,.44f,1};
        const ImU32 gold=guideU32(232,186,110);
        const ImU32 ivory=guideU32(248,236,208);
        // Interactive zoom/pan.
        const float pad=20.f;
        const float fit=std::max(.01f,std::min((size.x-2.f*pad)/guide.canvasW,(size.y-2.f*pad)/guide.canvasH));
        const ImVec2 center={origin.x+size.x*.5f,origin.y+size.y*.5f};
        if(!guideMapCenterId.empty()){
            auto it=guide.nodeIndex.find(guideMapCenterId);
            if(it!=guide.nodeIndex.end()){
                if(guideMapZoom<1.f)guideMapZoom=1.f;
                const float sc=fit*guideMapZoom;
                const auto& n=guide.nodes[it->second];
                guideMapPan={-(n.x-guide.canvasW*.5f)*sc,-(n.y-guide.canvasH*.5f)*sc};
            }
            guideMapCenterId.clear();
        }
        if(hovered&&std::abs(io.MouseWheel)>0.001f){
            const float oldZoom=guideMapZoom;
            const float newZoom=std::clamp(oldZoom*(io.MouseWheel>0?1.15f:1.f/1.15f),.7f,5.f);
            if(newZoom!=oldZoom){
                const float oldScale=fit*oldZoom,newScale=fit*newZoom;
                ImVec2 rel={io.MousePos.x-center.x-guideMapPan.x,io.MousePos.y-center.y-guideMapPan.y};
                guideMapPan.x=io.MousePos.x-center.x-rel.x*(newScale/oldScale);
                guideMapPan.y=io.MousePos.y-center.y-rel.y*(newScale/oldScale);
                guideMapZoom=newZoom;
            }
        }
        const bool dragging=active&&(IsMouseDragging(0,3.f)||IsMouseDragging(1,3.f)||IsMouseDragging(2,3.f));
        if(dragging){
            guideMapPan.x+=io.MouseDelta.x;
            guideMapPan.y+=io.MouseDelta.y;
        }
        const float zoom=std::clamp(guideMapZoom,.7f,5.f);
        const float scale=fit*zoom;
        const ImVec2 pan=guideMapPan;
        auto S=[&](float cx,float cy){return ImVec2(center.x+pan.x+(cx-guide.canvasW*.5f)*scale,center.y+pan.y+(cy-guide.canvasH*.5f)*scale);};
        d->AddRectFilled(origin,rectMax,IM_COL32(9,22,20,255),8.f);
        d->AddRectFilledMultiColor({origin.x+1,origin.y+1},{rectMax.x-1,rectMax.y-1},
            IM_COL32(22,46,38,255),IM_COL32(13,32,29,255),IM_COL32(9,23,21,255),IM_COL32(17,39,33,255));
        d->PushClipRect(origin,rectMax,true);
        // Faint grid in canvas coordinates and inner frame.
        const ImU32 grid=guideU32(160,190,160,18);
        for(float gx=0;gx<=guide.canvasW+1;gx+=100.f){
            float x=S(gx,0).x;
            if(x>origin.x&&x<rectMax.x)d->AddLine({x,origin.y},{x,rectMax.y},grid,1.f);
        }
        for(float gy=0;gy<=guide.canvasH+1;gy+=100.f){
            float y=S(0,gy).y;
            if(y>origin.y&&y<rectMax.y)d->AddLine({origin.x,y},{rectMax.x,y},grid,1.f);
        }
        d->AddRect({origin.x+4,origin.y+4},{rectMax.x-4,rectMax.y-4},guideU32(201,166,100,70),6.f,0,1.f);
        // Compass rose, top-right corner.
        if(size.x>200.f&&size.y>160.f){
            ImVec2 c={rectMax.x-44,origin.y+46};
            ImU32 cring=guideU32(201,166,100,120);
            d->AddCircle(c,22,cring,32,1.2f);
            d->AddCircle(c,17,cring,32,1.f);
            for(int i=0;i<4;i++){
                float a=float(i)*3.14159265f*.5f-3.14159265f*.5f;
                ImVec2 tip={c.x+std::cos(a)*20,c.y+std::sin(a)*20};
                ImVec2 side={c.x+std::cos(a+1.5708f)*4.5f,c.y+std::sin(a+1.5708f)*4.5f};
                ImVec2 side2={c.x+std::cos(a-1.5708f)*4.5f,c.y+std::sin(a-1.5708f)*4.5f};
                d->AddTriangleFilled(c,tip,side,i==0?guideU32(232,186,110,220):guideU32(180,196,170,120));
                d->AddTriangleFilled(c,tip,side2,i==0?guideU32(232,186,110,220):guideU32(180,196,170,120));
            }
            d->AddText(GetFont(),12.f,{c.x-4,c.y-35},guideU32(232,186,110,210),"N");
        }
        // Nodes in screen space.
        const int nodeCount=int(guide.nodes.size());
        std::vector<ImVec2> pos(nodeCount);
        std::vector<float> radii(nodeCount);
        for(int i=0;i<nodeCount;i++){
            pos[i]=S(guide.nodes[i].x,guide.nodes[i].y);
            int shape=guideKindShape(guide.nodes[i].kind);
            float base=shape==0?7.6f:shape==1?5.0f:6.6f;
            radii[i]=base*std::clamp(.85f+zoom*.13f,.9f,1.4f);
        }
        const int selNode=guideMapSel.empty()?-1:(guide.nodeIndex.contains(guideMapSel)?guide.nodeIndex.at(guideMapSel):-1);
        // Hover detection (nodes, POI badges and stations without node).
        guideMapHover=-1;guideMapHoverPoi=-1;guideMapHoverMetro=-1;
        if(hovered&&!dragging){
            float best=1e9f;
            for(int i=0;i<nodeCount;i++){
                float dx=io.MousePos.x-pos[i].x,dy=io.MousePos.y-pos[i].y;
                float dist=std::sqrt(dx*dx+dy*dy);
                if(dist<=radii[i]+5.f&&dist<best){
                    best=dist;guideMapHover=i;guideMapHoverPoi=-1;
                }
                for(int pi:guide.nodePois[i]){
                    ImVec2 bp={pos[i].x-10.f,pos[i].y-10.f};
                    float bx=io.MousePos.x-bp.x,by=io.MousePos.y-bp.y;
                    if(std::sqrt(bx*bx+by*by)<=7.f){guideMapHover=i;guideMapHoverPoi=pi;best=0.f;}
                }
            }
            for(size_t i=0;i<guide.metro.size();i++){
                if(!guide.metro[i].node.empty())continue;
                ImVec2 mp=S(guide.metro[i].x,guide.metro[i].y);
                float dx=io.MousePos.x-mp.x,dy=io.MousePos.y-mp.y;
                if(std::sqrt(dx*dx+dy*dy)<=11.f){guideMapHoverMetro=int(i);guideMapHover=-1;guideMapHoverPoi=-1;}
            }
            if(IsMouseClicked(0)){
                if(guideMapHoverMetro>=0)guideMapSel=guide.metro[guideMapHoverMetro].id;
                else if(guideMapHover>=0)guideMapSel=guide.nodes[guideMapHover].id;
            }
        }
        if(focused){
            // Keyboard zoom while the map surface is focused.
            if(IsKeyPressed(ImGuiKey_Minus,false)||IsKeyPressed(ImGuiKey_KeypadSubtract,false))
                guideMapZoom=std::max(.7f,guideMapZoom/1.2f);
            if(IsKeyPressed(ImGuiKey_Equal,false)||IsKeyPressed(ImGuiKey_KeypadAdd,false))
                guideMapZoom=std::min(5.f,guideMapZoom*1.2f);
        }
        const int hoverNode=guideMapHover;
        const int selMetro=guideMapSel.empty()?-1:(guide.metroIndex.contains(guideMapSel)?guide.metroIndex.at(guideMapSel):-1);
        // Edges between surface locations (soft underlay keeps them readable).
        for(auto& e:guide.edges){
            int a=e.first,b=e.second;
            if(a>=nodeCount||b>=nodeCount)continue;
            const bool hi=(a==selNode||b==selNode||a==hoverNode||b==hoverNode);
            d->AddLine(pos[a],pos[b],guideU32(4,14,12,130),hi?4.f:3.f);
            d->AddLine(pos[a],pos[b],hi?guideU32(232,186,110,225):guideU32(126,164,136,110),hi?2.2f:1.4f);
        }
        // Room -> parent dotted links.
        for(int i=0;i<nodeCount;i++){
            const auto& n=guide.nodes[i];
            if(n.parent.empty())continue;
            auto it=guide.nodeIndex.find(n.parent);
            if(it==guide.nodeIndex.end())continue;
            const bool hi=(i==selNode||i==hoverNode||it->second==selNode);
            guideDashed(d,pos[it->second],pos[i],hi?guideU32(232,186,110,150):guideU32(150,180,160,55),1.f,3.f,3.f);
        }
        // Metro lines (dashed) between stations.
        for(auto& e:guide.metroEdges){
            if(e.first>=int(guide.metro.size())||e.second>=int(guide.metro.size()))continue;
            ImVec2 a=S(guide.metro[e.first].x,guide.metro[e.first].y);
            ImVec2 b=S(guide.metro[e.second].x,guide.metro[e.second].y);
            guideDashed(d,a,b,guideU32(232,186,110,125),2.f,7.f,5.f);
        }
        // Metro station badges on map nodes.
        for(size_t i=0;i<guide.metro.size();i++){
            const auto& m=guide.metro[i];
            if(m.node.empty())continue;
            auto it=guide.nodeIndex.find(m.node);
            if(it==guide.nodeIndex.end())continue;
            ImVec2 bp={pos[it->second].x+10.f,pos[it->second].y-10.f};
            d->AddCircleFilled(bp,5.2f,guideU32(9,22,20),14);
            d->AddCircle(bp,5.2f,gold,14,1.6f);
            d->AddRectFilled({bp.x-3.f,bp.y-.8f},{bp.x+3.f,bp.y+.8f},gold,1.f);
        }
        // Nodes.
        for(int i=0;i<nodeCount;i++){
            const auto& n=guide.nodes[i];
            const bool selected=n.id==guideMapSel;
            const bool hover=(i==hoverNode);
            const int shape=guideKindShape(n.kind);
            ImU32 fill=shape==0?guideU32(30,74,58):shape==1?guideU32(24,52,48):shape==2?guideU32(92,58,34):guideU32(58,40,74);
            ImU32 border=shape==0?guideU32(214,176,104):shape==1?guideU32(150,180,160):shape==2?guideU32(236,186,110):guideU32(200,170,230);
            const float r=radii[i];
            d->AddCircleFilled({pos[i].x,pos[i].y+1.5f},r+2.5f,guideU32(0,0,0,90),18);
            if(selected){
                float pulse=.5f+.5f*std::sin(float(GetTime())*4.f);
                d->AddCircle(pos[i],r+4.f+pulse*2.5f,guideU32(255,214,140,210),24,2.2f);
                d->AddCircle(pos[i],r+8.f+pulse*3.5f,guideU32(232,186,110,85),24,1.f);
            }else if(hover){
                d->AddCircle(pos[i],r+3.2f,guideU32(248,236,208,200),24,1.6f);
            }
            guideGlyph(d,shape,pos[i],r,fill,border);
            // POI badge (small gold diamond, upper-left).
            if(!guide.nodePois[i].empty()){
                ImVec2 bp={pos[i].x-10.f,pos[i].y-10.f};
                float br=3.6f;
                if(guideMapHoverPoi>=0&&i==guideMapHover)br=4.8f;
                d->AddQuadFilled({bp.x,bp.y-br},{bp.x+br,bp.y},{bp.x,bp.y+br},{bp.x-br,bp.y},guideU32(248,224,164));
                d->AddQuad({bp.x,bp.y-br},{bp.x+br,bp.y},{bp.x,bp.y+br},{bp.x-br,bp.y},guideU32(80,58,28),1.f);
            }
        }
        // Stations without a map node (e.g. W&G Industries) as standalone roundels.
        for(size_t i=0;i<guide.metro.size();i++){
            const auto& m=guide.metro[i];
            if(!m.node.empty())continue;
            ImVec2 mp=S(m.x,m.y);
            const bool selected=m.id==guideMapSel;
            const bool hover=int(i)==guideMapHoverMetro;
            if(selected)d->AddCircle(mp,12.f,guideU32(255,214,140,220),24,2.f);
            else if(hover)d->AddCircle(mp,11.f,guideU32(248,236,208,190),24,1.5f);
            guideGlyph(d,4,mp,8.f,guideU32(232,186,110),gold);
        }
        // Labels with simple collision avoidance; selected/hovered first.
        struct Label{int kind;int index;int prio;float fs;const char* text;};
        std::vector<Label> labels;
        for(int i=0;i<nodeCount;i++){
            const auto& n=guide.nodes[i];
            bool selected=n.id==guideMapSel,hover=(i==hoverNode);
            int shape=guideKindShape(n.kind);
            if(selected)labels.push_back({0,i,100,16.f,gtr("loc."+n.id+".name")});
            else if(hover)labels.push_back({0,i,90,15.f,gtr("loc."+n.id+".name")});
            else if(shape==1){if(zoom>=1.55f)labels.push_back({0,i,12,12.5f,gtr("loc."+n.id+".name")});}
            else if(shape==0)labels.push_back({0,i,guide.nodePois[i].empty()?30:45,14.f,gtr("loc."+n.id+".name")});
            else labels.push_back({0,i,20,13.5f,gtr("loc."+n.id+".name")});
        }
        for(size_t i=0;i<guide.metro.size();i++){
            const auto& m=guide.metro[i];
            if(!m.node.empty())continue;
            bool selected=m.id==guideMapSel;
            bool hover=int(i)==guideMapHoverMetro;
            if(selected)labels.push_back({1,int(i),98,14.f,gtr(m.nameKey)});
            else if(hover)labels.push_back({1,int(i),95,13.f,gtr(m.nameKey)});
            else labels.push_back({1,int(i),35,12.f,gtr(m.nameKey)});
        }
        std::sort(labels.begin(),labels.end(),[](const Label& a,const Label& b){
            if(a.prio!=b.prio)return a.prio>b.prio;
            if(a.kind!=b.kind)return a.kind<b.kind;
            return a.index<b.index;
        });
        std::vector<ImVec4> placed;
        ImFont* font=GetFont();
        for(auto& lb:labels){
            ImVec2 lp;float r=9.f;
            if(lb.kind==0){lp=pos[lb.index];r=radii[lb.index];}
            else{lp=S(guide.metro[lb.index].x,guide.metro[lb.index].y);}
            ImVec2 ts=font->CalcTextSizeA(lb.fs,FLT_MAX,0,lb.text);
            const float bw=ts.x+9.f,bh=ts.y+5.f;
            ImVec2 candidates[4]={
                {lp.x+r+5.f,lp.y-bh*.5f},{lp.x-r-5.f-bw,lp.y-bh*.5f},
                {lp.x-bw*.5f,lp.y+r+4.f},{lp.x-bw*.5f,lp.y-r-4.f-bh}
            };
            bool done=false;
            for(auto& cand:candidates){
                ImVec4 box{cand.x,cand.y,cand.x+bw,cand.y+bh};
                if(box.x<origin.x+5||box.y<origin.y+5||box.z>rectMax.x-5||box.w>rectMax.y-5)continue;
                bool clash=false;
                for(auto& q:placed)if(box.x<q.z+2&&box.z>q.x-2&&box.y<q.w+2&&box.w>q.y-2){clash=true;break;}
                if(clash)continue;
                const bool selected=lb.prio>=90;
                d->AddRectFilled({box.x,box.y},{box.z,box.w},selected?guideU32(58,46,24,238):guideU32(10,26,22,220),4.f);
                d->AddRect({box.x,box.y},{box.z,box.w},selected?guideU32(232,186,110,220):guideU32(140,160,130,110),4.f,0,1.f);
                d->AddText(font,lb.fs,{box.x+4.5f,box.y+2.f},selected?guideU32(255,236,190):guideU32(240,230,208),lb.text);
                placed.push_back(box);
                done=true;break;
            }
            (void)done;
        }
        d->PopClipRect();
        // Frame and corner jewels matching the launcher theme.
        d->AddRect(origin,rectMax,guideU32(201,166,100,140),8.f,0,1.4f);
        for(ImVec2 corner: {ImVec2{origin.x+9,origin.y+9},ImVec2{rectMax.x-9,origin.y+9},
                            ImVec2{origin.x+9,rectMax.y-9},ImVec2{rectMax.x-9,rectMax.y-9}}){
            d->AddQuadFilled({corner.x,corner.y-4},{corner.x+4,corner.y},{corner.x,corner.y+4},{corner.x-4,corner.y},gold);
        }
        if(hovered&&!dragging&&(hoverNode>=0||guideMapHoverMetro>=0)){
            if(hoverNode>=0){
                const auto& n=guide.nodes[hoverNode];
                Str tip=guideLocName(n.id);
                Str kindKey="ui.legend."+n.kind;
                tip+="\n"+Str(gtr(kindKey.c_str()));
                for(int pi:guide.nodePois[hoverNode]){
                    const auto& poi=guide.pois[pi];
                    tip+="\n◆ "+Str(gtr(poi.nameKey))+" ("+gfmt("ui.chapterOf",poi.chapter)+")";
                }
                SetTooltip("%s",tip.c_str());
            }else if(guideMapHoverMetro>=0){
                SetTooltip("%s",gtr(guide.metro[guideMapHoverMetro].nameKey));
            }
        }
        if(hovered&&IsMouseClicked(0))guideMapCenterId.clear();
    }
    void guideMapDetails(float width,float height){
        const ImVec4 gold{1,.77f,.44f,1};
        PushStyleVar(ImGuiStyleVar_WindowPadding,{10,10});
        BeginChild("##guideMapDetails",{width,height},ImGuiChildFlags_Borders|ImGuiChildFlags_NavFlattened);
        auto it=guideMapSel.empty()?guide.nodeIndex.end():guide.nodeIndex.find(guideMapSel);
        auto mit=guideMapSel.empty()?guide.metroIndex.end():guide.metroIndex.find(guideMapSel);
        if(guideMapSel.empty()||(it==guide.nodeIndex.end()&&mit==guide.metroIndex.end())){
            TextWrapped("%s",gtr("ui.mapSelect"));
            Spacing();
            TextDisabled("%s",gtr("ui.mapHint"));
            Spacing();
            const float gap=GetStyle().ItemSpacing.x;
            const float bw=std::max(70.f,(GetContentRegionAvail().x-gap)*.5f);
            if(Button(gtr("ui.prev"),{bw,30}))guideCycleNode(-1);
            SameLine(0,gap);
            if(Button(gtr("ui.next"),{bw,30}))guideCycleNode(1);
        }else if(it!=guide.nodeIndex.end()){
            const int idx=it->second;
            const auto& n=guide.nodes[idx];
            PushFont(nullptr,22);
            PushTextWrapPos(0.f);
            TextWrapped("%s",guideLocName(n.id).c_str());
            PopTextWrapPos();
            PopFont();
            Str kindKey="ui.legend."+n.kind;
            TextDisabled("%s",gtr(kindKey.c_str()));
            if(!n.parent.empty()){
                TextDisabled("%s",gtr("ui.partOf"));
                SameLine();
                PushID("parent");
                PushStyleVar(ImGuiStyleVar_FramePadding,{9,3});
                if(Button(guideLocName(n.parent).c_str()))guideSelectNode(n.parent,true);
                PopStyleVar();
                PopID();
            }
            Spacing();
            const float gap=GetStyle().ItemSpacing.x;
            const float bw=std::max(70.f,(GetContentRegionAvail().x-gap)*.5f);
            if(Button(gtr("ui.prev"),{bw,30}))guideCycleNode(-1);
            SameLine(0,gap);
            if(Button(gtr("ui.next"),{bw,30}))guideCycleNode(1);
            Spacing();
            Separator();
            if(!guide.nodePois[idx].empty()){
                Spacing();
                TextColored(gold,"%s",gtr("ui.pois"));
                for(int pi:guide.nodePois[idx]){
                    const auto& poi=guide.pois[pi];
                    Str line=Str("◆ ")+gtr(poi.nameKey)+"  ·  "+gfmt("ui.chapterOf",poi.chapter);
                    PushTextWrapPos(0.f);
                    TextWrapped("%s",line.c_str());
                    PopTextWrapPos();
                }
            }
            if(!guide.neighbors[idx].empty()){
                Spacing();
                TextColored(gold,"%s",gtr("ui.connections"));
                guideFlowButtons(guide.neighbors[idx],"guideNeighbor");
            }
            const int current=guideCurrentChapter();
            const bool spoilers=guideShowSpoilers();
            const auto& stepRefs=guide.nodeSteps[idx];
            if(!stepRefs.empty()){
                Spacing();
                TextColored(gold,"%s",gtr("ui.stepsHere"));
                int shown=0;
                for(auto& ref:stepRefs){
                    int ci=ref.first,si=ref.second;
                    if(ci<0||ci>=int(guide.chapters.size()))continue;
                    const auto& ch=guide.chapters[ci];
                    if(ch.number>current&&!spoilers)continue;
                    if(si<0||si>=int(ch.steps.size()))continue;
                    ++shown;
                    const auto& st=ch.steps[si];
                    PushID("stepRef");
                    PushID(ci*1000+si);
                    PushTextWrapPos(0.f);
                    TextWrapped("%s",gtr(st.textKey));
                    PopTextWrapPos();
                    Str link=guideChapterLabel(ch.number)+"  ▸";
                    PushStyleVar(ImGuiStyleVar_FramePadding,{9,3});
                    if(SmallButton(link.c_str()))guideOpenStep(ci,st.id);
                    PopStyleVar();
                    PopID();
                    PopID();
                    Spacing();
                }
                if(shown==0)TextWrapped("%s",gtr("ui.spoilerWarning"));
            }
            const auto& lostRefs=guide.nodeLost[idx];
            if(!lostRefs.empty()){
                Spacing();
                TextColored(gold,"%s",gtr("ui.lostHere"));
                for(int li:lostRefs){
                    const auto& item=guide.lost[li];
                    PushID("lostRef");
                    PushID(li);
                    bool found=guideFound(item.id);
                    bool state=found;
                    Str name=item.isMoney?gfmt("ui.rewardPounds",item.money):guideItemName(item.item);
                    if(Checkbox("##lfound",&state)){found=state;guideSetFound(item.id,state);}
                    SameLine();
                    if(found)PushStyleColor(ImGuiCol_Text,ImVec4(.69f,.73f,.65f,1));
                    TextUnformatted(name.c_str());
                    if(found)PopStyleColor();
                    PushTextWrapPos(0.f);
                    TextDisabled("%s",gtr(item.howKey));
                    PopTextWrapPos();
                    PopID();
                    PopID();
                }
            }
            const auto& pickRefs=guide.nodePickups[idx];
            if(!pickRefs.empty()){
                Spacing();
                TextColored(gold,"%s",gtr("ui.pickup"));
                for(int pi:pickRefs){
                    const auto& pk=guide.pickups[pi];
                    PushID("pickRef");
                    PushID(pi);
                    bool found=guideFound(pk.id);
                    bool state=found;
                    if(Checkbox("##pfound",&state)){found=state;guideSetFound(pk.id,state);}
                    SameLine();
                    if(found)PushStyleColor(ImGuiCol_Text,ImVec4(.69f,.73f,.65f,1));
                    Str line=guideItemName(pk.item)+(pk.qty>1?" ×"+std::to_string(pk.qty):"");
                    TextUnformatted(line.c_str());
                    if(found)PopStyleColor();
                    PopID();
                    PopID();
                }
            }
            Spacing();
            Separator();
            PushTextWrapPos(0.f);
            TextDisabled("%s",gtr("ui.guideSource"));
            PopTextWrapPos();
        }else{
            const int mi=mit->second;
            const auto& m=guide.metro[mi];
            // If the station has a map node, show the node instead.
            if(!m.node.empty()&&guide.nodeIndex.contains(m.node)){
                guideMapSel=m.node;
            }else{
                PushFont(nullptr,22);
                PushTextWrapPos(0.f);
                TextWrapped("%s",gtr(m.nameKey));
                PopTextWrapPos();
                PopFont();
                TextDisabled("%s",gtr("ui.legend.metro"));
                Spacing();
                const float gap=GetStyle().ItemSpacing.x;
                const float bw=std::max(70.f,(GetContentRegionAvail().x-gap)*.5f);
                if(Button(gtr("ui.prev"),{bw,30}))guideCycleNode(-1);
                SameLine(0,gap);
                if(Button(gtr("ui.next"),{bw,30}))guideCycleNode(1);
                Spacing();
                Separator();
                TextColored(gold,"%s",gtr("ui.connections"));
                Spacing();
                for(auto& e:guide.metroEdges){
                    int other=e.first==mi?e.second:e.second==mi?e.first:-1;
                    if(other<0||other>=int(guide.metro.size()))continue;
                    const auto& om=guide.metro[other];
                    PushID("mconn");
                    PushID(other);
                    PushStyleVar(ImGuiStyleVar_FramePadding,{9,3});
                    if(SmallButton(gtr(om.nameKey)))guideSelectNode(om.node.empty()?om.id:om.node,true);
                    PopStyleVar();
                    PopID();
                    PopID();
                }
                Spacing();
                Separator();
                PushTextWrapPos(0.f);
                TextDisabled("%s",gtr("ui.guideSource"));
                PopTextWrapPos();
            }
        }
        Dummy({0,8});
        EndChild();
        PopStyleVar();
    }
    void verifyGuide(bool capture){
        if(!guideLoad())throw std::runtime_error("Guide data unavailable: "+guide.error);
        if(guide.chapters.size()!=20)throw std::runtime_error("Guide chapter count");
        if(guide.chapters.front().number!=0||guide.chapters.back().number!=19)
            throw std::runtime_error("Guide chapter numbers");
        if(guide.nodes.empty()||guide.lost.empty()||guide.edges.empty())
            throw std::runtime_error("Guide map is incomplete");
        const std::vector<Str> langs={"pt-BR","en-US","es-ES","fr-FR","de-DE","it-IT","ja-JP","ko-KR","zh-CN","zh-TW"};
        // Required key set: all guide.json references plus every ui.* key.
        std::set<Str> required;
        auto need=[&](const Str& k){if(!k.empty())required.insert(k);};
        for(auto& ch:guide.chapters){need(ch.titleKey);need(ch.summaryKey);need(ch.tipKey);for(auto& st:ch.steps)need(st.textKey);}
        for(auto& sc:guide.sideCases){need(sc.titleKey);need(sc.howKey);}
        for(auto& item:guide.items)need("item."+item+".name");
        for(auto& li:guide.lost)need(li.howKey);
        for(auto& n:guide.nodes)need("loc."+n.id+".name");
        for(auto& m:guide.metro)need(m.nameKey);
        for(auto& p:guide.pois)need(p.nameKey);
        const auto pt=guide.locales.at("pt-BR");
        for(auto& [k,v]:pt.items())if(k.starts_with("ui."))need(k);
        for(const auto& lang:langs){
            if(!locales.contains(lang))throw std::runtime_error("Launcher locale missing: "+lang);
            auto it=guide.locales.find(lang);
            if(it==guide.locales.end())throw std::runtime_error("Guide locale missing: "+lang);
            if(it->second.size()!=pt.size())throw std::runtime_error("Guide locale key count mismatch: "+lang);
            for(auto& k:required){
                auto f=it->second.find(k);
                if(f==it->second.end()||!f->is_string()||f->get_ref<const Str&>().empty())
                    throw std::runtime_error("Guide locale "+lang+" missing "+k);
                auto pf=pt.find(k);
                if(pf!=pt.end()){
                    const auto& a=pf->get_ref<const Str&>();
                    const auto& b=f->get_ref<const Str&>();
                    size_t ca=0,cb=0,pa=0;
                    while((pa=a.find("{n}",pa))!=Str::npos){++ca;pa+=3;}
                    pa=0;while((pa=b.find("{n}",pa))!=Str::npos){++cb;pa+=3;}
                    if(ca!=cb)throw std::runtime_error("Guide placeholder mismatch "+lang+":"+k);
                }
            }
        }
        // Every glyph used by the guide (Latin accents and CJK) must resolve
        // through the launcher font stack (primary font + merged CJK fonts).
        ImFont* font=GetIO().Fonts->Fonts[0];
        if(!font)throw std::runtime_error("Launcher font missing");
        for(const auto& lang:langs){
            const auto& doc=guide.locales.at(lang);
            std::set<unsigned> seen;
            for(auto& [k,v]:doc.items()){
                const auto& s=v.get_ref<const Str&>();
                for(size_t i=0;i<s.size();){
                    unsigned cp=guideNextCp(s,i);
                    if(cp>0xFFFF||guideWide(cp)||!seen.insert(cp).second)continue;
                    if(!font->IsGlyphInFont((ImWchar)cp)){
                        char hex[16];std::snprintf(hex,sizeof hex,"U+%04X",cp);
                        throw std::runtime_error("Guide glyph missing in "+lang+": "+hex);
                    }
                }
            }
        }
        // Search helper should fold accents.
        if(!guideMatch("relogio","Relógio de Bolso")||guideMatch("zzzz","Relógio de Bolso"))
            throw std::runtime_error("Guide search folding");
        // Progress persistence in the profile (launcher.json under "guide").
        json saved=guideState;
        guideState=json::object();guideState["found"]=json::array();guideState["chapter"]=0;guideState["spoilers"]=false;
        const Str testId=guide.lost.front().id;
        guideSetFound(testId,true);
        guideSetCurrentChapter(3);
        guideSetSpoilers(true);
        if(!command("init"))throw std::runtime_error("Guide profile reload failed");
        if(!state.contains("config")||!state["config"].contains("guide"))
            throw std::runtime_error("Guide progress missing from profile");
        auto stored=state["config"]["guide"];
        if(stored.value("chapter",-1)!=3||stored.value("spoilers",false)!=true)
            throw std::runtime_error("Guide chapter/spoiler not persisted");
        bool foundPersisted=false;
        if(stored.contains("found")&&stored["found"].is_array())
            for(auto& v:stored["found"])if(v.is_string()&&v.get_ref<const Str&>()==testId)foundPersisted=true;
        if(!foundPersisted)throw std::runtime_error("Guide checklist not persisted");
        guideLoadState(saved);
        if(!command("init"))throw std::runtime_error("Guide profile restore failed");
        // Render the guide in every launcher language (screenshots on demand).
        json savedLang=lang;
        const Str savedLanguage=language,savedLocaleId=localeId,savedPage=page;
        const int savedTab=guideTab,savedChapter=guideChapter,savedLost=guideLostChapter;
        const Str savedSel=guideMapSel,savedCenter=guideMapCenterId,savedHighlight=guideHighlightStep,savedScroll=guideScrollStep;
        const float savedZoom=guideMapZoom;
        const ImVec2 savedPan=guideMapPan;
        auto shot=[&](const Str& name){
            if(!capture)return;
            auto* surface=SDL_RenderReadPixels(renderer,nullptr);
            if(!surface)throw std::runtime_error(SDL_GetError());
            std::error_code ec;
            fs::create_directories("generated",ec);
            SDL_SaveBMP(surface,("generated/"+name+".bmp").c_str());
            SDL_DestroySurface(surface);
        };
        guideState["chapter"]=1;guideState["spoilers"]=false;
        if(guideChapterBlocked(2)!=true)throw std::runtime_error("Guide spoiler gating");
        guideState["spoilers"]=true;
        if(guideChapterBlocked(2)!=false)throw std::runtime_error("Guide spoiler reveal");
        guideState["spoilers"]=false;
        language="pt-BR";lang=locales.at("pt-BR");localeId="pt-BR";
        page="guide";
        for(const auto& code:langs){
            language=code;
            if(locales.contains(code))lang=locales.at(code);
            localeId=code;
            page="guide";
            guideTab=0;guideChapter=1;guideHighlightStep.clear();guideScrollStep.clear();
            menu();menu();
            shot("ui-guide-"+code+"-walkthrough");
            guideTab=1;guideLostChapter=-1;
            menu();
            if(code=="pt-BR"||code=="en-US")shot("ui-guide-"+code+"-lost");
            guideTab=2;guideChapter=1;
            guideMapSel="agency";guideMapZoom=1.f;guideMapPan={0,0};guideMapCenterId.clear();
            menu();menu();
            if(code=="pt-BR"||code=="en-US"||code=="ja-JP"||code=="ko-KR"||code=="zh-CN"||code=="zh-TW")
                shot("ui-guide-"+code+"-map");
        }
        language=savedLanguage;lang=savedLang;localeId=savedLocaleId;page=savedPage;
        guideTab=savedTab;guideChapter=savedChapter;guideLostChapter=savedLost;
        guideMapSel=savedSel;guideMapCenterId=savedCenter;guideHighlightStep=savedHighlight;guideScrollStep=savedScroll;
        guideMapZoom=savedZoom;guideMapPan=savedPan;
        guideState=saved;
        std::cout<<"PASS guide data: "<<guide.chapters.size()<<" chapters, "<<guide.lost.size()
                 <<" lost items, "<<guide.pickups.size()<<" area pickups, "<<guide.nodes.size()
                 <<" map nodes, "<<guide.edges.size()<<" edges, "<<guide.pois.size()<<" POIs\n";
        std::cout<<"PASS guide locales: "<<required.size()<<" keys x "<<langs.size()
                 <<" languages, font glyphs incl. CJK\n";
        std::cout<<"PASS guide UI: walkthrough, lost items and map rendered in 10 languages; progress saved in profile\n";
    }
