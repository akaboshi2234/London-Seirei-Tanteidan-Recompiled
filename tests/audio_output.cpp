#include "../src/launcher/audio_output.hpp"
#include <array>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <numbers>
#include <vector>
#ifdef LONDON_AUDIO_BENCH_SDL
#include <SDL3/SDL.h>
#endif

namespace audio = london::audio;
void check(bool pass, const char* message){
    if(!pass){ std::cerr << message << '\n'; std::exit(1); }
}
using Input=std::vector<std::int16_t>;
using Output=std::vector<float>;
Output render(const Input& in, int chunk){
    audio::Output output;
    std::array<float,1600> block{};
    Output result;
    for(int p=0; p<int(in.size()/2); p+=chunk){
        int n=std::min(chunk,int(in.size()/2)-p);
        auto count=output.process(in.data()+2*p,n,block.data());
        result.insert(result.end(),block.begin(),block.begin()+2*count);
    }
    return result;
}
int main(int argc, char**){
    Input sine(2*44100);
    for(int i=0;i<44100;++i) sine[2*i]=std::int16_t(std::lround(16000*std::sin(2*std::numbers::pi*1000*i/44100.0)));
    // A restart from either sign must have no seam step and no gain bump.
    std::array<std::int16_t,8> tail{24000,-24000,24000,-24000,24000,-24000,24000,-24000};
    const std::array<std::int16_t,8> head{-20000,20000,-20000,20000,-20000,20000,-20000,20000};
    audio::crossfade(tail.data(),head.data(),2,0,4);
    audio::crossfade(tail.data()+4,head.data()+4,2,2,4);
    check(tail.front()==24000 && tail[6]==-20000,"loop blend must meet both sources at the seam");
    for(int i=0;i<8;i+=2)check(tail[i]==-tail[i+1],"loop blend must preserve stereo polarity");
    check(audio::primeFrames(512,48000)==512,"use device period for 48 kHz queue priming");
    check(audio::primeFrames(480,44100)==523,"convert device period to stream frames (rounded up)");
    check(audio::primeFrames(4096,48000)==800,"do not stack full extra buffering on large hardware periods");
    auto regular=render(sine,735);
    check(regular.size()==2*48000,"44.1 kHz to 48 kHz must preserve duration exactly");
    check(regular==render(sine,257),"stream chunk boundaries must not change phase or PCM");
    double error=0;
    for(int i=200;i<48000;++i){
        const double expected=16000.0/32768*std::sin(2*std::numbers::pi*1000*(i/48000.0-audio::Output::delay/44100.0));
        error+=std::pow(regular[2*i]-expected,2);
        check(regular[2*i+1]==0,"channels must not bleed");
    }
    check(std::sqrt(error/47800)<0.00015,"pass-band error too high");
    // Check an upsampling image at 44.1 - 20 = 24.1 kHz (folded to 23.9 kHz).
    for(int i=0;i<44100;++i) sine[2*i]=std::int16_t(std::lround(12000*std::sin(2*std::numbers::pi*20000*i/44100.0)));
    auto high=render(sine,735);
    auto relImage=[&](const Output& samples){
        auto amplitude=[&](double hz){
            double a=0,b=0;
            for(int i=480;i<48000;++i){
                const double t=2*std::numbers::pi*hz*i/48000;
                a+=samples[2*i]*std::sin(t); b+=samples[2*i]*std::cos(t);
            }
            return std::hypot(a,b);
        };
        return 20*std::log10(amplitude(23900)/amplitude(20000));
    };
    check(relImage(high)<-23,"20 kHz image rejection insufficient");
    std::cout << "20 kHz image: " << relImage(high) << " dBc\n";
#ifdef LONDON_AUDIO_BENCH_SDL
    if(argc>1){
        const SDL_AudioSpec dst{SDL_AUDIO_F32,2,48000};
        for(bool enhanced:{false,true}){
            const SDL_AudioSpec src{enhanced?SDL_AUDIO_F32:SDL_AUDIO_S16,2,enhanced?48000:44100};
            auto* stream=SDL_CreateAudioStream(&src,&dst);
            check(stream,"SDL benchmark stream failed");
            audio::Output dsp;
            std::array<float,1600> block{};
            Output received(96000);
            constexpr int rounds=100;
            const auto start=std::chrono::steady_clock::now();
            for(int i=0;i<rounds;++i){
                int output=0;
                SDL_ClearAudioStream(stream);dsp.reset();
                for(int j=0;j<60;++j){
                    const auto* in=sine.data()+1470*j;
                    if(enhanced){
                        const int count=dsp.process(in,735,block.data());
                        check(SDL_PutAudioStreamData(stream,block.data(),count*2*sizeof(float)),"SDL enhanced queue failed");
                    }else check(SDL_PutAudioStreamData(stream,in,2940),"SDL faithful queue failed");
                    const int bytes=SDL_GetAudioStreamData(stream,received.data()+output,int((received.size()-output)*sizeof(float)));
                    check(bytes>=0,"SDL audio read failed");
                    output+=bytes/sizeof(float);
                }
                check(SDL_FlushAudioStream(stream),"SDL flush failed");
                if(output<int(received.size())){
                    const int bytes=SDL_GetAudioStreamData(stream,received.data()+output,int((received.size()-output)*sizeof(float)));
                    check(bytes>=0,"SDL flush read failed");
                    output+=bytes/sizeof(float);
                }
                check(output==int(received.size()),"SDL conversion changed duration");
            }
            const auto us=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-start).count()/(rounds*60);
            std::cout<<(enhanced?"Enhanced":"Faithful/SDL")<<": "<<us<<" us/tick, "<<relImage(received)<<" dBc\n";
            SDL_DestroyAudioStream(stream);
        }
    }
#endif
    // A linked stereo knee must protect from reconstructed peaks without changing balance.
    const auto limited=audio::limit(1.3f,-0.65f);
    check(limited[0]<=1 && limited[0]>0.9f && std::abs(limited[1]/limited[0]+0.5f)<1e-6,"stereo limiter");
    check(audio::limit(0.5f,-0.7f)==std::array{0.5f,-0.7f},"limiter must leave ordinary peaks unchanged");
    audio::Output transition;
    std::array<float,1600> block{};
    Input dc(1470,18000);
    transition.process(dc.data(),735,block.data());
    transition.reset();
    Input silence(1470);
    transition.process(silence.data(),735,block.data());
    for(float sample:block)check(sample==0,"reset must not leak samples from the previous source");
    if(argc>1){
        constexpr int rounds=150;
        const auto start=std::chrono::steady_clock::now();
        double sink=0;
        for(int i=0;i<rounds;++i){
            for(int j=0;j<60;++j){
                transition.process(sine.data()+1470*j,735,block.data());
                sink+=block[(i+j)%800*2];
            }
        }
        std::cout << "DSP us per 60 Hz block: "
                  << std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-start).count()/(rounds*60)
                  << " (sink=" << sink << ")\n";
    }
    std::cout << "PASS output rate, phase, channel separation, image rejection, limiter and reset\n";
}
