#include "state.hpp"
#include "../module_api.hpp"
#include <climits>
#include <initializer_list>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <vector>
#include <cstring>
#include <algorithm>
#include <string>
// Launcher settings live outside the serialized PS1 machine.
static unsigned xpBonus=0, encounterMode=0;
static bool debugSurvival=false;
static unsigned gameEvents=0;
// Battle speed (host option): during battle the host runs extra game frames
// per displayed frame with this flag set. Those subtick frames must keep the
// music/sound clock at 1x, so the vblank-scheduled audio update is skipped
// while the flag is set (see run()). The host still mixes one 735-frame SPU
// tick per displayed frame.
static bool battleHoldAudio=false;
EXPORT void battle_hold_audio(unsigned hold){battleHoldAudio=hold!=0;}
EXPORT unsigned module_api_version(){return LONDON_MODULE_API_VERSION;}
EXPORT unsigned take_game_events(){unsigned e=gameEvents;gameEvents=0;return e;}
EXPORT void debug_survival(unsigned enabled){debugSurvival=enabled!=0;}
EXPORT void gameplay_options(unsigned xp,unsigned encounters){
    xpBonus=xp<=3?xp:0;
    encounterMode=encounters<=2?encounters:0;
}
struct Machine;
static void observePacket(const Machine&);
static thread_local const uint16_t* textureSource=nullptr;

// Portable pt-BR text-codec hook (configured by the native host from the
// external package). Hooks are scoped to registered translated text block
// ranges, so untranslated English text/menus keep the pristine font, CODE.TBL,
// width table and parser semantics. Glyph rows and widths come from the
// external pack; no FNT/overlay memory is written.
static constexpr int kPtbrMaxGlyphs=64;
static constexpr int kPtbrMaxRanges=4096;
static uint8_t ptbrCodeGlyph[256]{}; // 1-based glyph index, 0 = not an accent
static uint8_t ptbrCodeWidth[256]{};
static bool ptbrHooksActive=false;
static bool ptbrTextIndexReady=false;
static uint32_t ptbrGlyphSlots[kPtbrMaxGlyphs]{};
static uint16_t ptbrGlyphRows[kPtbrMaxGlyphs][12]{};
static int ptbrGlyphCount=0;
static int ptbrCurrentGlyph=-1;
struct PtbrRange{uint32_t start,len;};
static PtbrRange ptbrRanges[kPtbrMaxRanges]{};
static int ptbrRangeCount=0;
EXPORT void ptbr_configure_glyphs(const uint32_t* slots,const uint16_t* rows,int count){
    if(!slots||!rows||count<0||count>kPtbrMaxGlyphs){
        ptbrGlyphCount=0;ptbrCurrentGlyph=-1;return;
    }
    for(int i=0;i<count;i++){
        ptbrGlyphSlots[i]=slots[i];
        for(int r=0;r<12;r++)ptbrGlyphRows[i][r]=rows[i*12+r];
    }
    ptbrGlyphCount=count;ptbrCurrentGlyph=-1;
}
EXPORT void ptbr_configure_codes(const uint8_t* glyphIndex,const uint8_t* width){
    if(glyphIndex)std::memcpy(ptbrCodeGlyph,glyphIndex,256);else std::memset(ptbrCodeGlyph,0,256);
    if(width)std::memcpy(ptbrCodeWidth,width,256);else std::memset(ptbrCodeWidth,0,256);
    ptbrHooksActive=false;
    for(int i=0;i<256;i++)if(ptbrCodeGlyph[i]){ptbrHooksActive=true;break;}
    ptbrTextIndexReady=false;
}
EXPORT void ptbr_configure_ranges(const uint32_t* starts,const uint32_t* lens,int count){
    if(!starts||!lens||count<0)count=0;
    if(count>kPtbrMaxRanges)count=kPtbrMaxRanges;
    int n=0;
    for(int i=0;i<count;i++){
        if(!lens[i])continue;
        ptbrRanges[n++]={starts[i]&0x1fffffu,lens[i]};
    }
    std::sort(ptbrRanges,ptbrRanges+n,[](const PtbrRange& a,const PtbrRange& b){
        return a.start==b.start?a.len>b.len:a.start<b.start;
    });
    // Merge overlapping/nested ranges so the binary lookup stays valid.
    int merged=0;
    for(int i=0;i<n;i++){
        PtbrRange r=ptbrRanges[i];
        if(merged>0){
            PtbrRange& p=ptbrRanges[merged-1];
            uint32_t pend=p.start+p.len;
            if(r.start<=pend||pend<p.start){
                uint32_t rend=r.start+r.len;
                uint32_t e2=(rend<p.start)?0xffffffffu:std::max(pend,rend);
                p.len=e2-p.start;
                continue;
            }
        }
        ptbrRanges[merged++]=r;
    }
    ptbrRangeCount=merged;
}
// Accent bytes seen outside a registered range: likely a guest copy of a
// translated string in a window/sprite buffer. The native host validates the
// surrounding bytes against the active package strings and registers a tiny
// range for the copy. Polled once per frame; addresses are deduplicated.
static uint32_t ptbrMissAddr[64]{};
static uint8_t ptbrMissByte[64]{};
static int ptbrMissCount=0;
static inline void ptbrNoteMiss(uint32_t addr,unsigned c){
    if(c>255u||!ptbrCodeGlyph[c&255u])return;
    unsigned a=addr&0x1fffffu;
    for(int i=0;i<ptbrMissCount;i++)if(ptbrMissAddr[i]==a)return;
    if(ptbrMissCount<64){ptbrMissAddr[ptbrMissCount]=a;ptbrMissByte[ptbrMissCount]=uint8_t(c);ptbrMissCount++;}
}
EXPORT int ptbr_take_misses(uint32_t* addrs,uint8_t* bytes,int cap){
    int n=ptbrMissCount<cap?ptbrMissCount:cap;
    for(int i=0;i<n;i++){addrs[i]=ptbrMissAddr[i];bytes[i]=ptbrMissByte[i];}
    ptbrMissCount=0;
    return n;
}
// All package strings (game-code bytes, NUL separated) as configured by the
// host. Window formatters copy translated names into work buffers and lay the
// text out on the first parse, before the per-frame miss registration can
// cover the copy; matching the surrounding bytes against these strings lets
// the parser/width/glyph hooks treat the copy's accent bytes correctly from
// the start.
static const uint8_t* ptbrTexts=nullptr;
static size_t ptbrTextsLen=0;
static std::vector<uint32_t> ptbrTextPos[256];
static void ptbrEnsureTextIndex(){
    if(ptbrTextIndexReady)return;
    ptbrTextIndexReady=true;
    for(auto& v:ptbrTextPos)v.clear();
    if(!ptbrTexts||!ptbrTextsLen)return;
    for(size_t i=0;i<ptbrTextsLen;i++){
        uint8_t c=ptbrTexts[i];
        if(ptbrCodeGlyph[c])ptbrTextPos[c].push_back(uint32_t(i));
    }
}
EXPORT void ptbr_configure_texts(const uint8_t* data,int len){
    if(!data||len<=0){ptbrTexts=nullptr;ptbrTextsLen=0;ptbrTextIndexReady=false;return;}
    ptbrTexts=data;ptbrTextsLen=size_t(len);ptbrTextIndexReady=false;
}
static bool ptbrKnownAccent(const uint8_t* ram,uint32_t addr,unsigned c){
    if(!ptbrTexts||!ptbrTextsLen||c>255u||!ptbrCodeGlyph[c])return false;
    ptbrEnsureTextIndex();
    const auto& positions=ptbrTextPos[c];
    if(positions.empty())return false;
    uint32_t a=addr&0x1fffffu;
    if(a<1||a+1>=0x200000)return false;
    size_t availL=std::min<size_t>(6,a);
    size_t availR=std::min<size_t>(6,size_t(0x200000-a-1));
    auto eol=[](uint8_t x){return x==0x0a||x==0x0d||x==0x07;};
    for(uint32_t p:positions){
        size_t pos=p;
        // Stay within this NUL-terminated string in the blob.
        size_t ls=pos; while(ls>0&&ptbrTexts[ls-1]!=0)ls--;
        size_t le=pos+1; while(le<ptbrTextsLen&&ptbrTexts[le]!=0)le++;
        size_t left=std::min<size_t>(6,pos-ls);
        size_t right=std::min<size_t>(6,le-pos-1);
        if(left+right<2||left>availL||right>availR)continue;
        bool ok=true;
        for(size_t k=1;k<=left&&ok;k++){
            unsigned x=ram[a-k],y=ptbrTexts[pos-k];
            if(x!=y&&!(eol(x)&&eol(y)))ok=false;
        }
        for(size_t k=1;k<=right&&ok;k++){
            unsigned x=ram[a+k],y=ptbrTexts[pos+k];
            if(x!=y&&!(eol(x)&&eol(y)))ok=false;
        }
        if(ok)return true;
    }
    return false;
}
// Cabal constructs the result at +66, before the two window handles at
// +228/+232. Translate after formatting, not in the 80-byte stack scratch
// or the short EXE literals. Keep the original name, digits and skill bytes.
static uint32_t battleStart=0,battleLength=0;
static void translateBattleResult(uint8_t* ram,uint32_t addr){
    battleLength=0;
    constexpr size_t capacity=228-66;
    addr&=0x1fffff;
    if(addr>0x200000-capacity)return;
    auto text=reinterpret_cast<char*>(ram+addr);
    auto end=static_cast<char*>(std::memchr(text,0,capacity));
    if(!end)return;
    std::string msg(text,end);
    bool done=false;
    // Accent bytes correspond to tools/build_package.py (ó, í, ê...).
    if(msg=="V\xa6\x96ry!"){msg="Vit\x1aria!";done=true;}
    else if(msg=="Def\xa8\x8e" "d`"){msg="Derrota...";done=true;}          // Defeated...
    else if(msg=="T\x9a\xf2w\x9b\xfe\xcd\x99."){msg="Essa foi por pouco.";done=true;} // That was close.
    else if(msg=="Es\xb3\xbb" "d`"){msg="Escapou...";done=true;}          // Escaped...
    if(!done){
        constexpr char earned[]="\xa8r\xa7\xf3";             // "earned "
        constexpr char party[]="\x13\xc3\x81\xf0\x11\x0a\x0d"; // " and the party\r"
        constexpr char level[]=" \x11\x31\x90 \x11\x03 ";    // " reached level "
        constexpr char stronger[]="\" g\xc2\xfd\xc4\x87\xce" "r!\r";
        constexpr char learned[]="\" \x10\xf1\x90!\r";       // '" learned!\r'
        constexpr char acquired[]="\xfa" "cqu\xe1\x90!";     // " acquired!"
        auto pos=msg.find(earned);
        if(pos!=std::string::npos){
            auto pp=msg.find(party);
            if(pp!=std::string::npos&&pp+(sizeof(party)-1)==pos){
                msg.replace(pp,(sizeof(party)-1)+(sizeof(earned)-1)," e o grupo ganharam ");
            }else{
                if(pos>=2&&msg.compare(pos-2,2," \r")==0){pos-=2;msg.erase(pos,2);}
                msg.replace(pos,sizeof(earned)-1," ganhou ");
            }
            done=true;
        }else if((pos=msg.find(level))!=std::string::npos){
            msg.replace(pos,sizeof(level)-1," chegou ao n\x19vel ");
            while((pos=msg.find(stronger,pos))!=std::string::npos)
                msg.replace(pos,sizeof(stronger)-1,"\" ficou mais forte!\r");
            while((pos=msg.find(learned,0))!=std::string::npos)
                msg.replace(pos,sizeof(learned)-1,"\" aprendida!\r");
            // CR permits wrapping inside a skill name. Force a fresh line.
            for(size_t i=1;i<msg.size();++i)
                if(msg[i-1]=='\r'&&msg[i]=='\"')msg[i-1]='\n';
            done=true;
        }else if(msg.size()>sizeof(acquired)-1&&
                 msg.compare(msg.size()-(sizeof(acquired)-1),sizeof(acquired)-1,acquired)==0){
            // "<item> acquired!" -> "Obteve: <item>!" (no gender agreement).
            msg="Obteve: "+msg.substr(0,msg.size()-(sizeof(acquired)-1))+"!";
            done=true;
        }
    }
    if(!done)return;
    if(msg.size()>=capacity)return;
    std::memcpy(text,msg.c_str(),msg.size()+1);
    battleStart=addr;battleLength=uint32_t(msg.size());
}
static inline bool ptbrInRange(uint32_t addr){
    uint32_t a=addr&0x1fffffu;
    if(a-battleStart<battleLength)return true;
    int lo=0,hi=ptbrRangeCount-1;
    while(lo<=hi){
        int mid=(lo+hi)>>1;
        uint32_t s=ptbrRanges[mid].start;
        if(a<s)hi=mid-1;
        else if(a-s<ptbrRanges[mid].len)return true;
        else lo=mid+1;
    }
    return false;
}
static inline int ptbrAccentIndex(unsigned c){
    unsigned g=ptbrCodeGlyph[c&255u];
    return g?int(g)-1:-1;
}
static int ptbrHookMask(){
    static int mask=[](){const char* s=std::getenv("LONDON_PTBR_HOOK_MASK");return s?std::atoi(s):15;}();
    return mask;
}

using U = uint32_t;
using I = int32_t;
enum Result { Running, Missing, Unknown, Syscall, Break, Address, Overflow, Limit, Stop, Host };
struct Machine {
    U r[32], hi, lo, pc, next, pending, value, bad, count;
    uint8_t ram[0x200000], scratch[1024];
    U after, dest, result, delayed, data;
    int fault;
    U heap, heapSize, hook, enabled, mask, irq, dpcr, dicr;
    U autoPad, autoTimer[4];
    uint8_t spu[0x200];
    U timer1, origin, gpu, commands, lastGP0;

    U eventId,eventSpec,eventMode,eventFunc,eventState;
    U dma[28],gpuRead,display,rangeX,rangeY;
    U cop0[32],gte[32],control[32],env[8],packet[16],used,needed;
#include "../gpu/commands.inc"
    U pad,handler,mdec,table[64];
    U spuDelay;
    uint8_t audioRam[524288];
    U card; // reserved (kept for the module ABI layout; card HLE lives in the host)
#include "../gpu/mdec.inc"
#include "../gte/transform.inc"
#include "../spu/mixer.inc"
    bool service(){
        if(pc==0xb0 && r[9]==7 && r[4]==eventId && r[5]==eventSpec){
            if(eventState==2)eventState=3;
            r[2]=1;
        }else if(pc==0xb0 && r[4]==0xf1000000 && (r[9]==9 || r[9]==11 || r[9]==13)){
            r[2]=r[9]==11?eventState==3:1;
            if(r[9]==9)eventState=0;
            else if(r[9]==13)eventState=1;
            else if(eventState==3)eventState=2;
        }else if(pc==0xb0 && r[9]==0x18){
            hook=0;
        }else if(pc==0xb0 && r[9]==0x14){
            pad=0;
        }else if(pc==0xa0 && r[9]==0x71){
            // CD-ROM host is already synchronous.
        }else
 if(pc==0xc0 && r[4]==1 && (r[9]==2 || r[9]==3)){
            handler=r[9]==2?r[5]:0;
            r[2]=0;
        }else if(pc==0xb0 && r[9]==0x15){
            pad=r[5];store(pad,4,~0u);mask|=1;r[2]=2;
        }else if(pc==0xb0 && r[9]==0x16){
            r[2]=pad?read(pad,4):~0u;
        }else
 if(pc==0xb0 && r[9]==8 && !eventState){
            eventId=r[4];eventSpec=r[5];eventMode=r[6];eventFunc=r[7];eventState=1;
            r[2]=0xf1000000;
        }else if(pc==0xb0 && r[9]==12 && r[4]==0xf1000000 && eventState){
            eventState=2;r[2]=1;
        }else if(pc==0xa0 && r[9]==0x49){
            store(0x1f801810,4,r[4]);
        }else
 if(pc==0xa0 && r[9]==0x39){
            heap=r[4]; heapSize=r[5];
        }else if(pc==0xb0 && r[9]==0x5b){
            r[2]=autoPad;autoPad=r[4];
        }else if(pc==0xc0 && r[9]==10 && r[4]<4){
            r[2]=autoTimer[r[4]];autoTimer[r[4]]=r[5];
        }else if(pc==0xb0 && r[9]==0x35 && r[4]==1){
            if((r[5]&0x1fffffff)>=0x800000 || r[6]>0x200000-(r[5]&0x1fffff))return false;
            fwrite(ram+(r[5]&0x1fffff),1,r[6],stderr);
            r[2]=r[6];
        }else if(pc==0xb0 && r[9]==0x19){
            hook=r[4];
        }else if(pc==0xa0 && r[9]==0x72){
            // No BIOS CD-ROM handler is installed in the isolated runtime.
        }else return false;
        pc=r[31];next=pc+4;return true;
    }

    void write(U reg,U v){ dest=reg; result=v; }
    void load(U reg,U v){ delayed=reg; data=v; }
    U checked(U a,U b,bool sub){
        int64_t v=int64_t(I(a))+(sub?-int64_t(I(b)):int64_t(I(b)));
        if(v>INT32_MAX || v<INT32_MIN) fault=Overflow;
        return U(v);
    }
    void muldiv(U a,U b,U op){
        if(op<26){
            uint64_t v=op==24 ? uint64_t(int64_t(I(a))*I(b)) : uint64_t(a)*b;
            hi=U(v>>32); lo=U(v);
        }else if(!b){
            hi=a; lo=op==26 && I(a)<0 ? 1u : ~0u;
        }else if(op==26){
            hi=U(int64_t(I(a))%I(b)); lo=U(int64_t(I(a))/I(b));
        }else{hi=a%b;lo=a/b;}
    }
    uint8_t* map(U a,U width){
        U p=a&0x1fffffff;
        if(!(a&(width-1)) && (a<0x20000000 || (a>=0x80000000 && a<0xc0000000))){
            if(p>=0x1f801080 && p<0x1f8010f0)return reinterpret_cast<uint8_t*>(dma)+(p-0x1f801080);
            if(p>=0x1f801c00 && p<0x1f801e00 && width==2)return spu+(p-0x1f801c00);
            if(p<0x800000) return ram+(p&0x1fffff);
            if(p>=0x1f800000 && p<0x1f800400 && a<0xa0000000) return scratch+(p-0x1f800000);
        }
        fault=Address;bad=a;return nullptr;
    }
    U read(U a,U n,bool sign=false){
        const U physical=a&0x1fffffff;
        // All memory-mapped registers this core decodes live in 0x1f8xxxxx;
        // gate the switch so ordinary RAM loads skip the compare chain.
        if((physical&0x1ff00000u)==0x1f800000u){
            switch(physical){
                case 0x1f801110:return ((count-origin)/2150)&65535;
                case 0x1f801114:return timer1;
                case 0x1f801014:return spuDelay;
                case 0x1f801824:return 0x8000ffff;
                case 0x1f801814:return gpu;
                case 0x1f801810:return gpuRead;
                case 0x1f801070:return irq;
                case 0x1f801074:return mask;
                case 0x1f8010f0:return dpcr;
                case 0x1f8010f4:return dicr;
            }
        }
        // Fast path: aligned RAM mirror (KUSEG/KSEG0/KSEG1, first 8 MB).
        // callers pass n = 1, 2 or 4 (generated loads/stores and merges).
        if(!(a&(n-1)) && (a<0x20000000u || (a>=0x80000000u && a<0xc0000000u)) &&
           physical<0x800000){
            const uint8_t* p=ram+(physical&0x1fffffu);
            U v;
            if(n==1)v=p[0];
            else if(n==2)v=U(p[0])|(U(p[1])<<8);
            else v=U(p[0])|(U(p[1])<<8)|(U(p[2])<<16)|(U(p[3])<<24);
            if(sign && n==1)return U(int8_t(v));
            if(sign && n==2)return U(int16_t(v));
            return v;
        }
        auto p=map(a,n);
        if(!p)return 0;
        U v=0;
        for(U i=0;i<n;i++)v|=U(p[i])<<(i*8);
        if(sign && n==1)return U(int8_t(v));
        if(sign && n==2)return U(int16_t(v));
        return v;
    }
    void store(U a,U n,U v){
        const U physical=a&0x1fffffff;
        if((physical&0x1ff00000u)==0x1f800000u){
            switch(physical){
                case 0x1f801114:timer1=v;origin=count;return;
                case 0x1f801800:case 0x1f801803:
                    if(v){bad=a;fault=Address;}
                    return;
                case 0x1f801014:spuDelay=v;return;
                case 0x1f8010c8:{
                    dma[18]=v;
                    if(!(v&0x1000000))return;
                    U len=(dma[17]>>16)*(dma[17]&65535);
                    if(len>0x20000){bad=a;fault=Address;return;}
                    U dest=read(0x1f801da6,2)*8;
                    for(U j=0;j<len*4;j++){
                        auto& sample=audioRam[(dest+j)&0x7ffff];
                        auto& source=ram[(dma[16]+j)&0x1fffff];
                        if(v&1)sample=source;else source=sample;
                    }
                    dma[18]&=~0x1000000;
                    if(dicr&(1u<<20))dicr|=1u<<28;
                    return;
                }
                case 0x1f801824:if(v>>31)mdec=0;return;
                case 0x1f801820:mdec=v;return;
                case 0x1f801098:decode(v);return;
                case 0x1f801088:
                    dma[2]=v;
                    if(!(v&0x1000000))return;
                    if((mdec>>29)==1){
                        cursor=dma[0];remaining=(mdec&65535)*2;
                        dma[2]&=~0x1000000;
                    }else if(((mdec>>29)==2 || (mdec>>29)==3) && dma[1]==0x10020){
                        for(U j=0;j<32;j++)table[(mdec>>29)==2?j:j+32]=read((dma[0]+4*j)&0x1ffffc,4);
                        dma[2]&=~0x1000000;
                    }else{fault=Address;bad=a;}
                    return;
                case 0x1f801810:gp0(v);return;
                case 0x1f8010a8:transfer(v);return;
                case 0x1f8010e8:
                    dma[26]=v;
                    if(v==0x11000002){
                        U a=dma[24]&0x1ffffc, length=dma[25]&65535;
                        if(!length)length=65536;
                        while(length--){
                            U prior=(a-4)&0x1ffffc;
                            store(a,4,length?prior:0xffffff);
                            a=prior;
                        }
                        dma[24]=a;dma[26]=2;
                    }else if(v&0x1000000){bad=a;fault=Address;}
                    return;
                case 0x1f801814:
                    switch(v>>24){
                        case 0:gpu=0x14802000;break;
                        case 1:break;
                        case 2:gpu&=~(1u<<24);break;
                        case 3:gpu=(gpu&~(1u<<23))|((v&1)<<23);break;
                        case 4:gpu=(gpu&~(3u<<29))|((v&3)<<29);break;
                        case 5:display=v&0x7ffff;break;
                        case 6:rangeX=v&0xffffff;break;
                        case 7:rangeY=v&0xfffff;break;
                        case 16:
                            if((v&15)==7)gpuRead=2;
                            else if((v&15)>=2 && (v&15)<=5)gpuRead=env[v&7];
                            else {fault=Address;bad=a;}
                            break;
                        case 8:gpu=(gpu&~0x7f0000)|((v&63)<<17)|((v&64)<<10);break;
                        default:fault=Address;bad=a;break;
                    }
                    return;
                case 0x1f801070:irq&=v;return;
                case 0x1f801074:mask=v&0x7ff;return;
                case 0x1f8010f0:dpcr=v;return;
                case 0x1f8010f4:dicr=(dicr&~v&0x7f000000)|(v&0xffffff);return;
            }
            if(n==2 && physical>=0x1f801d88 && physical<=0x1f801d8e && !(physical&1))
                key(physical&0x1ff,v);
        }
        // Fast path: aligned RAM mirror (callers pass n = 1, 2 or 4).
        // debugSurvival watches specific combatant records, so keep those on
        // the generic path.
        if(!(debugSurvival && n==2 && physical>=0xb5ade && physical<=0xb5c6e) &&
           !(a&(n-1)) && (a<0x20000000u || (a>=0x80000000u && a<0xc0000000u)) &&
           physical<0x800000){
            uint8_t* p=ram+(physical&0x1fffffu);
            if(n==1)p[0]=uint8_t(v);
            else if(n==2){p[0]=uint8_t(v);p[1]=uint8_t(v>>8);}
            else{p[0]=uint8_t(v);p[1]=uint8_t(v>>8);p[2]=uint8_t(v>>16);p[3]=uint8_t(v>>24);}
            return;
        }
        auto p=map(a,n);
        // Active combatants are 200 bytes apart. Only the first three
        // records are party members. Preserve empty slots and KO state.
        if(debugSurvival && n==2 && p && physical>=0xb5ade && physical<=0xb5c6e &&
           (physical-0xb5ade)%200==0 && int16_t(v)<=0){
            U slot=(physical-0xb5ade)/200;
            if(ram[0xab2f8+40*slot]<4 && int16_t(p[0]|(p[1]<<8))>0 &&
               pc!=0x80016bc8u && pc!=0x80016c38u && pc!=0x8001ed4cu)v=1;
        }
        if(p)for(U i=0;i<n;i++)p[i]=uint8_t(v>>(8*i));
    }
    void merge(U a,U t,U op){
        U shift=(a&3)*8, word=read(a&~3u,4);
        if(fault)return;
        U v=(pending==t && t)?value:r[t];
        if(op==34)load(t,(v&~(~0u<<(24-shift)))|(word<<(24-shift)));
        if(op==38)load(t,(v&~(~0u>>shift))|(word>>shift));
        if(op==42)store(a&~3u,4,(word&~(~0u>>(24-shift)))|(r[t]>>(24-shift)));
        if(op==46)store(a&~3u,4,(word&~(~0u<<shift))|(r[t]<<shift));
    }
#include "program.inc"
    // Pages (pc>>10 & 1023) that contain the rare PCs handled outside the
    // generic step() path. A single table lookup replaces ~30 compares per
    // guest instruction; collisions only send an instruction through the
    // slow path, never change behaviour.
    struct SpecialPages {
        unsigned char t[1024]{};
        SpecialPages(){
            static const U pcs[]={
                0x80021eb4u,0x800220acu,0x800221d0u,0x800222f0u,0x80039510u,
                0x13b2e4u,0x13b064u,0x80039278u,0x8003932cu,
                0x8002d5e4u,0x8002d744u,0x80014cb0u,
                0x8007b0ccu,0x8070b2c8u,0x8070b2b4u,0x8070b350u,
                0x8007e91cu,0x8007e8a4u,0x8007e890u,
                0x80090d24u,0x80090db8u,0x80090e5cu,
                0x8070714cu,0x80701040u,0x8007b498u,0x80706c20u,0x80708c80u,
                0x80706edcu,0x80709c90u,0x80709d90u,
                0x8007b1dcu,0x8007d23cu,0x8007b5d4u,
                0x8007b430u,0x8007e1dcu,0x8007e2dcu,
                0x80022608u,0x80032568u,
            };
            for(U p:pcs)t[(p>>10)&1023u]=1;
            t[0]=1; // pc<0x100 service() path
        }
    };
    static const SpecialPages& specialPages(){static const SpecialPages sp;return sp;}
    int run(U budget,U stop){
        if(pending>=32)return Address;
        r[0]=0;
        unsigned char spec[1024];
        std::memcpy(spec,specialPages().t,sizeof spec);
        spec[(stop>>10)&1023u]=1;
        if(battleHoldAudio)spec[(0x800826fcu>>10)&1023u]=1;
        const U bonus=xpBonus,enc=encounterMode;
        while(budget--){
            const U slot=(pc>>10)&1023u;
            const bool special=spec[slot]!=0;
            if(special){
            if(battleHoldAudio && pc==0x800826fcu){
                // Subtick battle frame: skip the game's per-vblank audio/sound
                // update (music driver, sequencer and voice mix) so the audio
                // clock stays at 1x. Game logic in this frame runs normally.
                pc=r[31];next=pc+4;continue;
            }
            if(ptbrHooksActive){
                // Main battle result tail plus the three standalone result
                // functions (defeated / escaped / close call) after their
                // strcpy into the character result buffer.
                if(pc==0x80021eb4u||pc==0x800220acu||pc==0x800221d0u||pc==0x800222f0u)
                    translateBattleResult(ram,r[16]);
                // The sprite pass measures the text again on subsequent frames.
                if(pc==0x80039510u&&r[4]<20&&battleLength&&
                   (read(0xd7688+24*r[4],4)&0x1fffff)==battleStart)battleLength=0;
                // 1) Parser-special bytes used as accent codes are treated as
                // normal glyph bytes ONLY inside translated text ranges.
                const int hm=ptbrHookMask();
                if((hm&1)&&pc==0x13b2e4u){
                    // After the overlay parser saved its registers/state and found
                    // state==0, a reserved parser-special byte is returned through
                    // the normal handler epilogue (0x13b3c8) as a plain glyph char.
                    unsigned c=r[3]&0xffu;
                    bool inRange=ptbrInRange(r[16]);
                    bool specialChar=(c==0x05||c==0x06||(c>=0x16&&c<=0x1b));
                    if(ptbrCodeGlyph[c]&&specialChar&&
                       (inRange||ptbrKnownAccent(ram,r[16],c))){
                        pc=0x13b3c8u; next=0x13b3ccu; continue;
                    }
                    if(ptbrCodeGlyph[c]&&specialChar)ptbrNoteMiss(r[16],c);
                }else if((hm&2)&&pc==0x13b064u){
                    // 2) Shared overlay char-width probe (renderer and sprite/display
                    // callers share this PC): inside a registered PT text range (or a
                    // recognized copy of a package string) an accent byte contributes
                    // its base-letter width. Jump via t1 so each caller keeps its own
                    // stack frame/return path.
                    unsigned c=ram[r[16]&0x1fffffu];
                    bool inRange=ptbrInRange(r[16]);
                    bool known=inRange||ptbrKnownAccent(ram,r[16],c);
                    if(known&&ptbrCodeGlyph[c]&&ptbrCodeWidth[c]){
                        unsigned width=ptbrCodeWidth[c];
                        if(inRange&&(r[16]&0x1fffffu)-battleStart<battleLength){
                            if(c==0x19)width=4;
                            if(c==0x1a||c=='@'||c=='#')width=7;
                        }
                        r[17]+=width;
                        unsigned target=r[9];
                        pc=target; next=target+4u; continue;
                    }
                    if(!inRange&&ptbrCodeGlyph[c])ptbrNoteMiss(r[16],c);
                }else if((hm&4)&&pc==0x80039278u){
                    // 3) Glyph lookup result: accent char -> virtual glyph slot.
                    unsigned c=ram[r[16]&0x1fffffu];
                    if(ptbrInRange(r[16])||ptbrKnownAccent(ram,r[16],c)){
                        int g=ptbrAccentIndex(c);
                        ptbrCurrentGlyph=g;
                        if(g>=0 && g<ptbrGlyphCount)r[2]=ptbrGlyphSlots[g];
                    }else{
                        ptbrCurrentGlyph=-1;
                        if(ptbrCodeGlyph[c])ptbrNoteMiss(r[16],c);
                    }
                }else if((hm&8)&&pc==0x8003932cu && ptbrCurrentGlyph>=0){
                    // 4) Glyph row fetch: emit pack row bits (inverted: 0=ink).
                    unsigned row=r[8]&15u;
                    if(row<12 && ptbrCurrentGlyph<ptbrGlyphCount){
                        unsigned bits=(~unsigned(ptbrGlyphRows[ptbrCurrentGlyph][row]))&0xFFFu;
                        r[4]=bits<<12;
                        pc=0x80039330u; next=0x80039334u; continue;
                    }
                }
            }
            if(pc==stop)return Stop;
            // Area load/warp routine and battle-end return to field.
            if(pc==0x8002d5e4u||pc==0x8002d744u)gameEvents|=1u;
            else if(pc==0x80014cb0u)gameEvents|=2u;
            if(((dicr&(1u<<28)) || ((dicr&(1u<<25)) && I(count-completion)>=0)) && enabled && (mask&8))return 10;
            // SDK attempts to patch C0 ROM service code. No guest kernel in HLE.
            switch(pc){
                case 0x8007b0cc: case 0x8070b2c8: case 0x8070b2b4: case 0x8070b350:
                case 0x8007e91c: case 0x8007e8a4: case 0x8007e890:
                case 0x80090d24: case 0x80090db8: case 0x80090e5c:
                    pc=r[31];next=pc+4;continue;
            }
            switch(pc){
                case 0x8070714c: case 0x80701040: case 0x8007b498: case 0x80706c20: case 0x80708c80:
                case 0x80706edc: case 0x80709c90: case 0x80709d90:
                case 0x8007b1dc: case 0x8007d23c: case 0x8007b5d4:
                case 0x8007b430: case 0x8007e1dc: case 0x8007e2dc:
                    return Host;
            }
            if(pc<0x100 && service())continue;
            }else{
                if((dicr&0x12000000u) && enabled && (mask&8) &&
                   ((dicr&(1u<<28)) || I(count-completion)>=0))return 10;
            }
            after=next+4; dest=delayed=0; fault=0;
            int status=step();
            // SLPS-01787 and Cabal 1.2.2 share these two instructions.
            if(special && (bonus||enc)){
                if(bonus && pc==0x80022608u && dest==3 && r[6]<=0x7fff){
                    // Apply only to the positive award, before the level check.
                    // Update the award register too so the victory message and
                    // the stored result show the boosted amount.
                    const U extra=(r[6]*bonus+1)/2;
                    result+=extra;
                    r[6]+=extra;
                }else if(enc && pc==0x80032568u && dest==2){
                    // Random field check only. The original roll is random % 101.
                    // Keep alternate buckets of 101 without advancing the RNG.
                    const U random=(r[4]>>16)|(r[5]<<16);
                    if(enc==2 || ((random/101u)&1u))result=1;
                }
            }
            if(status){
                if(status==Syscall && (r[4]==1 || r[4]==2)){
                    if(r[4]==1)write(2,enabled);
                    enabled=r[4]==2;
                }else return status;
            }
            if(pending)r[pending]=value;
            if(dest)r[dest]=result;
            pending=delayed;value=data;pc=next;next=after;count++;
        }
        return Limit;
    }
};
EXPORT int execute(Machine* cpu,U budget,U stop){return cpu->run(budget,stop);}
EXPORT U machine_size(){return sizeof(Machine);}

EXPORT void rgb(Machine* m,uint8_t* output){
    U origin=m->display;
    for(U y=0;y<240;y++)for(U x=0;x<320;x++){
        U c=m->vram[((((origin>>10)+y)&511)*1024)+((origin+x)&1023)];
        for(U k=0;k<15;k+=5)*output++=uint8_t(((c>>k)&31)*255/31);
    }

}

EXPORT void audio_frame(Machine* m,int16_t* samples){m->mix(samples,735);}

#include "../gpu/panorama.inc"
