// Private probe: render every battle result window (main and standalone
// branches) on a booted scene, 320x240 RGB frames for visual review.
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
    fprintf(stderr,"boot+font ok\n");
    auto saved=std::make_unique<Game>(*g);
    int failures=0;
    auto hex=[](const B* p,int n){S s;char b[8];for(int i=0;i<n;i++){snprintf(b,sizeof(b),"%02x",p[i]);s+=b;}return s;};
    auto setupRec=[&](S name,bool party,bool withSkill){
        constexpr U base=0x801e0000, sk=0x801e0200;
        auto p=m.at(base,256); memset(p,0,256); put(p+4,6); put(p+28,4);
        strcpy((char*)ram+0xb5ac0,name.c_str()); put(ram+0xb5ac0+220,65535);
        if(withSkill){
            put(p+30,2); S enc; require(ptEncode("Tiro à Distância",enc),"skill");
            put(ram+0xb5ac0+184,1); put(ram+0xb5ac0+188,sk);
            auto s=m.at(sk,210); memset(s,0,210); strcpy((char*)s,enc.c_str()); s[84]=2;
        }
        if(party){
            memset(ram+0xb5ac0+200,0,200);
            memcpy(ram+0xb5ac0+200,ram+0xb5ac0,200);
            S e2; require(ptEncode("Ana",e2),"ana"); memset(ram+0xb5ac0+200,0,8); strcpy((char*)ram+0xb5ac0+200,e2.c_str());
            put(ram+0xb5ac0+200+184,1); put(ram+0xb5ac0+200+188,sk);
            memcpy(ram+0xb5ac0+400,ram+0xb5ac0,200);
        }
        m.r[17]=base; m.r[29]=0x801ff000; m.pending=0;
        return p;
    };
    auto writeFrame=[&](S name){
        S p=root/(name+".rgb");
        std::ofstream(p,std::ios::binary).write((char*)frame.data(),frame.size());
    };
    auto render=[&](S label,S name,bool party,bool withSkill,U pc,bool standalone,S expected){
        *g=*saved;
        fprintf(stderr,"render %s\n",label.c_str());
        auto p=setupRec(name,party,withSkill);
        { S e; require(ptEncode("Pão",e),"item"); memset(p+8,0,12); strcpy((char*)(p+8),e.c_str()); }
        if(standalone){ put(p+64,0xFFFF); }
        if(standalone){
            m.r[4]=0x801e0000; m.r[31]=0x80021eb8; m.pc=0x80000000+pc; m.next=m.pc+4;
        }else{
            m.r[17]=0x801e0000; m.r[29]=0x801ff000; m.pending=0;
            m.pc=0x80000000+pc; m.next=m.pc+4;
        }
        auto rc=g->run(500000,0x80021eb8);
        S got((char*)p+66);
        fprintf(stderr,"%s pc=%x rc=%d end=%x len=%zu hex=%s\n",label.c_str(),pc,rc,m.pc,got.size(),hex((const B*)p+66,(int)got.size()).c_str());
        if(!standalone){ auto rc2=g->run(1000000,0x80021f54); fprintf(stderr,"  draw rc=%d pc=%x\n",rc2,m.pc); }
        ram[0xd7680]=0;
        memcpy(&m,&saved->cpu,39*sizeof(U));
        for(int i=0;i<50;i++)g->tick(0,frame.data(),pcm.data());
        writeFrame(label);
        S enc; require(ptEncode(expected,enc),"expected");
        if(got!=enc){ fprintf(stderr,"  MISMATCH expected hex=%s\n",hex((const B*)enc.data(),(int)enc.size()).c_str()); failures++; }
    };
    render("victory","Lad",false,false,0x21da4,false,"Vitória!");
    render("exp","Lad",false,false,0x21dd8,false,"Lad ganhou 6 EXP!\r");
    render("exp_party","Lad",true,false,0x21dd8,false,"Lad e o grupo ganharam 6 EXP!\r");
    render("level","Lad",false,true,0x21e3c,false,"Lad chegou ao nível 4!\n\"Tiro à Distância\" ficou mais forte!\r");
    render("acquired","Lad",true,false,0x21e84,false,"Obteve: Pão!");
    render("defeated","Lad",false,false,0x2203c,true,"Derrota...");
    render("close","Lad",false,false,0x2215c,true,"Essa foi por pouco.");
    render("escaped","Lad",false,false,0x22280,true,"Escapou...");
    // Learned branch: the guest builder composes the level-up line and appends
    // the learned fragment; stage that composed English message at the hook.
    {
        *g=*saved;
        fprintf(stderr,"render learned\n");
        auto p=setupRec("Lad",false,true);
        constexpr U base=0x801e0000;
        auto buf=m.at(base,256);
        S encSkill; require(ptEncode("Tiro à Distância",encSkill),"skill");
        S msg="Lad";
        msg+=" \x11\x31\x90 \x11\x03 5!\r\"";
        msg+=encSkill;
        msg+="\" \x10\xf1\x90!\r";
        memset(buf+66,0,220);
        memcpy(buf+66,msg.data(),msg.size());
        m.r[16]=base+66; m.r[0]=0; m.r[29]=0x801ff000; m.pending=0;
        m.pc=0x80021eb4; m.next=0x80021eb8;
        auto rc=g->run(100000,0x80021eb8);
        S got((char*)buf+66);
        fprintf(stderr,"learned hook rc=%d end=%x len=%zu hex=%s\n",rc,m.pc,got.size(),hex((const B*)buf+66,(int)got.size()).c_str());
        auto rc2=g->run(1000000,0x80021f54); fprintf(stderr,"  draw rc=%d pc=%x\n",rc2,m.pc);
        ram[0xd7680]=0;
        memcpy(&m,&saved->cpu,39*sizeof(U));
        for(int i=0;i<50;i++)g->tick(0,frame.data(),pcm.data());
        writeFrame("learned");
    }
    fprintf(stderr,"failures=%d\n",failures);
    return failures;
}
