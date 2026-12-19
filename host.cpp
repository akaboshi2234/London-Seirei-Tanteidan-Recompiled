#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include "json.hpp"
#include "picosha2.h"
#include <array>
#include <future>
#include <atomic>
#include <bit>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <memory>
#include <random>
#include <set>
#include <sstream>
#include <string>
#include <vector>
namespace fs=std::filesystem;
using J=nlohmann::json;
using S=std::string;
using U=uint32_t;
using B=unsigned char;
using Host=int(*)(const char*,const char*,int,void*,void*,char*);
extern "C" int launch(Host,int);
static_assert(std::endian::native==std::endian::little);
static void require(bool ok,const S& msg){if(!ok)throw std::runtime_error(msg);}
static S utf(const fs::path& path){auto u=path.u8string();return S((const char*)u.data(),u.size());}
static S readFile(const fs::path& file,size_t limit=4000000){
    auto size=fs::file_size(file);
    require(size<=limit,"File too large: "+utf(file));
    S bytes(size,0);
    std::ifstream in(file,std::ios::binary);
    require(bool(in.read(bytes.data(),size)),"Read failed: "+utf(file));
    return bytes;
}
static J readJson(const fs::path& p){return fs::exists(p)?J::parse(readFile(p)):J::object();}
static void writeFile(const fs::path& file,const S& data){
    fs::create_directories(file.parent_path());
    auto tmp=file; tmp+=".partial";
    std::ofstream out(tmp,std::ios::binary|std::ios::trunc);
    out.write(data.data(),data.size());out.close();
    require(bool(out),"Write failed: "+utf(tmp));
    fs::rename(tmp,file);
}
static S hexDigest(const S& bytes){return picosha2::hash256_hex_string(bytes);}
static S digest(const S& bytes){
    S out(32,0);
    picosha2::hash256(bytes.begin(),bytes.end(),out.begin(),out.end());
    return out;
}
static S mac(S key,const S& data){
    require(key.size()==32,"Invalid profile key");
    key.resize(64,0);
    S outer=key;
    for(char& c:key)c^=0x36;
    for(char& c:outer)c^=0x5c;
    return digest(outer+digest(key+data));
}
static const S binHash="c0924299959a03393bab8d0aa986456135a098d9b3a402ba8a9347cdcc1eab5f";
static const S isoHash[]={"69618b95c3cf4d0fbdb4dc0d153566e50a5984873722c04cdbdb50d2b4d9146c",
"c549b8e0f509eb72b8f341777c68a31a0b75067d1f2bb8af2518279ae18d03e3"};
static const S exeHash[]={"c70ea26073b099d11469ef49ce88538d687e97ddaf8f8abd11627acd3fc1812d",
"f7825e61bccd8218f838ef6f15a15d95386bb04a50dc1468fc2c692b2b7b72a4"};
static const S abi="79855959f9879327facaf24985b64773806234bd955f11c1f48ed8ffa11ae697";
static const S magic="LSTR\1SLPS01787";
static constexpr size_t sectors=116378;
static fs::path root,base,local;
static bool smoke=false;
static U word(const void* p){U n;memcpy(&n,p,4);return n;}
static void put(void* p,U n){memcpy(p,&n,4);}
static B bcd(U v){return B(v/10*16+v%10);}
static U decimal(B v){return v/16*10+v%16;}

// Stable little-endian runtime ABI shared with both translated modules.
struct Cpu{
    U r[32],hi,lo,pc,next,pending,value,bad,count;
    B ram[0x200000],scratch[1024];
    U internal[6],heap,heapSize,hook,enabled,mask,irq,dpcr,dicr;
    B rest[3148164-2098392];
    U pad;
    B tail[3676196-3148168];
    B* at(U addr,size_t n=4){
        size_t idx=addr&0x1fffff;
        require(idx+n<=sizeof ram,"RAM range");
        return ram+idx;
    }
    void resume(U result){r[2]=result;pc=r[31];next=pc+4;}
};
static_assert(sizeof(Cpu)==3676196 && offsetof(Cpu,pad)==3148164 && offsetof(Cpu,hook)==2098368);
struct Module{
    SDL_SharedObject* obj=nullptr;
    int (*execute)(Cpu*,U,U)=nullptr;
    void (*audio)(Cpu*,short*)=nullptr;
    void (*rgb)(Cpu*,B*)=nullptr;
    void (*viewBegin)(Cpu*,int)=nullptr;
    int (*viewRgb)(Cpu*,B*,int)=nullptr;
    S exe;
    J files;
    std::ifstream disc;
    void open(bool en){
        if(execute)return;
        auto folder=base/"generated";
        if(en)folder/="english";
        exe=readFile(folder/(exeHash[en]+".exe"));
        require(hexDigest(exe)==exeHash[en],"Invalid game executable");
        files=readJson(folder/"disc.json").at("files");
        fs::path image=en?folder/"disc.iso":root/"disc.iso";
        require(fs::file_size(image)==sectors*2048,"Unexpected disc size");
        disc.open(image,std::ios::binary);
        require(bool(disc),"Disc unavailable");
        picosha2::hash256_one_by_one hash;
        std::vector<B> chunk(1024*1024);
        while(disc.read((char*)chunk.data(),chunk.size())||disc.gcount())
            hash.process(chunk.begin(),chunk.begin()+disc.gcount());
        hash.finish();
        require(picosha2::get_hash_hex_string(hash)==isoHash[en],"Invalid disc SHA-256");
        disc.clear();
#ifdef _WIN32
        S lib=utf(base/(en?"program_en.dll":"program.dll"));
#elif defined(__ANDROID__)
        S lib=en?"libprogram_en.so":"libprogram.so";
#else
        S lib=utf(base/(en?"libprogram_en.so":"libprogram.so"));
#endif
        obj=SDL_LoadObject(lib.c_str());
        if(!obj)throw std::runtime_error(SDL_GetError());
        auto size=(U(*)())SDL_LoadFunction(obj,"machine_size");
        require(size && size()==sizeof(Cpu),"Runtime layout mismatch");
        audio=(decltype(audio))SDL_LoadFunction(obj,"audio_frame");
        rgb=(decltype(rgb))SDL_LoadFunction(obj,"rgb");
        viewBegin=(decltype(viewBegin))SDL_LoadFunction(obj,"view_begin");
        viewRgb=(decltype(viewRgb))SDL_LoadFunction(obj,"view_rgb");
        require(viewBegin&&viewRgb,"Rebuild both game modules for native aspect ratios");
        execute=(decltype(execute))SDL_LoadFunction(obj,"execute");
        require(audio&&rgb&&execute,"Missing runtime exports");
    }
    S read(U sector,U n){
        require(n<=1024 && uint64_t(sector)+n<=sectors,"CD range");
        S data(n*2048,0);
        disc.seekg(sector*2048ull);
        require(bool(disc.read(data.data(),data.size())),"CD read failed");
        return data;
    }
    ~Module(){if(obj)SDL_UnloadObject(obj);}
};
static std::unique_ptr<Module> modules[2];
static Module& module(bool en){
    if(!modules[en]){
        auto item=std::make_unique<Module>();
        item->open(en);
        modules[en]=std::move(item);
    }
    return *modules[en];
}

struct Slot{
    fs::path dir;
    bool legacy;
    fs::path main()const{return dir/"quick.lstr";}
    fs::path previous()const{return dir/"previous.lstr";}
    bool exists()const{return fs::exists(main())||fs::exists(previous());}
    S key(bool create=false)const{
        auto file=dir/"profile.key";
        if(create&&!exists()&&!fs::exists(file)){
            S seed(32,0);
            std::random_device rd;
            for(auto& c:seed)c=char(rd());
            writeFile(file,seed);
        }
        return readFile(file,32);
    }
    S verified(const fs::path& file)const{
        S bytes=readFile(file,sizeof(Cpu)+16384);
        require(bytes.starts_with(magic)&&bytes.size()>magic.size()+sizeof(Cpu)+32,"Invalid save");
        S payload=bytes.substr(0,bytes.size()-32);
        require(mac(key(),payload)==bytes.substr(payload.size()),"Invalid save signature");
        return payload;
    }
};
static std::vector<Slot> slots;
static bool requested=false,portuguese=false;
static bool englishAvailable(){
    auto dir=base/"generated/english";
#ifdef _WIN32
    if(!fs::is_regular_file(base/"program_en.dll"))return false;
#elif !defined(__ANDROID__)
    if(!fs::is_regular_file(base/"libprogram_en.so"))return false;
#endif
    return fs::is_regular_file(dir/"disc.json") && fs::is_regular_file(dir/(exeHash[1]+".exe"))
        && fs::is_regular_file(dir/"disc.iso") && fs::file_size(dir/"disc.iso")==sectors*2048;
}
static bool useEnglish(const S& choice,const S& system,bool hasPortuguese){
    if(choice=="en")return true;
    if(choice=="ja"||(choice=="pt-BR"&&hasPortuguese))return false;
    return system!="ja";
}
static J ptLines=J::object();
static void loadPortuguese(){
    ptLines=J::object();
    try{
        auto rows=readJson(base/"translations/pt-BR/lines.json");
        if(!rows.is_object())return;
        for(auto& [key,value]:rows.items()){
            if(key.size()!=64||!value.is_string())continue;
            const auto& text=value.get_ref<const S&>();
            if(!text.empty()&&text.size()<=2048&&text.find(char(0))==S::npos)ptLines[key]=text;
        }
    }catch(const std::exception& e){SDL_Log("pt-BR: %s",e.what());}
}
static void indexSlots(){
    auto owners=root/"shared-slots.txt";
    S old=fs::exists(owners)?readFile(owners,64):"",mapping;
    std::vector<Slot> extra;
    for(int i=0;i<6;i++){
        S name=i==0?"":i==1?"reserve":"slot"+std::to_string(i+1);
        Slot jp{root/name,false},en{root/"cabal-1.2.2"/name,true};
        bool first=en.exists()&&(!jp.exists()||(old.size()==6?old[i]=='E':requested));
        mapping+=first?'E':'J';
        slots.push_back(first?en:jp);
        if(jp.exists()&&en.exists())extra.push_back(first?jp:en);
    }
    if(old.empty()&&!extra.empty())writeFile(owners,mapping);
    slots.insert(slots.end(),extra.begin(),extra.end());
}
static std::map<U,S> overrides;
struct Game{
    Cpu cpu{};
    bool english;
    bool refreshView=true;
    int lba=-1;
    std::map<U,std::array<U,4>> events;
    std::set<U> enabled,pending;
    Game(bool en):english(en){
        auto& exe=module(en).exe;
        auto& m=cpu;
        m.pc=word(exe.data()+16);m.next=m.pc+4;
        U size=word(exe.data()+28);
        require(size+2048<=exe.size(),"Bad executable length");
        memset(m.ram,0xa5,sizeof m.ram);
        memcpy(m.at(word(exe.data()+24),size),exe.data()+2048,size);
        put((B*)&m+2098932,0x14802000);
        m.r[29]=0x801fff00;
    }
    int run(U budget,U stop=0xffffffff){return module(english).execute(&cpu,budget,stop);}
    bool service(){
        auto& m=cpu;
        U a=m.r[4],fn=m.r[9];
        if(m.pc==0xb0&&fn==8&&(a==0xf4000001||a==0xf0000011)){
            U i=0xf1000001;
            while(events.contains(i))++i;
            require(i<=0xf1000020,"Event capacity");
            events[i]={a,m.r[5],m.r[6],m.r[7]};m.resume(i);
        }else if(m.pc==0xb0&&events.contains(a)&&(fn==9||fn==11||fn==12||fn==13)){
            U v=1;
            if(fn==12)enabled.insert(a);
            else{
                if(fn==11)v=pending.count(a);else enabled.erase(a);
                pending.erase(a);
                if(fn==9)events.erase(a);
            }
            m.resume(v);
        }else if(m.pc==0xa0&&fn==0xab){
            for(U k:enabled){
                auto [dev,spec,mode,handler]=events.at(k);
                if(dev==0xf4000001&&spec==0x100){
                    if(mode==0x1000)interrupt(handler,true);
                    else pending.insert(k);
                }
            }
            m.resume(1);
        }else return false;
        return true;
    }
    void interrupt(U handler,bool card=false){
        auto& m=cpu;
        if(!card&&!m.hook)return;
        U before[39];memcpy(before,&m,sizeof before);
        U old=m.enabled;
        m.pc=handler;m.next=handler+4;m.pending=0;m.r[31]=0xfffffff0;
        if(!card){m.r[29]=word(m.at(m.hook+4));m.enabled=0;}
        int rc=0;
        for(int i=0;i<64;i++){
            rc=run(card?128:300000,0xfffffff0);
            if(card||rc!=1||!service())break;
        }
        m.enabled=old;
        require(rc==8,"Interrupt failed");
        memcpy(&m,before,sizeof before);
    }
    S read(U sector,U n){
        S data=module(english).read(sector,n);
        if(english!=requested&&data.starts_with("##SSX No=")){
            auto& target=module(requested);
            auto next=target.read(sector,n);
            require(next.compare(0,16,data,0,16)==0,"Scene mismatch");
            auto table=target.read(1306,2),font=target.read(1308,17);
            const auto& src=module(english).exe;
            for(size_t i=2048;i<src.size();i++){
                B& b=cpu.ram[0x10000+i-2048];
                if(b==B(src[i]))b=B(target.exe[i]);
            }
            memcpy(cpu.at(0x131e18),table.data(),3660);
            memcpy(cpu.at(0x133e20),font.data(),33824);
            refreshView=true;
            english=requested;
            data=std::move(next);
        }
        if(!english)for(U i=0;i<n;i++)
            if(overrides.contains(sector+i))memcpy(data.data()+i*2048,overrides.at(sector+i).data(),2048);
        return data;
    }
    void cd(){
        auto& m=cpu;
        U a=m.r[4],b=m.r[5],n=m.r[6];
        switch(m.pc){
        case 0x8007b1dc:lba=-1;break;
        case 0x8007d23c:{
            auto p=(const char*)m.at(b,128);
            S name(p,std::find(p,p+128,0)),key=name;
            std::replace(key.begin(),key.end(),'\\','/');
            key.erase(0,key.find_first_not_of('/'));
            if(key.ends_with(";1"))key.resize(key.size()-2);
            auto& files=module(english).files;
            if(!files.contains(key)){m.resume(0);return;}
            U pos=files[key][0].get<U>()+150;
            auto out=m.at(a,24);
            out[0]=bcd(pos/4500);out[1]=bcd(pos/75%60);out[2]=bcd(pos%75);out[3]=0;
            put(out+4,files[key][1]);
            name=name.substr(name.find_last_of('\\')+1);name.resize(16,0);
            memcpy(out+8,name.data(),16);m.resume(a);return;
        }
        case 0x8007b5d4:case 0x8007b498:{
            auto p=m.at(b,3);require(a==2,"CD command");
            lba=(decimal(p[0])*60+decimal(p[1]))*75+decimal(p[2])-150;break;
        }
        case 0x8007b430:if(b)*m.at(b,1)=2;m.resume(2);return;
        case 0x8007e1dc:{
            require(lba>=0&&(n==0||n==128),"CD mode");
            auto data=read(lba,a);memcpy(m.at(b,data.size()),data.data(),data.size());lba+=a;break;
        }
        case 0x8007e2dc:m.resume(0);return;
        default:throw std::runtime_error("CD callback");
        }
        m.resume(1);
    }
    void save(const Slot& slot){
        J ev=J::object();
        for(auto& [id,v]:events)ev[std::to_string(id)]=v;
        J meta={{"abi",abi},{"size",sizeof cpu},{"boot",false},{"english",english},
                {"events",ev},{"enabled",enabled},{"pending",pending},{"lba",lba<0?J(nullptr):J(lba)}};
        S data=magic+meta.dump();
        data.append((const char*)&cpu,sizeof cpu);
        data+=mac(slot.key(true),data);
        if(fs::exists(slot.main())){
            bool valid=true;
            try{slot.verified(slot.main());}
            catch(...){valid=false;slot.verified(slot.previous());}
            if(valid)writeFile(slot.previous(),readFile(slot.main()));
        }
        writeFile(slot.main(),data);
    }
    void load(const Slot& slot){
        refreshView=true;
        S data;
        try{data=slot.verified(slot.main());}
        catch(...){data=slot.verified(slot.previous());}
        auto meta=J::parse(data.substr(magic.size(),data.size()-magic.size()-sizeof cpu));
        require(meta.at("size")==sizeof cpu&&meta.at("abi")==abi&&!meta.at("boot").get<bool>(),"Incompatible snapshot");
        bool en=meta.value("english",slot.legacy);
        module(en);
        std::map<U,std::array<U,4>> ev;
        for(auto& [id,v]:meta.at("events").items())ev[std::stoul(id)]=v.get<std::array<U,4>>();
        auto active=meta.at("enabled").get<std::set<U>>();
        auto queue=meta.at("pending").get<std::set<U>>();
        lba=meta.at("lba").is_null()?-1:meta.at("lba").get<int>();
        events=std::move(ev);enabled=std::move(active);pending=std::move(queue);
        memcpy(&cpu,data.data()+data.size()-sizeof cpu,sizeof cpu);
        english=en;
    }
    bool tick(U keys,B* rgb,short* pcm){
        auto& m=cpu;
        if(m.pad)put(m.at(m.pad),~keys);
        U stop=0x8007070c;
        for(int i=0;i<4096;i++){
            int rc=run(100000,stop);
            if(rc==7){
                if(m.enabled&&(m.mask&1)&&m.hook){
                    U handler=word(m.at(m.hook-0x34));
                    if(handler)interrupt(handler);
                }
                module(english).audio(&m,pcm);
                module(english).rgb(&m,rgb);
                return false;
            }
            if(rc==8){
                if(slots[0].exists()){
                    load(slots[0]);memset(pcm,0,2940);
                    module(english).rgb(&m,rgb);
                    return true;
                }
                stop=0xffffffff;
            }else if(rc==10){
                U ch=(m.dicr&(1<<25))?1:4;
                m.dicr&=~(1u<<(24+ch));
                U handler=word(m.at(0xa9b70+4*ch));
                require(handler!=0,"Unregistered DMA");
                interrupt(handler);
            }else if(rc==9)cd();
            else if(rc!=1||!service()){
                char msg[128];snprintf(msg,sizeof msg,"Runtime %d PC %08X RA %08X",rc,m.pc,m.r[31]);
                throw std::runtime_error(msg);
            }
        }
        throw std::runtime_error("Callback budget exceeded");
    }
};

static std::unique_ptr<Game> game;
static J lines,packages=J::array(),warnings=J::array();
static std::vector<S> selected;
static std::map<S,fs::path> folders;
static void scan(){
    folders.clear();
    fs::create_directories(root/"mods");
    folders["pt-BR"]=base/"translations/pt-BR";
    for(auto& e:fs::directory_iterator(root/"mods")){
        auto id=utf(e.path().filename());
        if(e.is_directory()&&!e.is_symlink()&&id!="pt-BR"&&id!="en-US")folders[id]=e.path();
    }
}
static void packagesLoad(){
    J list=J::array(),errors=J::array(),subs=J::object();
    std::map<S,J> meta;
    std::map<U,S> sectorsOut;
    auto has=[](const S& id){return std::find(selected.begin(),selected.end(),id)!=selected.end();};
    for(auto& [id,dir]:folders){
        try{
            auto obj=readJson(dir/"manifest.json");
            auto valid=obj.at("compatible").get<std::vector<S>>();
            require(std::find(valid.begin(),valid.end(),"SLPS01787")!=valid.end(),"SLPS01787");
            for(auto k:{"name","description","version","author"})require(obj.at(k).is_string(),"metadata");
            require(obj.at("dependencies").is_array(),"dependencies");
            list.push_back({{"id",id},{"name",obj["name"]},{"description",obj["description"]},
                            {"enabled",has(id)},{"priority",obj.value("priority",0)}});
            meta[id]=obj;
        }catch(...){errors.push_back(id);}
    }
    auto ordered=selected;
    for(auto& id:ordered)require(meta.contains(id),"Unknown package: "+id);
    std::sort(ordered.begin(),ordered.end(),[&](const S& a,const S& b){
        return std::pair(meta[a].value("priority",0),a)<std::pair(meta[b].value("priority",0),b);
    });
    std::set<S> active,done;
    auto apply=[&](auto& self,const S& id)->void{
        if(done.contains(id))return;
        require(has(id)&&active.insert(id).second,"Dependency: "+id);
        auto& obj=meta.at(id);
        for(auto& dep:obj["dependencies"])self(self,dep.get<S>());
        auto safe=[&](const S& name,const S& suffix){
            auto path=folders.at(id)/fs::u8path(name);
            require(!name.empty()&&name.ends_with(suffix)&&name.find_first_of("/\\:")==S::npos
                &&fs::is_regular_file(path)&&!fs::is_symlink(path),"Invalid package file");
            return path;
        };
        if(obj.contains("subtitles")){
            auto rows=readJson(safe(obj["subtitles"],".json"));
            for(auto& [key,value]:rows.items()){
                require(key.size()==64&&value.is_string()&&value.template get_ref<const S&>().size()<=2048,"Subtitle");
                if(value=="")continue;
                if(subs.contains(key))errors.push_back(key.substr(0,16)+" / "+id);
                subs[key]=value;
            }
        }
        if(obj.contains("textures"))for(auto& [name,file]:obj["textures"].items()){
            require(name.ends_with(".TIM"),"TIM only");
            auto& jp=module(false);
            auto info=jp.files.at(name);
            U l=info[0],size=info[1];
            auto raw=jp.read(l,(size+2047)/2048);
            S data=readFile(safe(file,".tim"),1048576);
            require(data.size()==size&&size>=20&&word(data.data())==16&&data.compare(0,8,raw,0,8)==0,"TIM header");
            size_t off=8;
            for(int i=0;i<((data[4]&8)?2:1);i++){
                require(off+12<=size&&data.compare(off,12,raw,off,12)==0,"TIM layout");
                U length=word(data.data()+off);
                require(length>=12&&length<=size-off,"TIM length");
                off+=length;
            }
            require(data.compare(off,size-off,raw,off,size-off)==0,"TIM padding");
            raw.replace(0,size,data);
            if(sectorsOut.contains(l))errors.push_back(name+" / "+id);
            for(size_t j=0;j<raw.size();j+=2048)sectorsOut[l++]=raw.substr(j,2048);
        }
        done.insert(id);
    };
    for(auto& id:ordered)apply(apply,id);
    lines=std::move(subs);packages=std::move(list);warnings=std::move(errors);overrides=std::move(sectorsOut);
}
static S dialogue(const Game& current){
    auto& ram=current.cpu.ram;
    if(current.english||ram[0xaa82c]!=0xa2)return "";
    int end=word(ram+0xaa8d8)&0x1fffff;
    if(end<12||ram[end-2]!=0||ram[end-1]!=10)return "";
    for(int a=end-12;a>=std::max(0,end-2060);a-=2){
        if(ram[a]==0xa2&&ram[a+1]<2&&a+12+int(word(ram+a+4)&65535)==end)
            return S((char*)ram+a+10,end-a-12);
    }
    return "";
}
static S captionFor(const Game& current){
    auto raw=dialogue(current);
    if(raw.empty())return {};
    auto id=hexDigest(raw);
    if(portuguese && ptLines.contains(id))return ptLines.at(id).get<S>();
    return lines.is_object()?lines.value(id,S{}):S{};
}
static bool ready(){return fs::exists(root/"disc.iso")&&fs::file_size(root/"disc.iso")==sectors*2048;}
static std::future<void> importing;
static std::atomic<unsigned> imported{0};
static S status(){
    S failure;
    if(importing.valid() && importing.wait_for(std::chrono::seconds(0))==std::future_status::ready){
        try{importing.get();}
        catch(const std::exception& e){failure=e.what();}
    }
    J stamps=J::array();
    for(auto& slot:slots){
        char stamp[48]{};
        if(slot.exists()){
            auto path=fs::exists(slot.main())?slot.main():slot.previous();
            auto t=fs::last_write_time(path);
            auto wall=std::chrono::system_clock::now()+(t-decltype(t)::clock::now());
            auto sec=std::chrono::system_clock::to_time_t(std::chrono::time_point_cast<std::chrono::system_clock::duration>(wall));
            if(auto lt=std::localtime(&sec))std::strftime(stamp,sizeof stamp,"%Y-%m-%d  %H:%M",lt);
        }
        stamps.push_back(stamp);
    }
    bool available=englishAvailable();
    return J{{"portuguese",portuguese},{"ptCount",ptLines.size()},{"ptSample",ptLines.empty()?S{}:ptLines.begin().value().get<S>()},{"english",requested},{"available",available},
        {"packages",packages},{"warnings",warnings},{"directory",utf(root/"mods")},{"local",fs::exists(local)},
        {"ready",requested?available:ready()},{"progress",double(imported.load())/sectors},{"busy",importing.valid()},{"error",failure},{"slots",stamps},
        {"active",bool(game)},{"config",readJson(root/"launcher.json")}}.dump();
}
static void importImage(fs::path src){
    if(src.extension()==".cue"||src.extension()==".CUE"){
        S cue=readFile(src,16384);
        auto first=cue.find('"'),end=cue.find('"',first+1);
        require(first!=S::npos&&end!=S::npos&&cue.find("MODE2/2352")!=S::npos,"Expected MODE2/2352");
        S name=cue.substr(first+1,end-first-1);
        require(name.find_first_of("/\\:")==S::npos,"Invalid CUE");
        src=src.parent_path()/fs::u8path(name);
    }
    size_t size=fs::file_size(src);
    bool raw=size==sectors*2352;
    require(raw||size==sectors*2048,"Incorrect disc size");
    auto tmp=root/"import.partial";
    {
        std::ifstream in(src,std::ios::binary);
        std::ofstream out(tmp,std::ios::binary|std::ios::trunc);
        std::array<B,2352> block{};
        picosha2::hash256_one_by_one source,iso;
        for(U i=0;i<sectors;i++){
            int width=raw?2352:2048;
            require(bool(in.read((char*)block.data(),width)),"Partial disc");
            B* p=block.data()+(raw?24:0);
            if(raw)source.process(block.data(),block.data()+width);
            iso.process(p,p+2048);
            out.write((char*)p,2048);
            imported.store(i+1,std::memory_order_relaxed);
        }
        out.close();
        source.finish();iso.finish();
        require(bool(out)&&(!raw||picosha2::get_hash_hex_string(source)==binHash)&&picosha2::get_hash_hex_string(iso)==isoHash[0],"Invalid disc SHA-256");
    }
    fs::rename(tmp,root/"disc.iso");
}
static int dispatch(const char* operation,const char* argument,int keys,void* rgb,void* samples,char* out){
    try{
        S op=operation,arg=argument;
        if(importing.valid() && (op=="new"||op=="load"||op=="toggle"||op=="reload"))
            throw std::runtime_error("Import in progress");
        if(op=="tick"){
            int width=arg.empty()?320:std::stoi(arg);
            require(width>=320&&width<=560,"Unsupported view width");
            auto& source=module(game->english);
            if(game->refreshView){
                source.viewBegin(nullptr,0);
                game->refreshView=false;
            }
            source.viewBegin(&game->cpu,width);
            bool restored=game->tick(keys,(B*)rgb,(short*)samples);
            bool expanded=width>320 && !game->refreshView && !restored &&
                source.viewRgb(&game->cpu,(B*)rgb,width);
            S caption=captionFor(*game);
            memcpy(out,caption.c_str(),caption.size()+1);
            return int(restored)|(expanded?2:0);
        }
        if(op=="init"){
            scan();
            selected=readJson(root/"packages.json").value("enabled",std::vector<S>{});
            try{packagesLoad();}catch(const std::exception& e){selected.clear();packagesLoad();warnings.push_back(e.what());}
        }else if(op=="settings"){
            writeFile(root/"launcher.json",J::parse(arg).dump());
        }else if(op=="edition"){
            require(arg=="en"||arg=="ja"||arg=="pt-BR","Unsupported language");
            require(arg!="pt-BR"||!ptLines.empty(),"No pt-BR subtitles");
            bool en=arg=="en";
            if(game)module(en);
            writeFile(root/"game-language.txt",arg);
            portuguese=arg=="pt-BR";
            requested=en;
        }else if(op=="import"){
            require(!game,"End session first");
            require(!importing.valid(),"Import in progress");
            modules[0].reset();
            imported=0;
            importing=std::async(std::launch::async,importImage,arg=="local"?local:fs::u8path(arg));
        }else if(op=="stop")game.reset();
        else if(op=="new")game=std::make_unique<Game>(requested);
        else if(op=="toggle"||op=="reload"){
            require(!game,"End session first");
            auto old=selected;
            if(op=="toggle"){
                auto it=std::find(selected.begin(),selected.end(),arg);
                if(it==selected.end())selected.push_back(arg);else selected.erase(it);
            }else scan();
            try{packagesLoad();writeFile(root/"packages.json",J{{"enabled",selected}}.dump());}
            catch(...){selected=old;throw;}
        }else if(op=="export"){
            auto raw=dialogue(*game);require(!raw.empty(),"No supported dialogue");
            auto file=root/"dialogue.private.json";
            J rows=readJson(file);
            auto id=hexDigest(raw);
            if(!rows.contains(id)){
                auto text=SDL_iconv_string("UTF-8","CP932",raw.c_str(),raw.size()+1);
                require(text!=nullptr,"CP932 unavailable");
                rows[id]={{"source",text},{"translation",""}};
                SDL_free(text);
                writeFile(file,rows.dump(2));
            }
        }else if(op=="save"||op=="load"||op=="preview"){
            auto& slot=slots.at(std::stoul(arg));
            if(op=="load"){
                auto candidate=std::make_unique<Game>(requested);
                candidate->load(slot);game=std::move(candidate);
            }else if(op=="save"){
                require(bool(game),"No active game");
                game->save(slot);
                S shot(230400,0);
                module(game->english).rgb(&game->cpu,(B*)shot.data());
                writeFile(slot.dir/"preview.rgb",shot);
            }else{
                auto shot=readFile(slot.dir/"preview.rgb",230400);
                require(shot.size()==230400,"Invalid thumbnail");
                memcpy(rgb,shot.data(),shot.size());return 0;
            }
        }
        auto reply=status();
        require(reply.size()<65536,"Settings too large");
        memcpy(out,reply.c_str(),reply.size()+1);
        return 0;
    }catch(const std::exception& e){snprintf(out,65536,"%s",e.what());return -1;}
}
static fs::path profile(){
#ifdef _WIN32
    if(auto p=SDL_getenv("LOCALAPPDATA"))return fs::u8path(p)/"LondonRecompiled"/"SLPS01787";
#elif defined(__ANDROID__)
    return fs::path(SDL_GetAndroidInternalStoragePath())/"profile";
#else
    if(auto p=SDL_getenv("XDG_DATA_HOME"))return fs::u8path(p)/"LondonRecompiled"/"SLPS01787";
    if(auto p=SDL_getenv("HOME"))return fs::u8path(p)/".local/share/LondonRecompiled/SLPS01787";
#endif
    throw std::runtime_error("No profile directory");
}
static void setup(){
#ifdef __ANDROID__
    base=fs::path(SDL_GetAndroidInternalStoragePath())/"private-v1";
    fs::create_directories(base);
    size_t size=0;
    auto index=(char*)SDL_LoadFile("bundle.txt",&size);
    require(index!=nullptr,"Missing asset index");
    std::istringstream names(S(index,size));SDL_free(index);
    S name;
    while(std::getline(names,name)){
        if(name.empty())continue;
        fs::path file=base/name;
        
        auto data=(char*)SDL_LoadFile(name.c_str(),&size);
        require(data!=nullptr,"Asset "+name);
        writeFile(file,S(data,size));SDL_free(data);
    }
#else
    base=fs::u8path(SDL_GetBasePath());
#endif
    fs::current_path(base);
    root=smoke?base/"test-profile":profile();
    fs::create_directories(root);
    local=base/"original.bin";
    if(!fs::exists(local))local=base/"original.iso";
    if(!fs::exists(local))local=base/"London Seirei Tanteidan (Japan).cue";
    for(int i=0;i<4&&!fs::exists(local);i++)local=local.parent_path().parent_path()/local.filename();
    loadPortuguese();
    auto choice=fs::exists(root/"game-language.txt")?readFile(root/"game-language.txt",16):S{};
    int count=0;
    auto locales=SDL_GetPreferredLocales(&count);
    S system=(locales&&count>0&&locales[0]->language)?locales[0]->language:"";
    SDL_free(locales);
    requested=useEnglish(choice,system,!ptLines.empty());
    if(smoke){
        require(useEnglish("","pt",true)&&useEnglish("","",false)&&!useEnglish("","ja",true)
            &&useEnglish("en","ja",true)&&!useEnglish("ja","en",true)
            &&!useEnglish("pt-BR","en",true)&&useEnglish("pt-BR","en",false),"Game language");
        std::cout<<"PASS game language rules. System="<<system<<" selected="
            <<(requested?"en":choice=="pt-BR"&&!ptLines.empty()?"pt-BR":"ja")<<"\n";
    }
    portuguese=choice=="pt-BR"&&!ptLines.empty();
    indexSlots();
}
// Exercise the real lookup with dialogue records from the local test disc.
// Only the disposable test machine receives a staged dialogue pointer.
static void testPortuguese(){
    if(ptLines.empty())return;
    auto probe=std::make_unique<Game>(false);
    auto& ram=probe->cpu.ram;
    auto data=readFile(root/"disc.iso",size_t(sectors)*2048);
    std::set<S> matched;
    portuguese=true;
    for(size_t i=0;i+12<=data.size() && matched.size()<ptLines.size();++i){
        auto src=reinterpret_cast<const B*>(data.data()+i);
        if(src[0]!=0xa2||src[1]>1)continue;
        U size=word(src+4)&65535;
        if(size>2048||i+12+size>data.size()||src[size+10]!=0||src[size+11]!=10)continue;
        auto id=hexDigest(data.substr(i+10,size));
        if(!ptLines.contains(id))continue;
        memcpy(ram+0x1000,src,size+12);
        ram[0xaa82c]=0xa2;
        put(ram+0xaa8d8,0x1000+size+12);
        require(captionFor(*probe)==ptLines.at(id).get<S>(),"pt-BR caption mismatch");
        portuguese=false;
        require(captionFor(*probe).empty(),"Caption visible in Japanese test");
        portuguese=true;
        matched.insert(id);
    }
    portuguese=false;
    std::cout<<"pt-BR records matched on disc: "<<matched.size()<<"/"<<ptLines.size()<<"\n";
    require(!matched.empty(),"No matching pt-BR dialogue records");
}
static void testRun(bool en){
    requested=en;
    portuguese=!en&&!ptLines.empty();
    std::set<S> captions;
    auto g=std::make_unique<Game>(en);
    std::vector<B> frame(230400);
    std::array<short,1470> pcm{};
    for(int i=0;i<=3500;i++){
        U keys=(50<=i&&i<55)?0x800:(80<=i&&i<83)?0x4000:((100<=i&&i<105)||(i>190&&i%30<4))?32:0;
        g->tick(keys,frame.data(),pcm.data());
        auto text=captionFor(*g);
        if(!text.empty())captions.insert(text);
        if(i==1700||i==3500){
            const char* expected=i==3500?"fc57d894e94b95b7d7fee77e9896d2e5b1f1800c233ff985f4ff5f9e16d526fa":
                en?"7f7d1c54278408bf710bf407194ed7eb6ca1f8750df65d95639232b049dd4328":
                   "53a5c869494eddf3a15af872449e26dc5ab4c37714d2dc7b72995ec1ba662319";
            require(picosha2::hash256_hex_string(frame.begin(),frame.end())==expected,"Frame mismatch");
        }
    }
    std::cout<<"Distinct subtitles in opening: "<<captions.size()<<"\n";
    g->save(slots[2]);
    auto other=std::make_unique<Game>(!en);
    other->load(slots[2]);
    require(!memcmp(&g->cpu,&other->cpu,sizeof(Cpu))&&other->english==en,"Restore mismatch");
    for(int i=0;i<60;i++){
        g->tick(32768,frame.data(),pcm.data());
        other->tick(32768,frame.data(),pcm.data());
    }
    require(!memcmp(&g->cpu,&other->cpu,sizeof(Cpu)),"Replay mismatch");
    std::cout<<"PASS native replay and restore "<<en<<"\n";
}
int main(int argc,char** argv){
    try{
        S option=argc>1?argv[1]:"";
        smoke=option=="--smoke"||option=="--verify";
        setup();
        if(smoke&&!ready()){
            std::vector<char> reply(65536);
            require(dispatch("import","local",0,nullptr,nullptr,reply.data())==0,"Import dispatch");
            if(importing.valid())importing.get();
            require(ready(),"Import failed");
        }
        if(option=="--verify"){
            testPortuguese();testRun(false);testRun(true);return 0;
        }
        int result=launch(dispatch,smoke);
        if(importing.valid())importing.get();
        return result;
    }catch(const std::exception& e){
        std::cerr<<e.what()<<"\n";
        if(!smoke)SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR,"London Recompiled",e.what(),nullptr);
        return 1;
    }
}

