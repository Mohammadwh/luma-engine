// Looping light and surface motion for Glow, Sunrise and Flow.
// Offline only. Input: one 1920x1080 RGB24 still. Output: 12 s RGB24, 24 fps.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace {
constexpr int W=1920,H=1080,F=288,step=6,N=W/step+1;
constexpr float tau=6.28318530718f;
struct Field { float dx,dy,gain,glint; };
float ease(float x) { x=std::clamp(x,0.f,1.f);return x*x*(3-2*x); }
float bell(float x) { return expf(-x*x); }
Field field(float u,float v,float t,int art) {
    const float x=(u-.5f)*W/H, y=v-.5f;
    const float r=hypotf(x,y);
    const float k=1+art%4*.17f;
    const float mask=ease((1.0f-2*fabsf(u-.5f))*6)*ease((1.0f-2*fabsf(y))*8);
    if(art<=23) {
        // Rotate a pair of specular lobes along the glass sphere's lower rim.
        float b=y+.34f,a=atan2f(x,b);
        float rim=hypotf(x,b)-.76f, glow=bell(rim*3.0f);
        float az=.67f*sinf(t), sweep=bell((a-az)*3);
        float breath=cosf(t*2+.55f*cosf(a*4));
        return {mask*(8*sinf(t)+3*sinf(2*t+3*y)),mask*glow*(6*breath+4*sinf(t)),
                glow*(.105f*breath+.21f*(sweep-.35f)),glow*bell(rim*13)*sweep*18};
    }
    if(art>=28 && art<=31) {
        // Animate sky illumination around the sun. Keep distant ridges fixed.
        constexpr float sunX[]={.50f,.50f,.50f,.50f},sunY[]={.5f,.435f,.53f,.50f};
        int i=art-28;
        float g=bell((u-sunX[i])*5)*bell((v-sunY[i])*8);
        float sky=bell((v-.18f)*4);
        return {mask*sky*6*sinf(t),0, .04f*sky*cosf(4*x+t),g*(6+5*sinf(t))};
    }
    // A slowly turning virtual softbox follows the curves of the material.
    // Different depth bands have different phases. All frequencies are integer
    // multiples of the loop period, including the two orbiting speculars.
    bool cloth=art>=32;
    const float broad=cloth ? 1.f : .78f;
    float w=cosf(3*x*k+2*y+t), z=sinf(5*y-2*x+2*t);
    float tilt=sinf(t+3*r);
    float shine=bell(6*(x+(.25f+k*.16f)*y-.60f*cosf(t)));
    float ridge=bell(7*(y-.34f*sinf(t)-.45f*x));
    float spec=shine*(.4f+.5f*w)+ridge*.65f;
    return {mask*broad*(10*w+6*tilt-5*y*z),mask*broad*(11*z+7*tilt+5*x*w),
            broad*(.065f*w+.032f*z+.10f*spec),spec*5};
}
}
int main(int argc,char**argv){
    if(argc!=2) return 1;
    int art=atoi(argv[1]);
    if(art<20||art>35||(art>=24&&art<=27)) return 1;
    std::vector<unsigned char> in(W*H*3),out(in.size());
    if(fread(in.data(),1,in.size(),stdin)!=in.size())return 2;
    std::array<Field,N*(H/step+1)> grid;
    for(int f=0;f<F;++f){
        float t=tau*f/F;
        for(int j=0;j<=H/step;j++)for(int i=0;i<N;i++)
            grid[j*N+i]=field(float(i*step)/W,float(j*step)/H,t,art);
        #pragma omp parallel for schedule(static)
        for(int y=0;y<H;y++){
            const float fy=float(y%step)/step;
            const auto *row=grid.data()+(y/step)*N;
            float v=float(y)/H;
            // Each lake has a different shoreline. Limit refraction to water.
            bool lake=art>=28&&art<=31;
            float waves[3]{},sun=0;
            if(lake){
                waves[0]=sinf(420*v-4*t+4*cosf(56*v-2*t));
                waves[1]=sinf(820*v-5*t+1.9f*sinf(30*v+2*t));
                waves[2]=cosf(1140*v+7*t);
                sun=cosf(64*v+t);
            }
            for(int i=0;i<W/step;i++){
                auto interp=[&](int n,float Field::*val){
                    return (1-fy)*(row[n].*val)+fy*(row[n+N].*val);
                };
                float dx=interp(i,&Field::dx),dy=interp(i,&Field::dy);
                float g=interp(i,&Field::gain),b=interp(i,&Field::glint);
                float ax=(interp(i+1,&Field::dx)-dx)/step,ay=(interp(i+1,&Field::dy)-dy)/step;
                float ag=(interp(i+1,&Field::gain)-g)/step,ab=(interp(i+1,&Field::glint)-b)/step;
                for(int s=0;s<step;s++,dx+=ax,dy+=ay,g+=ag,b+=ab){
                    int x=i*step+s;
                    float mx=dx,my=dy,gain=1+g,light=b;
                    if(lake&&v>.54f){
                        float u=float(x)/W;
                        float water=ease((v-(art==29?.71f:art==31?.77f:.64f))*9.f);
                        if(art==28||art==30)water*=ease((.60f+.39f*(v-.62f)-u)*18);
                        if(art==29)water*=ease((.78f-u+(v-.75f)*.35f)*12);
                        if(art==31)water*=ease((.83f-u-(v-.78f)*1.6f)*12);
                        float a=waves[0]*sinf(u*21+sun)+.5f*waves[1]*cosf(11*u+waves[2])+.26f*waves[2];
                        my+=water*a*2.35f;
                        mx+=water*(a+2*waves[0]);
                        light+=water*(5.2f*a+2.6f*waves[1]);
                    }
                    float px=std::clamp(x+mx,0.f,float(W-1)-.001f);
                    float py=std::clamp(y+my,0.f,float(H-1)-.001f);
                    int sx=int(px),sy=int(py);
                    float fx=px-sx,by=py-sy;
                    auto *p=in.data()+3*(sy*W+sx);
                    auto *q=out.data()+3*(y*W+x);
                    for(int c=0;c<3;c++){
                        float lo=p[c]+fx*(p[c+3]-p[c]);
                        float hi=p[c+3*W]+fx*(p[c+3*W+3]-p[c+3*W]);
                        float value=lo+by*(hi-lo);
                        q[c]=static_cast<unsigned char>(std::clamp(value*gain+light+.5f,0.f,255.f));
                    }
                }
            }
        }
        if(fwrite(out.data(),1,out.size(),stdout)!=out.size())return 3;
    }
}
