// Private build tool for the verified SLPS-01787 image and Cabal 1.2.2.
#include "json.hpp"
#include "picosha2.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <array>
#include <vector>
#include <set>
#include <map>
#include <cstring>
#include <bit>
using namespace std;
namespace fs=std::filesystem;
using U=uint32_t;
using S=string;
using J=nlohmann::json;
using Bytes=vector<unsigned char>;
static void (*stageHook)(float,const char*)=nullptr;
static void stage(float fraction,const char* code){if(stageHook)stageHook(fraction,code);}
static void check(bool ok,const S& what){if(!ok)throw runtime_error(what);}
static S pathUtf8(const fs::path& path){auto u=path.u8string();return S((const char*)u.data(),u.size());}
static Bytes readInput(fs::path path,size_t size,const S& expected){
    check(fs::file_size(path)==size,"Unexpected size: "+pathUtf8(path));
    Bytes b(size);
    ifstream f(path,ios::binary);
    check(bool(f.read((char*)b.data(),b.size()))&&picosha2::hash256_hex_string(b)==expected,"SHA-256 mismatch: "+pathUtf8(path));
    return b;
}
static void save(fs::path path,const void* data,size_t n){
    fs::create_directories(path.parent_path());
    ofstream out(path,ios::binary);
    out.write((const char*)data,n);out.close();
    check(bool(out),"Write failed: "+pathUtf8(path));
}
static U word(const unsigned char* p){
    return U(p[0])|U(p[1])<<8|U(p[2])<<16|U(p[3])<<24;
}
struct Stream {
    const Bytes& data;
    size_t i,end;
    U byte(){ check(i<end,"Truncated patch"); return data[i++]; }
    U number(){ U v=0,b;do{b=byte();v=v*128+(b&127);}while(b>=128);return v; }
    Stream take(U n){check(n<=end-i,"Patch bounds");i+=n;return {data,i-n,i};}
};
// Only the exact prevalidated patch is accepted. RFC 3284 default table.
static Bytes translate(const Bytes& src,const Bytes& patch){
    using Op=pair<int,U>;
    vector<vector<Op>> table{{{-2,0}}};
    for(U i=0;i<=17;++i)table.push_back({{-1,i}});
    for(int m=0;m<9;++m)for(U i=3;i<=18;++i)table.push_back({{m,i==3?0:i}});
    for(int m=0;m<9;++m)for(U a=1;a<=4;++a)
        for(U i=4;i<=(m<6?6:4);++i)table.push_back({{-1,a},{m,i}});
    for(int m=0;m<9;++m)table.push_back({{m,4},{-1,1}});
    stage(0.0f,"translate");
    Stream f{patch,5,patch.size()};
    f.take(f.number());
    Bytes out;out.reserve(src.size());
    while(f.i<f.end){
        auto flag=f.byte();check(flag==4||flag==5,"Patch flags");
        U len=0,off=0;
        if(flag==5){len=f.number();off=f.number();}
        auto window=f.take(f.number());
        U size=window.number();
        check(window.byte()==0&&size<=src.size()-out.size(),"Window size");
        U n=window.number(),p=window.number(),q=window.number();
        window.take(4); // Final image is independently verified by SHA-256.
        auto data=window.take(n),ops=window.take(p),addr=window.take(q);
        U nearCache[4]{},same[768]{},idx=0;
        auto start=out.size();
        while(ops.i<ops.end){
            for(auto [mode,count]:table.at(ops.byte())){
                if(!count)count=ops.number();
                check(out.size()-start+count<=size,"Copy bounds");
                if(mode==-2)out.insert(out.end(),count,data.byte());
                else if(mode==-1){while(count--)out.push_back(data.byte());}
                else{
                    U pos=mode>=6?same[(mode-6)*256+addr.byte()]:addr.number();
                    if(mode==1)pos=len+U(out.size()-start)-pos;
                    if(mode>=2&&mode<6)pos+=nearCache[mode-2];
                    nearCache[idx++%4]=pos;same[pos%768]=pos;
                    if(pos<len){
                        check(size_t(off)+pos+count<=src.size(),"Source range");
                        out.insert(out.end(),src.begin()+off+pos,src.begin()+off+pos+count);
                    }else{
                        size_t at=start+pos-len;
                        while(count--){auto v=out.at(at++);out.push_back(v);}
                    }
                }
            }
        }
        check(out.size()-start==size,"Incomplete translation");
        stage(float(f.i)/float(f.end),"translate");
    }
    stage(1.0f,"translate");
    return out;
}
static S emit(U pc,U w){
    U op=w>>26,s=w>>21&31,t=w>>16&31,d=w>>11&31,h=w>>6&31,f=w&63;
    int imm=int16_t(w);
    S a="r["+to_string(s)+"]",b="r["+to_string(t)+"]",v=to_string(U(imm))+"u";
    S ptr=a+"+"+v,T=to_string(t),D=to_string(d),H=to_string(h);
    auto put=[](U dest,S val){return "write("+to_string(dest)+","+val+");";};
    if(!w)return "";
    if(op==2||op==3)return "after="+to_string(((pc+4)&0xf0000000)|((w&0x3ffffff)<<2))+"u;"+(op==3?put(31,to_string(pc+8)):"");
    if(op>=1&&op<=7){
        if(op==1&&t!=0&&t!=1&&t!=16&&t!=17)return "return Unknown;";
        S cond=op==1?"I("+a+")"+(t&1?">=0":"<0"):op==4?a+"=="+b:op==5?a+"!="+b:"I("+a+")"+(op==6?"<=0":">0");
        return "if("+cond+") after="+to_string(pc+4+imm*4)+"u;"+(op==1&&t>=16?put(31,to_string(pc+8)):"");
    }
    if(!op){
        switch(f){
        case 8:case 9:return "after="+a+";"+(f==9?put(d,to_string(pc+8)):"");
        case 12:return "return Syscall;";
        case 13:return "return Break;";
        case 24:case 25:case 26:case 27:return "muldiv("+a+","+b+","+to_string(f)+");";
        case 17:case 19:return (f==17?"hi=":"lo=")+a+";";
        case 0:return put(d,b+"<<"+H);
        case 2:return put(d,b+">>"+H);
        case 3:return put(d,"I("+b+")>>"+H);
        case 4:return put(d,b+"<<("+a+"&31)");
        case 6:return put(d,b+">>("+a+"&31)");
        case 7:return put(d,"I("+b+")>>("+a+"&31)");
        case 16:case 18:return put(d,f==16?"hi":"lo");
        case 32:case 34:return put(d,"checked("+a+","+b+","+(f==32?"false":"true")+")");
        case 33:return put(d,a+"+"+b);
        case 35:return put(d,a+"-"+b);
        case 36:return put(d,a+"&"+b);
        case 37:return put(d,a+"|"+b);
        case 38:return put(d,a+"^"+b);
        case 39:return put(d,"~("+a+"|"+b+")");
        case 42:return put(d,"I("+a+")<I("+b+")");
        case 43:return put(d,a+"<"+b);
        }
    }
    if(op>=8&&op<=15){
        S j=to_string(w&65535);
        S expr[]={"checked("+a+","+v+",false)",ptr,"I("+a+")<"+to_string(imm),a+"<"+v,a+"&"+j,a+"|"+j,a+"^"+j,to_string(w<<16)+"u"};
        return put(t,expr[op-8]);
    }
    if(w==0x4a486012||w==0x4a280030||w==0x4a180001)return "transform("+to_string(w)+"u);";
    if((op==16||op==18)&&s<=6&&!(s&1)){
        S bank=op==16?"cop0":s&2?"control":"gte";
        if(bank=="gte"&&s==4&&d==30)return "gte[30]="+b+";gte[31]=std::countl_zero(I("+b+")<0?~"+b+":"+b+");";
        if(bank=="gte"&&s==4&&d==31)return "";
        S reg=bank+"["+D+"]";
        return s<4?"load("+T+","+reg+");":reg+"="+b+";";
    }
    if(op==50)return "gte["+T+"]=read("+ptr+",4);";
    if(op==58)return "store("+ptr+",4,gte["+T+"]);";
    if(op==34||op==38||op==42||op==46)return "merge("+ptr+","+T+","+to_string(op)+");";
    if(op>=32&&op<=37)return "load("+T+",read("+ptr+","+to_string(1u<<min(2u,op&3))+","+(op<35?"1":"0")+"));";
    if(op==40||op==41||op==43)return "store("+ptr+","+to_string(1u<<min(2u,op&3))+","+b+");";
    return "return Unknown;";
}
using Code=map<U,U>;
static void analyze(Code& result,const Bytes& exe,const Code& overlay){
    U base=word(&exe.at(24)),size=word(&exe.at(28)),entry=word(&exe.at(16));
    check(size<=exe.size()-2048,"Invalid EXE");
    auto read=[&](U offset){return word(&exe.at(2048+offset));};
    auto scan=[&](U origin,vector<U> pending){
        set<U> seen;
        while(!pending.empty()){
            U pc=pending.back();pending.pop_back();
            if(pc-origin>=size||pc%4||!seen.insert(pc).second)continue;
            U w=read(pc-origin),op=w>>26,fn=w&63;
            // Immediate shifts reserve rs. Do not follow embedded data as SLL.
            if(op==0 && fn==0 && (w>>21&31)!=0)continue;
            result[pc]=w;
            if(op==2||op==3){
                pending.push_back(((pc+4)&0xf0000000)|((w&0x3ffffff)<<2));
                if(op==3)pending.push_back(pc+8);
            }else if(!op&&(fn==8||fn==9)){
                if(fn==9)pending.push_back(pc+8);
            }else if(op==1||(op>=4&&op<=7)||(op>=16&&op<=18&&(w>>21&31)==8)){
                pending.push_back(pc+4+4*int16_t(w));
                if(op!=4||(w>>21&31)!=(w>>16&31))pending.push_back(pc+8);
            }else{
                if(op||fn!=13)pending.push_back(pc+4);
                continue;
            }
            if(pc+4-origin<size)result[pc+4]=read(pc+4-origin);
        }
        return seen;
    };
    auto initial=scan(base,{entry});
    check(!initial.empty(),"Entry point");
    vector<U> roots{entry};
    auto add=[&](U p){if(p>=*initial.begin()&&p<=*initial.rbegin()&&p%4==0)roots.push_back(p);};
    auto pairAddress=[&](U a,U b){
        if(a>>26==15&&((b>>26)==9||(b>>26)==13)&&(b>>21&31)==(a>>16&31))
            add((a<<16)+(b>>26==9?int(int16_t(b)):int(b&65535)));
    };
    for(U i=0;i<size;i+=4){
        U a=read(i);add(a);
        if(a>>26==15)for(U j=i+4;j<size&&j<=i+20;j+=4)pairAddress(a,read(j));
    }
    for(U x:{0x80088c1cu,0x80027788u,0x8070bda8u,0x8007f374u,0x8070c03cu,0x8070be14u,0x8007f608u,0x8007f3e0u})add(x);
    if(!overlay.empty()&&base==0x80010000){
        for(auto [pc,w]:overlay){
            if(w>>26==2||w>>26==3)add(0x80000000|((w&0x3ffffff)<<2));
            if(overlay.contains(pc+4))pairAddress(w,overlay.at(pc+4));
        }
        scan(base&0x1fffff,{0x37898});
        roots.push_back(0x80037898);
    }
    scan(base,roots);
}
static void generate(const Code& code,fs::path dest){
    ofstream out(dest);
    set<U> pages;
    size_t done=0,total=code.size()?code.size():1;
    stage(0.80f,"source");
    for(auto [pc,w]:code){
        if((++done%4000)==0)stage(0.80f+0.19f*float(done)/float(total),"source");
        if(pages.insert(pc>>10).second){
            if(pages.size()>1)out<<"default:return Missing;}return fault;}\n";
            out<<"int page"<<(pc>>10)<<"() {switch(pc) {\n";
        }
        out<<"case "<<pc<<"u: "<<emit(pc,w)<<" break;\n";
    }
    out<<"default:return Missing;}return fault;}\nint step(){switch(pc>>10){\n";
    for(U page:pages)out<<"case "<<page<<":return page"<<page<<"();\n";
    out<<"default:return Missing;}}\n";out.close();
    check(bool(out),"Code output");
    cout<<code.size()<<" translated locations in "<<dest<<endl;
}
static void prepare(const Bytes& raw,fs::path root,bool en){
    check(raw.size()==273721056,"Wrong disc length");
    Bytes iso;iso.reserve(116378*2048);
    stage(0.0f,"iso");
    for(size_t pos=24;pos<raw.size();pos+=2352){
        iso.insert(iso.end(),raw.begin()+pos,raw.begin()+pos+2048);
        if(((pos-24)/2352)%4096==0)stage(0.05f+0.30f*float(pos-24)/float(raw.size()),"iso");
    }
    stage(0.36f,"hash");
    const char* expected=en?"c549b8e0f509eb72b8f341777c68a31a0b75067d1f2bb8af2518279ae18d03e3":"69618b95c3cf4d0fbdb4dc0d153566e50a5984873722c04cdbdb50d2b4d9146c";
    check(picosha2::hash256_hex_string(iso)==expected,"Unexpected ISO");
    stage(0.46f,"save");
    auto dir=root/"generated";
    if(en)dir/="english";
    save(en?dir/"disc.iso":root/"original.iso",iso.data(),iso.size());
    stage(0.54f,"manifest");
    J files=J::object();
    // The entire ISO is authenticated before traversing the directory records.
    auto visit=[&](auto&& self,size_t record,S prefix)->void{
        U sector=word(&iso.at(record+2)),size=word(&iso.at(record+10));
        if(!(iso.at(record+25)&2)){files[prefix]={sector,size};return;}
        for(size_t i=0;i<size;){
            size_t item=sector*2048+i;
            U n=iso.at(item);
            if(!n){i+=2048-i%2048;continue;}
            S name((const char*)&iso.at(item+33),iso.at(item+32));
            if(name.ends_with(";1"))name.resize(name.size()-2);
            if(name.size()!=1||name[0]>1)self(self,item,prefix.empty()?name:prefix+"/"+name);
            i+=n;
        }
    };
    visit(visit,16*2048+156,"");
    S manifest=J{{"files",files},{"sha256",expected}}.dump();
    save(dir/"disc.json",manifest.data(),manifest.size());
    stage(0.60f,"analyze");
    auto extract=[&](const S& name){
        auto item=files.at(name);
        auto start=iso.begin()+item[0].get<U>()*2048;
        return Bytes(start,start+item[1].get<U>());
    };
    Code code,overlay;
    if(en){
        auto font=extract("FONT/FNT.");
        for(auto [start,end]:vector<pair<U,U>>{{0x13a800,0x13a864},{0x13b000,0x13b498},{0x13c150,0x13c230}})
            for(U pc=start;pc<end;pc+=4)overlay[pc]=word(&font.at(pc-0x133e20));
        for(auto [pc,w]:overlay)code[pc]=code[pc|0x80000000]=w;
    }
    analyze(code,extract("SLPS_017.87"),{});
    auto exe=extract("SEIRE.EXE");
    save(dir/(picosha2::hash256_hex_string(exe)+".exe"),exe.data(),exe.size());
    analyze(code,exe,overlay);
    stage(0.78f,"source");
    generate(code,dir/"program.inc");
    stage(1.0f,"done");
}
#ifndef LONDON_PORTABLE
int main(int argc,char** argv){
    try{
        check(argc==4,"Usage: LondonPrepare Japan.bin english.xdelta output-directory");
        auto bin=readInput(argv[1],273721056,"c0924299959a03393bab8d0aa986456135a098d9b3a402ba8a9347cdcc1eab5f");
        auto patch=readInput(argv[2],39704524,"331a2f5686ad5cfce10dd5c5f2ad4ab718b9a0d3d9719a9e13e4e8af8f617b4d");
        prepare(bin,argv[3],false);
        prepare(translate(bin,patch),argv[3],true);
    }catch(const exception& e){cerr<<e.what()<<endl;return 1;}
}
#endif
