#pragma once
// High-level emulation of the PS1 memory card and the BIOS "bu" file device.
// Card images are raw 128 KiB .mcd files stored in <profile>/memcards/.
// The host enables the cards (and per-card management) through launcher.json;
// BIOS calls (A0/B0 table) are routed here from Game::service().
#include <array>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>
#include <algorithm>

struct MemCardSlotHle {
    bool present=false;
    bool loaded=false;
    std::array<B,0x20000> img{};
    U status=1;      // HDMI _card_status value (1 ready, 0x11 timeout)
};

struct MemCardFileHle {
    bool used=false;
    int slot=0;
    S name;
    U mode=0,pos=0,size=0,first=0,err=0,number=0;
};

class MemCardHle {
public:
    enum : U { OUT_OK=1, OUT_TIMEOUT=2, OUT_CHANGED=3, OUT_WRITE=4, OUT_ERROR=5 };
    static constexpr U HW_CLASS=0xf0000011u;
    static constexpr U SW_CLASS=0xf4000001u;
    static constexpr U SECTOR=0x80u, BLOCK=0x2000u, IMAGE=0x20000u;
    static constexpr U MODE_CREATE=0x200u, MODE_ASYNC=0x8000u;

    fs::path dir;
    bool configured=false;
    bool enabled=true;
    bool slot2=false;
    S cardFile[2]{"card1.mcd","card2.mcd"};
    bool autoFormat=false;
    bool started=false;
    U findMode=0;
    U lastError=0;
    U lastDevice=0;
    MemCardSlotHle card[2];
    MemCardFileHle files[16];
    bool searching=false;
    int searchSlot=0, searchNext=0;
    S searchPattern;
    std::vector<std::pair<U,U>> queued;
    void queueOutcome(U dev,U spec){if(queued.size()<256)queued.emplace_back(dev,spec);}
    void flush(Cpu& m,const std::function<void(U,U)>& deliver){
        int guard=0;
        while(!queued.empty()&&guard++<256){
            auto [dev,spec]=queued.front();
            queued.erase(queued.begin());
            deliver(dev,spec);
        }
    }
    void clearQueued(){queued.clear();}

    static bool safeSaveName(const S& name){
        if(name.empty()||name.size()>20)return false;
        for(char c:name){
            unsigned char u=(unsigned char)c;
            if(u<0x20||u>=0x7f||c=='/'||c=='\\'||c==':'||c=='|'||c=='*'||c=='?')return false;
        }
        return true;
    }
    static bool safeImageName(const S& name){
        if(name.empty()||name.size()>80)return false;
        if(name=="."||name==".."||name.find("..")!=S::npos)return false;
        for(char c:name){
            unsigned char u=(unsigned char)c;
            if(u<0x20||c=='/'||c=='\\'||c==':'||c=='|')return false;
        }
        S lower;
        for(char c:name)lower+=char(std::tolower((unsigned char)c));
        return lower.ends_with(".mcd")||lower.ends_with(".mcr");
    }

    // ------------------------------------------------------------ config
    void configure(const fs::path& rootDir){
        dir=rootDir/"memcards";
        enabled=true;
        slot2=false;
        cardFile[0]="card1.mcd";
        cardFile[1]="card2.mcd";
        try{
            J cfg=readJson(rootDir/"launcher.json");
            if(cfg.is_object()){
                auto readBool=[&](const char* key,bool fallback){
                    auto it=cfg.find(key);
                    if(it==cfg.end())return fallback;
                    if(it->is_boolean())return it->get<bool>();
                    if(it->is_number_integer())return it->get<int>()!=0;
                    return fallback;
                };
                enabled=readBool("memoryCard",true);
                slot2=readBool("memoryCard2",false);
                auto readName=[&](const char* key,int slot){
                    auto it=cfg.find(key);
                    if(it==cfg.end()||!it->is_string())return;
                    S n=it->get<S>();
                    if(safeImageName(n))cardFile[slot]=n;
                };
                readName("memoryCardFile1",0);
                readName("memoryCardFile2",1);
            }
        }catch(const std::exception&){}
        for(auto& c:card){c.present=false;c.loaded=false;c.status=1;}
        for(auto& f:files)f=MemCardFileHle{};
        resetRuntime();
        configured=true;
    }
    void resetRuntime(){
        lastError=0;lastDevice=0;autoFormat=false;findMode=0;
        for(auto& f:files)f=MemCardFileHle{};
        searching=false;searchSlot=0;searchNext=0;searchPattern.clear();
        queued.clear();
        for(auto& c:card)c.status=c.present?1:0x11;
    }

    // ---------------------------------------------------- kernel tables
    // The PsyQ file layer in the game reads the BIOS "table of tables" at
    // 0x100 and walks the device control blocks looking up device names
    // ("bu00", "bu10", "cdrom", ...) before it calls the BIOS vector. A real
    // BIOS leaves those tables in low RAM; fill the minimum the game reads
    // so firstfile/nextfile wrappers find the memory card device.
    void installKernel(Cpu& m){
        auto w32=[&](U a,U v){for(int i=0;i<4;i++)m.ram[a+U(i)]=B(v>>(8*i));};
        auto str=[&](U a,const char* s){while(*s)m.ram[a++]=B(*s++);m.ram[a]=0;};
        for(U a=0x6ee0;a<0x7200;a++)m.ram[a]=0;
        w32(0x140,0x8648); w32(0x144,0x2c0); // FCB table
        w32(0x150,0x6ee0); w32(0x154,0x320); // DCB table
        U next=0x7040;
        auto dev=[&](int idx,const char* name,const char* desc,U flags,U block){
            U d=0x6ee0+U(idx)*0x50;
            U np=next;str(next,name);next+=U(strlen(name))+1;
            U dp=next;str(next,desc);next+=U(strlen(desc))+1;
            w32(d+0x00,np);w32(d+0x04,flags);w32(d+0x08,block);w32(d+0x0c,dp);
        };
        dev(0,"bu","MEMORY CARD",0x14,0x80);
        dev(1,"cdrom","CD-ROM",0x14,0x800);
        dev(2,"tty","CONSOLE",1,1);
    }

    // ------------------------------------------------------- image files
    bool formatted(const MemCardSlotHle& c)const{
        return c.loaded && c.img[0]=='M' && c.img[1]=='C' && frameOk(c.img.data());
    }
    void ensureLoaded(){
        if(!configured)return;
        ensureSlot(0,enabled);
        ensureSlot(1,slot2);
    }
    void ensureSlot(int s,bool on){
        auto& c=card[s];
        if(!on){c.present=false;c.loaded=false;c.status=0x11;return;}
        if(c.loaded && c.present)return;
        fs::path file=cardPath(s);
        bool ok=false;
        std::error_code ec;
        if(fs::exists(file,ec)){
            if(!ec && fs::file_size(file,ec)==IMAGE && !ec){
                try{
                    S bytes=readFile(file,IMAGE);
                    if(bytes.size()==IMAGE){
                        memcpy(c.img.data(),bytes.data(),IMAGE);
                        ok=true;
                    }
                }catch(const std::exception&){}
            }
            if(!ok){
                // Keep the unreadable/oversized file aside and start a fresh card.
                fs::path bak=file;
                bak+=".bak";
                try{fs::rename(file,bak,ec);}catch(const std::exception&){}
                writeFormatted(s);
            }
        }else{
            writeFormatted(s);
            ok=true;
        }
        c.loaded=true;c.present=true;c.status=1;
    }
    fs::path cardPath(int s)const{return dir/cardFile[s];}
    void persist(int s){
        if(!card[s].loaded)return;
        writeFile(cardPath(s),S((const char*)card[s].img.data(),IMAGE));
    }
    void writeFormatted(int s){
        formatImage(card[s].img);
        fs::create_directories(dir);
        writeFile(cardPath(s),S((const char*)card[s].img.data(),IMAGE));
        card[s].loaded=true;
    }

    // ------------------------------------------------------- format/checks
    static U xorFrame(const B* p){
        U x=0;for(int i=0;i<0x7f;i++)x^=p[i];return x;
    }
    static void seal(B* p){p[0x7f]=B(xorFrame(p));}
    static bool frameOk(const B* p){return xorFrame(p)==p[0x7f];}
    static U rd32(const B* p){return U(p[0])|U(p[1])<<8|U(p[2])<<16|U(p[3])<<24;}
    static void wr32(B* p,U v){for(int i=0;i<4;i++)p[i]=B(v>>(8*i));}
    static U rd16(const B* p){return U(p[0])|U(p[1])<<8;}
    static void wr16(B* p,U v){p[0]=B(v);p[1]=B(v>>8);}
    static void formatImage(std::array<B,IMAGE>& img){
        img.fill(0);
        B* d=img.data();
        d[0]='M';d[1]='C';seal(d);
        for(int i=1;i<=15;i++){
            B* f=d+i*0x80;
            f[0]=0xa0;        // free
            f[8]=0xff;f[9]=0xff; // no next block
            seal(f);
        }
        for(int i=16;i<36;i++){
            B* f=d+i*0x80;
            wr32(f,0xffffffffu); // no broken sector
            seal(f);
        }
        memcpy(d+63*0x80,d,0x80); // write-test frame
    }

    // ------------------------------------------- card/save validation & io
    // Validate a raw 128 KiB card: header and directory frame CRCs, valid
    // allocation states, and complete non-overlapping chains for every save.
    // Corrupt images are rejected before they can overwrite the player's card.
    static bool validateImage(const B* img,S& err){
        if(img[0]!='M'||img[1]!='C'){err="Imagem sem cabeçalho MC";return false;}
        if(!frameOk(img)){err="CRC do cabeçalho do cartão inválido";return false;}
        auto validState=[](U st){return st==0x51||st==0x52||st==0x53||(st>=0xa0&&st<=0xa3);};
        for(int i=1;i<=15;i++){
            const B* f=img+size_t(i)*0x80;
            if(!frameOk(f)){err="CRC do diretório do cartão inválido";return false;}
            if(!validState(rd32(f))){err="Estado de bloco inválido no cartão";return false;}
        }
        // The broken-sector list (frames 16..35) is checksummed when present.
        for(int i=16;i<36;i++)
            if(!frameOk(img+size_t(i)*0x80)){err="CRC da lista de setores defeituosos inválido";return false;}
        bool used[15]{};
        for(int i=0;i<15;i++){
            const B* f=img+size_t(i+1)*0x80;
            if(rd32(f)!=0x51)continue;
            U size=rd32(f+4);
            if(size==0||size%BLOCK!=0||size/BLOCK>15){err="Tamanho de save inválido no cartão";return false;}
            U blocks=size/BLOCK;
            size_t n=0;
            while(n<21&&f[10+n])n++;
            if(n==0||n>20){err="Nome de save inválido no cartão";return false;}
            if(!safeSaveName(S((const char*)f+10,n))){err="Nome de save inválido no cartão";return false;}
            int cur=i;
            for(U k=0;k<blocks;k++){
                if(cur<0||cur>14||used[cur]){err="Corrente de blocos inválida no cartão";return false;}
                const B* df=img+size_t(cur+1)*0x80;
                U expected=k==0?0x51:(k+1==blocks?0x53:0x52);
                if(rd32(df)!=expected){err="Corrente de blocos inválida no cartão";return false;}
                used[cur]=true;
                U next=rd16(df+8);
                if(k+1==blocks){
                    if(next!=0xffff){err="Corrente de blocos inválida no cartão";return false;}
                }else{
                    if(next>14){err="Corrente de blocos inválida no cartão";return false;}
                    cur=int(next);
                }
            }
        }
        // Any in-use continuation block must belong to a chain above.
        for(int i=0;i<15;i++){
            U st=rd32(img+size_t(i+1)*0x80);
            if((st==0x52||st==0x53)&&!used[i]){err="Bloco de save órfão no cartão";return false;}
        }
        return true;
    }
    static bool validateSaveData(const std::vector<B>& data,S& err){
        if(data.size()<BLOCK||data.size()%BLOCK!=0||data.size()>size_t(BLOCK)*15){
            err="Tamanho de save PS1 inválido (blocos de 8 KB)";return false;
        }
        if(data[0]!='S'||data[1]!='C'){err="Save PS1 sem cabeçalho de bloco SC";return false;}
        U blocks=U(data.size()/BLOCK);
        if(data[3]<1||data[3]>15||data[3]!=blocks){
            err="Contagem de blocos do save PS1 inválida";return false;
        }
        return true;
    }
    static bool parsePsvSave(const S& bytes,S& name,std::vector<B>& data,S& err,bool& recognized){
        recognized=false;
        if(bytes.size()<4||bytes[0]!=0||bytes[1]!='V'||bytes[2]!='S'||bytes[3]!='P')return false;
        recognized=true;
        if(bytes.size()<0x84+BLOCK){err="Arquivo PSV truncado";return false;}
        const B* p=(const B*)bytes.data();
        if(rd32(p+0x38)!=0x14||rd32(p+0x3c)!=1||rd32(p+0x44)!=0x84){
            err="Cabeçalho PSV inválido (não é um save PS1)";return false;
        }
        U dataSize=rd32(p+0x40);
        if(dataSize!=bytes.size()-0x84||dataSize<BLOCK||dataSize%BLOCK!=0||dataSize>BLOCK*15){
            err="Tamanho de dados PSV inválido";return false;
        }
        size_t n=0;
        while(n<32&&p[0x64+n])n++;
        if(n==0||n>20||!safeSaveName(S((const char*)p+0x64,n))){
            err="Nome de save PSV inválido";return false;
        }
        name=S((const char*)p+0x64,n);
        data.assign(p+0x84,p+bytes.size());
        return validateSaveData(data,err);
    }
    static bool parseMcsSave(const S& bytes,S& name,std::vector<B>& data,S& err,bool& recognized){
        recognized=false;
        if(bytes.size()<0x80+BLOCK||(bytes.size()-0x80)%BLOCK!=0)return false;
        U blocks=U((bytes.size()-0x80)/BLOCK);
        if(blocks<1||blocks>15)return false;
        const B* df=(const B*)bytes.data();
        recognized=true;
        if(!frameOk(df)){err="CRC do diretório do save MCS inválido";return false;}
        U st=rd32(df);
        if(st!=0x51&&st!=0xa1){err="Estado de bloco inválido no save MCS";return false;}
        if(rd32(df+4)!=blocks*BLOCK){err="Tamanho do save MCS não confere com os dados";return false;}
        size_t n=0;
        while(n<21&&df[10+n])n++;
        if(n==0||n>20||!safeSaveName(S((const char*)df+10,n))){err="Nome de save MCS inválido";return false;}
        name=S((const char*)df+10,n);
        data.assign(df+0x80,df+bytes.size());
        return validateSaveData(data,err);
    }
    static bool extractCardBytes(const S& bytes,const B*& img,S& err){
        if(bytes.size()==IMAGE){
            img=(const B*)bytes.data();return true;
        }
        if(bytes.size()==size_t(0xF40)+IMAGE&&bytes[0xF40]=='M'&&bytes[0xF41]=='C'){
            img=(const B*)bytes.data()+0xF40;return true;
        }
        if(bytes.size()==size_t(0x100)+IMAGE&&bytes[0]=='P'&&bytes[1]=='S'&&bytes[2]=='V'){
            img=(const B*)bytes.data()+0x100;return true;
        }
        err="Arquivo não tem 128 KB (imagem de cartão PS1 .mcd/.mcr/.gme)";return false;
    }
    static S gmeContainer(const B* img){
        S out(size_t(0xF40)+IMAGE,'\0');
        memcpy(out.data(),"123-456-STD",12);
        out[0x10]=0;out[0x11]=0;out[0x12]=1;out[0x13]=0;out[0x14]=1;
        for(int i=0;i<16;i++)out[0x15+i]=char(img[size_t(i)*0x80]);
        for(int i=0;i<16;i++)out[0x25+i]=char(img[size_t(i)*0x80+8]);
        memcpy(out.data()+0xF40,img,IMAGE);
        return out;
    }
    static S psvContainer(const S& name,const std::vector<B>& data){
        S out(0x84,'\0');
        B* p=(B*)out.data();
        p[0]=0;p[1]='V';p[2]='S';p[3]='P';
        wr32(p+0x38,0x14);wr32(p+0x3c,1);wr32(p+0x40,U(data.size()));wr32(p+0x44,0x84);
        memcpy(p+0x64,name.data(),std::min<size_t>(name.size(),32));
        out.append((const char*)data.data(),data.size());
        return out;
    }

    // ---------------------------------------------------- directory access
    B* dirFrame(int s,int i){return card[s].img.data()+(i+1)*0x80;}
    const B* dirFrame(int s,int i)const{return card[s].img.data()+(i+1)*0x80;}
    static bool stateValid(U st){return st==0x51||st==0x52||st==0x53||(st>=0xa0&&st<=0xa3);}
    bool entryOk(int s,int i)const{
        const B* f=dirFrame(s,i);
        return frameOk(f)&&stateValid(rd32(f));
    }
    U entryState(int s,int i)const{return rd32(dirFrame(s,i));}
    U entrySize(int s,int i)const{return rd32(dirFrame(s,i)+4);}
    U entryNext(int s,int i)const{return rd16(dirFrame(s,i)+8);}
    S entryName(int s,int i)const{
        const B* f=dirFrame(s,i)+10;
        int n=0;while(n<20&&f[n])n++;
        return S((const char*)f,n);
    }
    void setEntryName(int s,int i,const S& name){
        B* f=dirFrame(s,i)+10;
        memset(f,0,20);
        memcpy(f,name.data(),std::min<size_t>(20,name.size()));
    }
    std::vector<int> chain(int s,int first)const{
        std::vector<int> out;
        if(!card[s].loaded)return out;
        int cur=first;
        for(int guard=0;guard<16;guard++){
            if(cur<0||cur>14)break;
            if(std::find(out.begin(),out.end(),cur)!=out.end())break;
            if(!entryOk(s,cur))break;
            out.push_back(cur);
            U st=entryState(s,cur);
            if(st==0x53||st==0xa3)break;
            int next=int(entryNext(s,cur));
            if(next>14)break;
            cur=next;
        }
        return out;
    }
    int freeBlocks(int s)const{
        int n=0;
        if(!card[s].loaded)return 0;
        for(int i=0;i<15;i++){
            U st=entryState(s,i);
            if(st>=0xa0&&st<=0xa3&&entryOk(s,i))n++;
        }
        return n;
    }

    // ------------------------------------------------------- string helpers
    static bool parseDevice(const S& path,int& slot,S& name){
        if(path.size()<5)return false;
        if((path[0]!='b'&&path[0]!='B')||(path[1]!='u'&&path[1]!='U'))return false;
        if(path[2]<'0'||path[2]>'1')return false;
        if(path[3]<'0'||path[3]>'3')return false;
        if(path[4]!=':')return false;
        slot=path[2]-'0';
        name=path.substr(5);
        while(!name.empty()&&(name[0]=='/'||name[0]=='\\'))name.erase(0,1);
        if(name.size()>20)name.resize(20);
        return true;
    }
    static bool patternMatch(const S& name,const S& pat,bool star){
        for(size_t i=0;i<pat.size();i++){
            uint8_t p=uint8_t(pat[i]);
            if(star&&p=='*')return true;
            uint8_t n=i<name.size()?uint8_t(name[i]):0;
            if(p=='?'){
                if(n==0)return true;
            }else if(p!=n)return false;
        }
        return name.size()<=pat.size();
    }
    int findEntry(int s,int start,U state,const S& pat,bool star)const{
        if(!card[s].loaded)return -1;
        for(int i=start;i<15;i++){
            if(entryState(s,i)!=state||!entryOk(s,i))continue;
            if(patternMatch(entryName(s,i),pat,star))return i;
        }
        return -1;
    }

    // ---------------------------------------------------- guest memory
    static bool gRead(Cpu& m,U addr,void* dst,size_t n){
        U p=addr&0x1fffff;
        if(p+n>0x200000)return false;
        memcpy(dst,m.ram+p,n);
        return true;
    }
    static bool gWrite(Cpu& m,U addr,const void* src,size_t n){
        U p=addr&0x1fffff;
        if(p+n>0x200000)return false;
        memcpy(m.ram+p,src,n);
        return true;
    }
    static S gString(Cpu& m,U addr,size_t max=64){
        S s;
        U p=addr&0x1fffff;
        if(p>=0x200000)return s;
        for(size_t i=0;i<max&&p+i<0x200000;i++){
            char c=char(m.ram[p+i]);
            if(!c)break;
            s+=c;
        }
        return s;
    }

    // ------------------------------------------------- events / outcomes
    static U swSpec(U outcome){
        return outcome==OUT_OK?4:outcome==OUT_TIMEOUT?0x100:outcome==OUT_CHANGED?0x2000:0x8000;
    }
    static U hwSpec(U outcome){
        return outcome==OUT_OK?4:outcome==OUT_TIMEOUT?0x100:outcome==OUT_CHANGED?0x2000:outcome==OUT_WRITE?0x8001:0x8000;
    }
    void deliverSw(U outcome,U device){
        lastDevice=device;
        if(std::getenv("LONDON_LOG_CARD"))fprintf(stderr,"CARD sw outcome=%u dev=%x spec=%x\n",outcome,device,swSpec(outcome));
        queueOutcome(SW_CLASS,swSpec(outcome));
    }
    void deliverHw(U outcome,U device){
        lastDevice=device;
        if(std::getenv("LONDON_LOG_CARD"))fprintf(stderr,"CARD hw outcome=%u dev=%x spec=%x\n",outcome,device,hwSpec(outcome));
        queueOutcome(HW_CLASS,hwSpec(outcome));
    }
    void deliverOutcome(U outcome,U device,const std::function<void(U,U)>& deliver){
        (void)deliver;
        lastDevice=device;
        if(std::getenv("LONDON_LOG_CARD"))fprintf(stderr,"CARD outcome=%u dev=%x\n",outcome,device);
        queueOutcome(SW_CLASS,swSpec(outcome));
        queueOutcome(HW_CLASS,hwSpec(outcome));
    }
    U slotOutcome(int s)const{
        if(!card[s].present||!card[s].loaded)return OUT_TIMEOUT;
        if(!formatted(card[s]))return OUT_CHANGED;
        return OUT_OK;
    }
    void commandOutcome(int s,U outcome){
        card[s].status=outcome==OUT_TIMEOUT?0x11:(outcome==OUT_ERROR?0x21:1);
        lastDevice=U(s)<<4;
    }

    // ------------------------------------------------ low level functions
    U cardInfo(U port,const std::function<void(U,U)>& deliver){
        (void)deliver;
        int s=int((port>>4)&1);
        ensureLoaded();
        U outcome=slotOutcome(s);
        commandOutcome(s,outcome);
        deliverOutcome(outcome,port,deliver);
        return 1;
    }
    U cardReadWrite(Cpu& m,U port,U sector,U addr,bool write,const std::function<void(U,U)>& deliver){
        int s=int((port>>4)&1);
        ensureLoaded();
        if(sector>=0x400)return 0;
        U outcome=card[s].present&&card[s].loaded?OUT_OK:OUT_TIMEOUT;
        if(outcome==OUT_OK){
            U off=sector*SECTOR;
            if(write){
                if(addr!=0){
                    B buf[SECTOR];
                    if(!gRead(m,addr,buf,SECTOR))return 0;
                    memcpy(card[s].img.data()+off,buf,SECTOR);
                    persist(s);
                }
            }else{
                if(!gWrite(m,addr,card[s].img.data()+off,SECTOR))return 0;
            }
        }
        commandOutcome(s,outcome);
        deliverHw(outcome,port);
        return 1;
    }

    // ------------------------------------------------------- file system
    struct MapMem {
        Cpu* m=nullptr;
        bool read(U addr,void* dst,size_t n)const{
            if(!m)return false;
            U p=addr&0x1fffff;
            if(p+n>0x200000)return false;
            memcpy(dst,m->ram+p,n);
            return true;
        }
        bool write(U addr,const void* src,size_t n)const{
            if(!m)return false;
            U p=addr&0x1fffff;
            if(p+n>0x200000)return false;
            memcpy(m->ram+p,src,n);
            return true;
        }
        S str(U addr,size_t max=64)const{
            S s;
            if(!m)return s;
            U p=addr&0x1fffff;
            if(p>=0x200000)return s;
            for(size_t i=0;i<max&&p+i<0x200000;i++){
                char c=char(m->ram[p+i]);
                if(!c)break;
                s+=c;
            }
            return s;
        }
    };

    // Reads/writes file bytes (128-byte aligned chunks handled by callers).
    bool fileSector(int s,int first,U pos,U& sector)const{
        auto ch=chain(s,first);
        U blockIdx=pos/BLOCK;
        U in=pos%BLOCK;
        if(blockIdx>=ch.size())return false;
        sector=U(ch[blockIdx]+1)*64+in/SECTOR;
        return true;
    }
    bool readFileBytes(int s,int first,U pos,MapMem& mem,U dst,U bytes){
        B buf[SECTOR];
        U done=0;
        while(done<bytes){
            U sector;
            if(!fileSector(s,first,pos+done,sector))return false;
            memcpy(buf,card[s].img.data()+size_t(sector)*SECTOR,SECTOR);
            if(!mem.write(dst+done,buf,SECTOR))return false;
            done+=SECTOR;
        }
        return true;
    }
    bool writeFileBytes(int s,int first,U pos,MapMem& mem,U src,U bytes){
        B buf[SECTOR];
        U done=0;
        while(done<bytes){
            U sector;
            if(!fileSector(s,first,pos+done,sector))return false;
            if(!mem.read(src+done,buf,SECTOR))return false;
            memcpy(card[s].img.data()+size_t(sector)*SECTOR,buf,SECTOR);
            done+=SECTOR;
        }
        persist(s);
        return true;
    }
    int createFile(int s,const S& name,U blocks,U& err){
        if(blocks==0||blocks>15){err=0x16;return -1;}
        if(findEntry(s,0,0x51,name,false)>=0){err=0x11;return -1;}
        std::vector<int> freeList;
        for(int i=0;i<15&&int(freeList.size())<int(blocks);i++){
            U st=entryState(s,i);
            if(st>=0xa0&&st<=0xa3&&entryOk(s,i))freeList.push_back(i);
        }
        if(int(freeList.size())<int(blocks)){err=0x1c;return -1;}
        for(size_t k=0;k<freeList.size();k++){
            int i=freeList[k];
            B* f=dirFrame(s,i);
            memset(f,0,SECTOR);
            U state=(k==0)?0x51:(k+1==freeList.size()?0x53:0x52);
            wr32(f,state);
            wr16(f+8,k+1<freeList.size()?U(freeList[k+1]):0xffffu);
            seal(f);
        }
        B* first=dirFrame(s,freeList[0]);
        wr32(first+4,blocks*BLOCK);
        memset(first+10,0,20);
        memcpy(first+10,name.data(),std::min<size_t>(20,name.size()));
        seal(first);
        persist(s);
        return freeList[0];
    }
    int allocFd(int slot,U mode,U size,U first,int s,U& err){
        for(int fd=2;fd<16;fd++)if(!files[fd].used){
            files[fd]=MemCardFileHle{};
            files[fd].used=true;files[fd].slot=s;files[fd].mode=mode;
            files[fd].size=size;files[fd].first=U(first);files[fd].number=U(fd);
            return fd;
        }
        err=0x18;return -1;
    }
    MemCardFileHle* openFd(U fd){
        if(fd<2||fd>=16||!files[fd].used){lastError=9;return nullptr;}
        return &files[fd];
    }
    // File function errors only set the FCB error (`_get_error`); the BIOS
    // does not queue SwCARD/HwCARD events for open/close/erase/format, even
    // when the open mode carries the async bit (that bit governs read/write).
    U fileError(int s,U err,U port,U mode,const std::function<void(U,U)>& deliver){
        (void)s;(void)port;(void)mode;(void)deliver;
        lastError=err;
        if(std::getenv("LONDON_LOG_CARD"))fprintf(stderr,"CARD error err=%x port=%x\n",err,port);
        return 0xffffffffu;
    }
    U openFile(const S& path,U mode,const std::function<void(U,U)>& deliver){
        if(std::getenv("LONDON_LOG_CARD"))fprintf(stderr,"CARD open '%s' mode=%08x\n",path.c_str(),mode);
        ensureLoaded();
        int s=0;S name;
        if(!parseDevice(path,s,name)){
            if(std::getenv("LONDON_LOG_CARD"))fprintf(stderr,"CARD open bad device\n");
            lastError=0x13;return 0xffffffffu;
        }
        if(!card[s].present||!card[s].loaded||!formatted(card[s])){
            if(std::getenv("LONDON_LOG_CARD"))fprintf(stderr,"CARD open no card/formatted=%d\n",int(formatted(card[s])));
            return fileError(s,0x10,U(s)<<4,mode,deliver);
        }
        U err=0;
        if(mode&MODE_CREATE){
            U blocks=(mode>>16)&0xffff;
            int first=createFile(s,name,blocks,err);
            if(first<0){
                if(std::getenv("LONDON_LOG_CARD"))fprintf(stderr,"CARD create fail err=%x\n",err);
                return fileError(s,err,U(s)<<4,mode,deliver);
            }
            int fd=allocFd(s,mode,blocks*BLOCK,first,s,err);
            if(fd<0)return fileError(s,err,U(s)<<4,mode,deliver);
            files[fd].name=name;
            if(std::getenv("LONDON_LOG_CARD"))fprintf(stderr,"CARD created fd=%d first=%d blocks=%u\n",fd,first,blocks);
            return U(fd);
        }
        int first=findEntry(s,0,0x51,name,false);
        if(first<0){
            if(std::getenv("LONDON_LOG_CARD"))fprintf(stderr,"CARD open not found\n");
            return fileError(s,0x02,U(s)<<4,mode,deliver);
        }
        int fd=allocFd(s,mode,entrySize(s,first),first,s,err);
        if(fd<0)return fileError(s,err,U(s)<<4,mode,deliver);
        files[fd].name=name;
        if(std::getenv("LONDON_LOG_CARD"))fprintf(stderr,"CARD opened fd=%d first=%d size=%u\n",fd,first,entrySize(s,first));
        return U(fd);
    }
    U closeFile(U fd){
        auto* f=openFd(fd);
        if(!f)return 0xffffffffu;
        *f=MemCardFileHle{};
        return fd;
    }
    U lseekFile(U fd,U offset,U whence){
        auto* f=openFd(fd);
        if(!f)return 0xffffffffu;
        U pos=f->pos;
        if(whence==0)pos=offset;
        else if(whence==1)pos=U(int32_t(pos)+int32_t(offset));
        else if(whence==2){/* real BIOS bug: leaves the position */ }
        else{lastError=0x16;return 0xffffffffu;}
        f->pos=pos;
        return pos;
    }
    U readWriteFile(Cpu& m,U fd,U bufAddr,U len,bool write,const std::function<void(U,U)>& deliver){
        auto* f=openFd(fd);
        if(!f)return 0xffffffffu;
        if(len==0){f->err=0x16;lastError=0x16;return 0xffffffffu;}
        if(f->pos>=f->size)return 0;
        if((f->pos%SECTOR)!=0){f->err=0x16;lastError=0x16;return 0xffffffffu;}
        U avail=f->size-f->pos;
        // FASYNC files move one 128-byte sector per call and report 0: the
        // caller (London's card task) loops until 0 and then waits for the
        // SwCARD EvSpIOE event before advancing by one sector.
        bool async=(f->mode&MODE_ASYNC)!=0;
        U chunk=std::min(len,avail);
        if(async)chunk=std::min<U>(chunk,SECTOR);
        chunk-=chunk%SECTOR;
        if(chunk==0)return 0;
        if(std::getenv("LONDON_LOG_CARD"))fprintf(stderr,"CARD %s fd=%u first=%u pos=%u len=%u chunk=%u async=%d\n",write?"write":"read",fd,f->first,f->pos,len,chunk,int(async));
        MapMem mem;mem.m=&m;
        bool ok;
        if(write)ok=writeFileBytes(f->slot,int(f->first),f->pos,mem,bufAddr,chunk);
        else ok=readFileBytes(f->slot,int(f->first),f->pos,mem,bufAddr,chunk);
        if(!ok){f->err=0x10;lastError=0x10;return 0xffffffffu;}
        f->pos+=chunk;
        if(async){
            deliverSw(OUT_OK,U(f->slot)<<4);
            return 0;
        }
        (void)deliver;
        return chunk;
    }
    U getcFile(U fd){
        auto* f=openFd(fd);
        if(!f)return 0xffffffffu;
        if(f->pos>=f->size){lastError=0x16;return 0xffffffffu;}
        auto ch=chain(f->slot,int(f->first));
        U blockIdx=f->pos/BLOCK;
        if(blockIdx>=ch.size()){lastError=0x16;return 0xffffffffu;}
        U off=size_t(ch[blockIdx]+1)*BLOCK+(f->pos%BLOCK);
        B b=card[f->slot].img[off];
        f->pos++;
        return U(int32_t(int8_t(b)));
    }
    U putcFile(U fd,U c){
        auto* f=openFd(fd);
        if(!f)return 0xffffffffu;
        if(f->pos>=f->size){lastError=0x16;return 0xffffffffu;}
        auto ch=chain(f->slot,int(f->first));
        U blockIdx=f->pos/BLOCK;
        if(blockIdx>=ch.size()){lastError=0x16;return 0xffffffffu;}
        U off=size_t(ch[blockIdx]+1)*BLOCK+(f->pos%BLOCK);
        card[f->slot].img[off]=B(c);
        f->pos++;
        persist(f->slot);
        return 1;
    }
    U formatDevice(const S& path,const std::function<void(U,U)>& deliver){
        ensureLoaded();
        int s;S name;
        if(!parseDevice(path,s,name))return 0;
        if(!card[s].present||!card[s].loaded)return 0;
        formatImage(card[s].img);
        persist(s);
        card[s].status=1;
        deliverOutcome(OUT_OK,U(s)<<4,deliver);
        return 1;
    }
    U eraseFile(const S& path,const std::function<void(U,U)>& deliver){
        ensureLoaded();
        int s;S name;
        if(!parseDevice(path,s,name)){lastError=0x13;return 0;}
        if(!card[s].present||!formatted(card[s])){lastError=0x10;return 0;}
        int first=findEntry(s,0,0x51,name,false);
        if(first<0){lastError=0x02;return 0;}
        auto ch=chain(s,first);
        for(int i:ch){
            B* f=dirFrame(s,i);
            U st=rd32(f);
            wr32(f,st+0x50);
            seal(f);
        }
        persist(s);
        deliverOutcome(OUT_OK,U(s)<<4,deliver);
        return 1;
    }
    U undeleteFile(const S& path,const std::function<void(U,U)>& deliver){
        ensureLoaded();
        int s;S name;
        if(!parseDevice(path,s,name)){lastError=0x13;return 0;}
        if(!card[s].present||!formatted(card[s])){lastError=0x10;return 0;}
        int first=findEntry(s,0,0xa1,name,false);
        if(first<0){lastError=0x02;return 0;}
        auto ch=chain(s,first);
        for(int i:ch)if(!(entryState(s,i)>=0xa1&&entryState(s,i)<=0xa3)){lastError=0x11;return 0;}
        for(int i:ch){
            B* f=dirFrame(s,i);
            U st=rd32(f);
            wr32(f,st-0x50);
            seal(f);
        }
        persist(s);
        deliverOutcome(OUT_OK,U(s)<<4,deliver);
        return 1;
    }
    U renameFile(const S& oldPath,const S& newPath,const std::function<void(U,U)>& deliver){
        ensureLoaded();
        int os,ns;S oldName,newName;
        if(!parseDevice(oldPath,os,oldName)||!parseDevice(newPath,ns,newName)){lastError=0x13;return 0;}
        if(os!=ns){lastError=0x12;return 0;}
        if(!card[os].present||!formatted(card[os])){lastError=0x10;return 0;}
        int first=findEntry(os,0,0x51,oldName,false);
        if(first<0){lastError=0x02;return 0;}
        if(findEntry(os,0,0x51,newName,false)>=0){lastError=0x11;return 0;}
        setEntryName(os,first,newName);
        seal(dirFrame(os,first));
        persist(os);
        deliverOutcome(OUT_OK,U(os)<<4,deliver);
        return 1;
    }
    void fillDirentry(Cpu& m,int s,int i,U dst){
        B entry[0x28]{};
        S name=entryName(s,i);
        memcpy(entry,name.data(),std::min<size_t>(20,name.size()));
        wr32(entry+0x14,entryState(s,i)==0x51?0x50:0xa0);
        wr32(entry+0x18,entrySize(s,i));
        wr32(entry+0x1c,0);
        wr32(entry+0x20,U(i+1)*64);
        wr32(entry+0x24,0);
        gWrite(m,dst,entry,sizeof entry);
    }
    U firstFile(Cpu& m,U pathAddr,U direntryAddr,const std::function<void(U,U)>& deliver){
        ensureLoaded();
        S path=gString(m,pathAddr,64);
        int s;S pat;
        if(!parseDevice(path,s,pat)){searching=false;deliverHw(OUT_ERROR,U(0)<<4);return 0;}
        if(!card[s].present||!card[s].loaded||!formatted(card[s])){searching=false;deliverHw(slotOutcome(s)==OUT_OK?OUT_TIMEOUT:slotOutcome(s),U(s)<<4);return 0;}
        searchSlot=s;searchPattern=pat;searchNext=0;searching=true;
        U state=findMode?0xa1:0x51;
        int i=findEntry(s,0,state,pat,true);
        // The real BIOS reads sector 0 / loads the directory before it can
        // answer; those card transfers end with HwCARD EvSpIOE (or the error
        // spec). Some file libraries wait for that HwCARD event after the
        // first directory lookup, even when the result is "no entries".
        deliverHw(slotOutcome(s),U(s)<<4);
        if(i<0){searchNext=15;return 0;}
        searchNext=i+1;
        fillDirentry(m,s,i,direntryAddr);
        (void)deliver;
        return direntryAddr;
    }
    U nextFile(Cpu& m,U direntryAddr,const std::function<void(U,U)>& deliver){
        if(!searching)return 0;
        if(!card[searchSlot].loaded)return 0;
        U state=findMode?0xa1:0x51;
        int i=findEntry(searchSlot,searchNext,state,searchPattern,true);
        if(i<0){searchNext=15;return 0;}
        searchNext=i+1;
        fillDirentry(m,searchSlot,i,direntryAddr);
        deliverOutcome(OUT_OK,U(searchSlot)<<4,deliver);
        return direntryAddr;
    }

    // ------------------------------------------------------------ service
    bool service(Cpu& m,const std::function<void(U,U)>& deliver){
        ensureLoaded();
        U pc=m.pc,fn=m.r[9];
        U a0=m.r[4],a1=m.r[5],a2=m.r[6];
        if(std::getenv("LONDON_LOG_CARD")&&((pc==0xa0&&fn==0xab)||(pc==0xb0&&fn==0x32))){
            U base=0x800e8800;
            fprintf(stderr,"CARD svc pc=%x fn=%x a0=%x |",pc,fn,a0);
            for(U i=0;i<16;i++)fprintf(stderr," %x",word(m.ram+((base+4*i)&0x1fffff)));
            fprintf(stderr,"\n");
        }
        auto resume=[&](U v){m.resume(v);};
        if(pc==0xa0){
            switch(fn){
            case 0x55: resume(0);return true; // _bu_init (A55)
            case 0x70: ensureLoaded();resume(1);return true; // _bu_init alias (A70)
            case 0xab: resume(cardInfo(a0,deliver));return true;
            case 0xac: { // _card_load
                int s=int((a0>>4)&1);
                U outcome=slotOutcome(s);
                commandOutcome(s,outcome);
                deliverOutcome(outcome,a0,deliver);
                resume(1);return true;
            }
            case 0xad: { // _card_auto(flag)
                U old=autoFormat?1:0;autoFormat=a0!=0;resume(old);return true;
            }
            case 0xaf: { // card_write_test(port)
                int s=int((a0>>4)&1);
                deliverOutcome(card[s].present?OUT_OK:OUT_TIMEOUT,a0,deliver);
                resume(1);return true;
            }
            default:
                if(fn<=0x09){
                    // A(00h..09h) mirror the B functions 32h..3Bh
                    return serviceFile(m,fn+0x32,deliver);
                }
                return false;
            }
        }
        if(pc==0xb0){
            switch(fn){
            case 0x4a: ensureLoaded();started=true;resume(1);return true; // InitCARD
            case 0x4b: ensureLoaded();started=true;resume(1);return true; // StartCARD
            case 0x4c: started=false;resume(1);return true; // StopCARD
            case 0x4d: resume(cardInfo(a0,deliver));return true; // _card_info_subfunc
            case 0x4e: resume(cardReadWrite(m,a0,a1,a2,true,deliver));return true;
            case 0x4f: resume(cardReadWrite(m,a0,a1,a2,false,deliver));return true;
            case 0x50: resume(0);return true; // _new_card
            case 0x58: resume(lastDevice);return true; // _card_chan
            case 0x5c: case 0x5d: { // _card_status/_card_wait
                U arg=a0;
                int s=arg<=1?int(arg):int((arg>>4)&1);
                ensureLoaded();
                U st=(card[s].present&&card[s].loaded)?(card[s].status?card[s].status:1):0x11;
                if(st==0x21)st=0x21;
                if(!card[s].present||!card[s].loaded)st=0x11;
                resume(st);return true;
            }
            case 0x32: case 0x33: case 0x34: case 0x35: case 0x36:
            case 0x37: case 0x39: case 0x3a: case 0x3b:
            case 0x40: case 0x41: case 0x42: case 0x43: case 0x44:
            case 0x45: case 0x46: case 0x54: case 0x55: case 0x59:
                return serviceFile(m,fn,deliver);
            default:
                return false;
            }
        }
        return false;
    }

    bool serviceFile(Cpu& m,U fn,const std::function<void(U,U)>& deliver){
        U a0=m.r[4],a1=m.r[5],a2=m.r[6];
        auto resume=[&](U v){m.resume(v);};
        if(fn==0x32){ // open(filename, accessmode)
            S path=gString(m,a0,64);
            resume(openFile(path,a1,deliver));return true;
        }
        if(fn==0x33){ resume(lseekFile(a0,a1,a2));return true; }
        if(fn==0x34){ resume(readWriteFile(m,a0,a1,a2,false,deliver));return true; }
        if(fn==0x35){
            if(a0==1){
                // stdout/stderr (program.cpp handles fd 1 first, but be safe)
                U len=a2;S bytes;
                bytes.resize(std::min<U>(len,0x10000));
                gRead(m,a1,bytes.data(),bytes.size());
                fwrite(bytes.data(),1,bytes.size(),stderr);
                resume(len);return true;
            }
            resume(readWriteFile(m,a0,a1,a2,true,deliver));return true;
        }
        if(fn==0x36){ resume(closeFile(a0));return true; }
        if(fn==0x37){ // ioctl
            resume(0);return true;
        }
        if(fn==0x39){ resume(0);return true; } // isatty: card files are not tty
        if(fn==0x3a){ resume(getcFile(a0));return true; }
        if(fn==0x3b){ resume(putcFile(a1,a0));return true; } // putc(char, fd)
        if(fn==0x40){ resume(0);return true; } // cd: not supported on bu
        if(fn==0x41){ // format(devicename)
            S path=gString(m,a0,64);
            resume(formatDevice(path,deliver));return true;
        }
        if(fn==0x42){ // firstfile2(filename, direntry)
            resume(firstFile(m,a0,a1,deliver));return true;
        }
        if(fn==0x43){ resume(nextFile(m,a1,deliver));return true; }
        if(fn==0x44){
            S oldp=gString(m,a0,64),newp=gString(m,a1,64);
            resume(renameFile(oldp,newp,deliver));return true;
        }
        if(fn==0x45){
            S path=gString(m,a0,64);
            resume(eraseFile(path,deliver));return true;
        }
        if(fn==0x46){
            S path=gString(m,a0,64);
            resume(undeleteFile(path,deliver));return true;
        }
        if(fn==0x54){ resume(lastError);return true; }
        if(fn==0x55){
            if(a0>=2&&a0<16&&files[a0].used){resume(files[a0].err);return true;}
            resume(0xffffffffu);return true;
        }
        if(fn==0x59){ // testdevice(name)
            S name=gString(m,a0,24);
            bool ok=name.rfind("bu",0)==0||name.rfind("cdrom:",0)==0||name.rfind("tty",0)==0;
            resume(ok?1:0);return true;
        }
        return false;
    }

    // --------------------------------------------------- host management
    bool backupCard(int slot,S& err){
        std::error_code ec;
        fs::path src=cardPath(slot),bak=src;
        bak+=".bak";
        try{
            if(fs::is_regular_file(src,ec)){
                fs::create_directories(dir,ec);
                fs::copy_file(src,bak,fs::copy_options::overwrite_existing,ec);
                if(ec){err="Falha ao criar backup do cartão: "+ec.message();return false;}
            }else if(card[slot].loaded&&card[slot].present){
                fs::create_directories(dir,ec);
                writeFile(bak,S((const char*)card[slot].img.data(),IMAGE));
            }
        }catch(const std::exception& e){
            err=S("Falha ao criar backup do cartão: ")+e.what();return false;
        }
        return true;
    }
    bool formatCard(int slot){S err;return formatCard(slot,err);}
    bool formatCard(int slot,S& err){
        if(slot<0||slot>1){err="Cartão inválido";return false;}
        std::error_code ec;
        if(fs::is_regular_file(cardPath(slot),ec)&&!backupCard(slot,err))return false;
        ensureLoaded();
        card[slot].present=true;
        writeFormatted(slot);
        card[slot].loaded=true;
        return true;
    }
    bool addSave(int slot,const S& name,const std::vector<B>& data,S& err){
        if(slot<0||slot>1){err="Cartão inválido";return false;}
        if(!safeSaveName(name)){err="Nome de save PS1 inválido";return false;}
        if(!validateSaveData(data,err))return false;
        std::error_code ec;
        if(fs::is_regular_file(cardPath(slot),ec)&&!backupCard(slot,err))return false;
        ensureLoaded();
        if(!card[slot].present||!card[slot].loaded){err="Cartão de memória ausente";return false;}
        if(!formatted(card[slot])){err="Cartão de memória não está formatado";return false;}
        if(findEntry(slot,0,0x51,name,false)>=0){err="Já existe um save com esse nome no cartão";return false;}
        U blocks=U(data.size()/BLOCK);
        if(freeBlocks(slot)<int(blocks)){err="Blocos livres insuficientes no cartão para este save";return false;}
        U code=0;
        int first=createFile(slot,name,blocks,code);
        if(first<0){err="Falha ao alocar blocos no cartão";return false;}
        auto ch=chain(slot,first);
        if(ch.size()!=blocks){err="Falha ao alocar blocos no cartão";return false;}
        for(size_t k=0;k<blocks;k++)
            memcpy(card[slot].img.data()+size_t(ch[k]+1)*BLOCK,data.data()+k*BLOCK,BLOCK);
        persist(slot);
        return true;
    }
    bool findSave(int slot,const S& name,std::vector<B>& dirFrame,std::vector<B>& data,S& err){
        if(slot<0||slot>1){err="Cartão inválido";return false;}
        ensureLoaded();
        if(!card[slot].present||!card[slot].loaded){err="Cartão ausente";return false;}
        int first=findEntry(slot,0,0x51,name,false);
        if(first<0){err="Save não encontrado no cartão";return false;}
        U size=entrySize(slot,first);
        if(size==0||size%BLOCK!=0||size/BLOCK>15){err="Tamanho de save inválido no cartão";return false;}
        U blocks=size/BLOCK;
        auto ch=chain(slot,first);
        if(U(ch.size())!=blocks){err="Corrente de blocos inválida no cartão";return false;}
        const B* start=card[slot].img.data()+size_t(first+1)*0x80;
        dirFrame.assign(start,start+0x80);
        data.resize(size_t(blocks)*BLOCK);
        for(U k=0;k<blocks;k++)
            memcpy(data.data()+size_t(k)*BLOCK,card[slot].img.data()+size_t(ch[k]+1)*BLOCK,BLOCK);
        return true;
    }
    bool importCard(int slot,const fs::path& src,S& err){
        if(slot<0||slot>1){err="Cartão inválido";return false;}
        try{
            std::error_code ec;
            if(!fs::exists(src,ec)||!fs::is_regular_file(src,ec)){err="Arquivo de cartão ou save não encontrado";return false;}
            auto size=fs::file_size(src,ec);
            if(ec){err="Não foi possível ler o arquivo";return false;}
            if(size>size_t(0x20F40)){err="Arquivo grande demais para um cartão ou save PS1";return false;}
            S bytes=readFile(src,0x40000);
            const B* img=nullptr;
            S cardErr;
            if(extractCardBytes(bytes,img,cardErr)){
                if(!validateImage(img,err))return false;
                if(!backupCard(slot,err))return false;
                card[slot].img.fill(0);
                memcpy(card[slot].img.data(),img,IMAGE);
                card[slot].loaded=true;card[slot].present=true;card[slot].status=1;
                fs::create_directories(dir);
                writeFile(cardPath(slot),S((const char*)img,IMAGE));
                return true;
            }
            S saveName;
            std::vector<B> data;
            bool recognized=false;
            if(parsePsvSave(bytes,saveName,data,err,recognized))return addSave(slot,saveName,data,err);
            if(recognized)return false;
            if(parseMcsSave(bytes,saveName,data,err,recognized))return addSave(slot,saveName,data,err);
            if(recognized)return false;
            err=cardErr;
            if(bytes.size()!=size_t(0x80)&&bytes.size()!=size_t(0x84))
                err="Arquivo não tem 128 KB nem é um save PS1 válido (.mcd/.mcr/.gme/.mcs/.psv)";
            return false;
        }catch(const std::exception& e){err=e.what();return false;}
    }
    bool exportCard(int slot,const fs::path& dst,S& err){
        if(slot<0||slot>1){err="Cartão inválido";return false;}
        ensureLoaded();
        if(!card[slot].present||!card[slot].loaded){err="Cartão ausente";return false;}
        try{
            S ext=dst.extension().string();
            for(char& c:ext)c=char(std::tolower((unsigned char)c));
            if(ext==".gme")writeFile(dst,gmeContainer(card[slot].img.data()));
            else writeFile(dst,S((const char*)card[slot].img.data(),IMAGE));
            return true;
        }catch(const std::exception& e){err=e.what();return false;}
    }
    bool exportSave(int slot,const S& name,const fs::path& dst,S& err){
        if(slot<0||slot>1){err="Cartão inválido";return false;}
        std::vector<B> dirFrame,data;
        if(!findSave(slot,name,dirFrame,data,err))return false;
        try{
            S ext=dst.extension().string();
            for(char& c:ext)c=char(std::tolower((unsigned char)c));
            if(ext==".psv"){
                writeFile(dst,psvContainer(name,data));
                return true;
            }
            if(ext==".mcs"){
                S out((const char*)dirFrame.data(),dirFrame.size());
                out.append((const char*)data.data(),data.size());
                writeFile(dst,out);
                return true;
            }
            err="Use .mcs ou .psv para exportar um save individual";
            return false;
        }catch(const std::exception& e){err=e.what();return false;}
    }
    J info(){
        ensureLoaded();
        J out;
        out["enabled"]=enabled;
        out["slot2"]=slot2;
        J arr=J::array();
        for(int s=0;s<2;s++){
            J o;
            o["slot"]=s+1;
            o["present"]=card[s].present&&card[s].loaded;
            o["file"]=utf(cardPath(s));
            o["formatted"]=card[s].loaded&&formatted(card[s]);
            o["free"]=freeBlocks(s);
            J list=J::array();
            if(card[s].loaded&&formatted(card[s])){
                for(int i=0;i<15;i++){
                    if(entryState(s,i)!=0x51||!entryOk(s,i))continue;
                    S name=entryName(s,i);
                    S title;
                    // Standard PS1 block header: "SC" at +0x00, icon flags at
                    // +0x02, block count at +0x03 and a 64-byte Shift-JIS
                    // title at +0x04. Some games leave non-text bytes there;
                    // only expose a clean printable title and let the launcher
                    // fall back to the directory file name otherwise.
                    size_t off=size_t(i+1)*BLOCK;
                    if(off+0x44<=IMAGE&&card[s].img[off]=='S'&&card[s].img[off+1]=='C'){
                        const B* t=card[s].img.data()+off+0x04;
                        size_t n=0;while(n<0x40&&t[n])n++;
                        if(n>0){
                            if(char* conv=SDL_iconv_string("UTF-8","CP932",(const char*)t,n)){
                                S decoded(conv);SDL_free(conv);
                                bool clean=true;int glyphs=0;
                                for(size_t k=0;k<decoded.size()&&clean;){
                                    unsigned char c=(unsigned char)decoded[k];
                                    uint32_t cp=c;size_t len=1;
                                    if(c<0x80)cp=c;
                                    else if((c&0xE0)==0xC0){cp=c&0x1F;len=2;}
                                    else if((c&0xF0)==0xE0){cp=c&0x0F;len=3;}
                                    else if((c&0xF8)==0xF0){cp=c&0x07;len=4;}
                                    else{clean=false;break;}
                                    if(k+len>decoded.size()){clean=false;break;}
                                    for(size_t j=1;j<len;j++){
                                        if((decoded[k+j]&0xC0)!=0x80){clean=false;break;}
                                        cp=(cp<<6)|((unsigned char)decoded[k+j]&0x3F);
                                    }
                                    if(!clean||cp<0x20||cp==0xFFFD||(cp>=0xFF61&&cp<=0xFF9F)||
                                       (cp>=0xE000&&cp<=0xF8FF)){clean=false;break;}
                                    if(cp!=' ')glyphs++;
                                    k+=len;
                                }
                                size_t a=0,b=decoded.size();
                                while(a<b&&decoded[a]==' ')a++;
                                while(b>a&&decoded[b-1]==' ')b--;
                                if(clean&&glyphs>=1&&b>a)title=decoded.substr(a,b-a);
                            }
                        }
                    }
                    list.push_back(J{{"name",name},{"title",title},{"size",entrySize(s,i)},{"blocks",chain(s,i).size()}});
                }
            }
            o["files"]=list;
            arr.push_back(o);
        }
        out["cards"]=arr;
        return out;
    }
};
using MemCardHleBase=MemCardHle;
static MemCardHle memCards;
