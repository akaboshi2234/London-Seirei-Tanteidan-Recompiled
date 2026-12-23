#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <numbers>

namespace london::audio {
constexpr int sourceRate=44100, enhancedRate=48000, tickFrames=735;
constexpr int primeFrames(int period,int deviceRate){
    if(period<=0||deviceRate<=0)return 800;
    const auto frames=(std::int64_t(period)*enhancedRate+deviceRate-1)/deviceRate;
    return int(std::clamp<std::int64_t>(frames,384,800));
}

// Linked soft knee. Only reconstructed peaks near full scale are changed;
// scale both channels by the same amount to preserve stereo balance.
inline std::array<float,2> limit(float left,float right){
    const float peak=std::max(std::abs(left),std::abs(right));
    constexpr float knee=.90f, headroom=1.f-knee;
    if(peak<=knee)return {left,right};
    const float excess=peak-knee;
    const float gain=(knee+headroom*excess/(headroom+excess))/peak;
    return {left*gain,right*gain};
}

// Raised-cosine splice with complementary gains and exact endpoints. Offset
// carries the envelope across any number of PCM blocks.
inline void crossfade(std::int16_t* tail,const std::int16_t* head,int frames,int offset,int length){
    for(int i=0;i<frames;++i){
        const float t=float(i+offset)/float(length-1);
        const float gain=.5f-.5f*std::cos(std::numbers::pi_v<float>*t);
        for(int ch=0;ch<2;++ch){
            const int j=2*i+ch;
            tail[j]=std::int16_t(std::lround((1.f-gain)*tail[j]+gain*head[j]));
        }
    }
}

class Output {
    // Exact 160/147 rate ratio, with a Blackman-windowed low-pass kernel.
    // No lookahead buffering beyond the fixed FIR group delay. The mirrored
    // ring makes each convolution a pair of contiguous dot products.
    static constexpr int phases=160, step=147, taps=96;
public:
    static constexpr int delay=taps/2;
    static constexpr int maxFrames(int inputFrames){return (inputFrames*phases+step-1)/step;}

    void reset(){*this=Output{};}

    // Caller provides space for 2*maxFrames(frames) float samples.
    int process(const std::int16_t* input,int frames,float* out,float gain=1.f){
        const auto& table=kernels();
        int count=0;
        for(int i=0;i<frames;++i){
            left[write]=left[write+taps]=input[2*i]*(1.f/32768.f);
            right[write]=right[write+taps]=input[2*i+1]*(1.f/32768.f);
            if(++write==taps)write=0;
            while(phase<phases){
                float l=0,r=0;
                const auto& kernel=table[phase];
                const float* a=left.data()+write;
                const float* b=right.data()+write;
                for(int k=0;k<taps;++k){l+=a[k]*kernel[k];r+=b[k]*kernel[k];}
                auto stereo=limit(l*gain,r*gain);
                out[2*count]=stereo[0];out[2*count+1]=stereo[1];
                ++count;
                phase+=step;
            }
            phase-=phases;
        }
        return count;
    }
private:
    std::array<float,2*taps> left{},right{};
    int write=0,phase=0;
    static const std::array<std::array<float,taps>,phases>& kernels(){
        static const auto table=[] {
            constexpr double pi=std::numbers::pi_v<double>;
            constexpr double cutoff=.48; // cycles per input frame (21.168 kHz)
            std::array<std::array<float,taps>,phases> result{};
            for(int p=0;p<phases;++p){
                double sum=0;
                for(int k=0;k<taps;++k){
                    const double x=taps-1-k-delay+double(p)/phases;
                    const double window=.42+.5*std::cos(pi*x/delay)+.08*std::cos(2*pi*x/delay);
                    const double h=window*(x==0?2*cutoff:std::sin(2*pi*cutoff*x)/(pi*x));
                    result[p][k]=float(h);
                    sum+=h;
                }
                for(auto& c:result[p])c=float(c/sum);
            }
            return result;
        }();
        return table;
    }
};
}
