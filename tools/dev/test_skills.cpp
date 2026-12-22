// Test: stage the English skill/monster DAT tables in disposable RAM on a
// booted scene and confirm host.cpp replaces every field with the pt-BR bytes
// from the "skills" package variant.
#define main london_main
#include "../../host.cpp"
#undef main
#include <cstdio>
#include <cstring>
int main(){
    smoke=true; setup(); requested=portuguese=true;
    auto g=std::make_unique<Game>(true);
    auto& m=g->cpu; auto ram=m.ram;
    std::vector<B> frame(230400); std::array<short,1470> pcm{};
    for(int i=0;i<1400;i++){
        U keys=(50<=i&&i<55)?0x800:(80<=i&&i<83)?0x4000:((100<=i&&i<105)||(i>190&&i%30<4))?32:0;
        g->tick(keys,frame.data(),pcm.data());
    }
    patchPtFont(*g);
    auto& files=module(true).files;
    constexpr U base=0x1c0000, limit=0x200000;
    int failures=0, patched=0;
    for(const char* name:{"BTL/D/W_AIB.DAT","BTL/D/W_HRN.DAT","BTL/D/W_MONS.DAT",
                          "BTL/D/W_SHJ.DAT","BTL/D/W_SRT.DAT","BTL/D/MONS.DAT"}){
        auto it=files.find(name);
        if(it==files.end()){fprintf(stderr,"missing file %s\n",name);failures++;continue;}
        auto& fd=*it;
        U lba=fd.at(0).get<U>(), fileBytes=fd.at(1).get<U>();
        auto data=module(true).read(lba,(fileBytes+2047)/2048);
        if(base+data.size()>limit){fprintf(stderr,"no room for %s\n",name);failures++;continue;}
        memset(ram+base,0,data.size());
        memcpy(ram+base,data.data(),data.size());
        g->ptDirty=true;
        patchEnglishDialogue(*g);
        int here=0;
        for(const auto& e:ptPkg.itemEntries){
            if(e.file!=name)continue;
            if(e.off+e.width>limit)continue;
            const B* p=ram+base+e.off;
            if(memcmp(p,e.pt.data(),e.pt.size())==0&&p[e.pt.size()]==0){
                here++;patched++;
            }else{
                fprintf(stderr,"unpatched %s @%zu en=%02x.. pt=%02x\n",
                        name,e.off,p[0],e.pt.empty()?0:e.pt[0]);
                failures++;
            }
        }
        fprintf(stderr,"%s slots=%d\n",name,here);
        memset(ram+base,0,data.size());
        g->ptDirty=true;
    }
    // The battle engine copies individual 210-byte W_* records (without the
    // table header) into its runtime skill area and builds the weapon-skill
    // menu from those copies; patchEnglishDialogue must translate them even
    // when no whole table and no dirty scan is involved.
    {
        int recordsChecked=0, recordsPatched=0;
        constexpr U slot=0xB2000;
        for(const char* name:{"BTL/D/W_AIB.DAT","BTL/D/W_HRN.DAT","BTL/D/W_MONS.DAT",
                              "BTL/D/W_SHJ.DAT","BTL/D/W_SRT.DAT"}){
            auto it=files.find(name);
            if(it==files.end()){fprintf(stderr,"missing file %s\n",name);failures++;continue;}
            auto& fd=*it;
            U lba=fd.at(0).get<U>(), fileBytes=fd.at(1).get<U>();
            auto data=module(true).read(lba,(fileBytes+2047)/2048);
            for(size_t off=210;off+210<=fileBytes;off+=210){
                bool hasEntry=false;
                for(const auto& e:ptPkg.itemEntries)
                    if(e.file==name&&e.off>=off&&e.off<off+210){hasEntry=true;break;}
                if(!hasEntry)continue;
                memset(ram+slot,0,210);
                memcpy(ram+slot,data.data()+off,210);
                g->ptDirty=false;
                patchEnglishDialogue(*g);
                bool ok=true;
                for(const auto& e:ptPkg.itemEntries){
                    if(e.file!=name||e.off<off||e.off>=off+210)continue;
                    size_t local=e.off-off;
                    if(memcmp(ram+slot+local,e.pt.data(),e.pt.size())!=0||
                       ram[slot+local+e.pt.size()]!=0) ok=false;
                }
                for(size_t k=0;k<210;k++){
                    bool field=false;
                    for(const auto& e:ptPkg.itemEntries){
                        if(e.file!=name||e.off<off||e.off>=off+210)continue;
                        size_t local=e.off-off;
                        if(k>=local&&k<local+size_t(e.width)){field=true;break;}
                    }
                    if(!field&&ram[slot+k]!=B(data[off+k])){ok=false;break;}
                }
                recordsChecked++;
                if(ok)recordsPatched++;
                else{fprintf(stderr,"record copy unpatched %s @%zu\n",name,off);failures++;}
                memset(ram+slot,0,210);
            }
        }
        fprintf(stderr,"record copies patched=%d/%d\n",recordsPatched,recordsChecked);
        if(recordsChecked==0)failures++;
    }
    auto expect=[&](const char* file,U off,const char* text){
        for(const auto& e:ptPkg.itemEntries){
            if(e.file!=file||e.off!=off)continue;
            S enc; require(ptEncode(text,enc),"expected");
            if(e.pt.size()!=enc.size()||memcmp(e.pt.data(),enc.data(),enc.size())!=0){
                fprintf(stderr,"unexpected %s @%zu: %s\n",file,off,text);failures++;
            }else fprintf(stderr,"ok %s @%zu %s\n",file,off,text);
            return;
        }
        fprintf(stderr,"missing entry %s @%zu\n",file,off);failures++;
    };
    expect("BTL/D/W_AIB.DAT",210,"Briga de Rua");
    expect("BTL/D/W_HRN.DAT",10080,"Incentivar");
    expect("BTL/D/W_MONS.DAT",21230,"Mantaman: golpe especial que drena SP.");
    expect("BTL/D/W_MONS.DAT",32130,"Bônus de Ataque 3");
    expect("BTL/D/MONS.DAT",84,"Gato-Sabre");
    expect("BTL/D/W_SRT.DAT",210,"Tiro Curto");
    fprintf(stderr,"DAT slots patched=%d failures=%d total=%zu\n",patched,failures,ptPkg.itemEntries.size());
    return failures;
}
