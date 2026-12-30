#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <cstdint>

inline void check(bool ok){if(!ok)throw std::runtime_error("Windows operation failed");}
inline void hr(HRESULT code){if(FAILED(code))throw std::runtime_error("Graphics operation failed");}
constexpr double pi=3.141592653589793, tau=2*pi;
constexpr float elevSin=.3746065934f, elevCos=.9271838546f;
inline double unit(double t){return std::clamp(t,0.,1.);}
inline double smooth(double t){t=unit(t);return t*t*(3-2*t);}

struct Clip {int first,count;bool loop;};
namespace clips {
#include "poses.h"
}
struct Vec {
    float x,y,z;
    float dot(Vec v) const {return x*v.x+y*v.y+z*v.z;}
};
struct Vec4 {float x,y,z,w;};
struct Shape {
    Vec center;
    float xx,xy,xz,yy,yz,zz;
    Vec apply(Vec v)const{
        return {xx*v.x+xy*v.y+xz*v.z,xy*v.x+yy*v.y+yz*v.z,xz*v.x+yz*v.y+zz*v.z};
    }
};
struct Pose {
    Shape shapes[61];
    Vec right,up,forward,back;
    Vec4 eyes,effects;
};
static_assert(sizeof(Pose)==569*sizeof(float));
using Sample=std::array<float,569>;
inline Sample mixPose(const Sample& a,const Sample& b,float t){
    Sample out;
    for(size_t i=0;i<out.size();++i)out[i]=a[i]+t*(b[i]-a[i]);
    return out;
}
struct Rig {
    const BYTE* data=nullptr;
    void init(){
        auto r=FindResource(nullptr,MAKEINTRESOURCE(102),RT_RCDATA);
        check(r && SizeofResource(nullptr,r)==clips::poseCount*sizeof(Sample));
        data=static_cast<const BYTE*>(LockResource(LoadResource(nullptr,r)));check(data);
    }
    Sample sample(Clip clip,double progress)const{
        if(clip.loop)progress-=std::floor(progress);
        double pos=unit(progress)*clip.count;
        int key=std::min(int(pos),clip.count-1);
        Sample a,b;
        const BYTE* src=data+size_t(clip.first+key)*sizeof(Sample);
        std::memcpy(a.data(),src,sizeof(a));
        std::memcpy(b.data(),src+sizeof(a),sizeof(b));
        return mixPose(a,b,float(pos-key));
    }
};
// The camera has arbitrary horizontal bearing. Project the 3-D covariance
// matrices to screen-space ellipses and compute the depth of the visible surface.
struct Camera {
    Vec x,y,z;
    explicit Camera(double angle){
        float c=float(std::cos(angle)),s=float(std::sin(angle));
        x={c,0,s};y={-s*elevSin,-elevCos,c*elevSin};z={-s*elevCos,elevSin,c*elevCos};
    }
    Vec4 project(Vec p,float w=0)const{return {p.dot(x),p.dot(y),p.dot(z),w};}
};
struct Primitive {
    Vec4 p,q,depth;
    void set(const Camera& camera,const Shape& shape,int index){
        Vec u=shape.apply(camera.x),v=shape.apply(camera.y),w=shape.apply(camera.z);
        float a=u.dot(camera.x),b=u.dot(camera.y),c=v.dot(camera.y);
        float d=u.dot(camera.z),e=v.dot(camera.z),f=w.dot(camera.z);
        float inv=1/std::max(.0001f,a*c-b*b);
        float dx=(d*c-e*b)*inv,dy=(e*a-d*b)*inv;
        float radius=std::sqrt(.5f*(a+c));
        // Ear sections are thin cross-sections, with the broad radius along the ear.
        if(index>46)radius=std::sqrt(std::max(.1f,.5f*(a+c+std::sqrt((a-c)*(a-c)+4*b*b))));
        p=camera.project(shape.center,radius);
        q={c*inv,-2*b*inv,a*inv,a+c};
        depth={dx,dy,std::sqrt(std::max(.01f,f-d*dx-e*dy)),0};
    }
};
struct Palette {
    uint32_t fur,rim,eye,pupil,stripe;
    const wchar_t* name;
};
constexpr Palette coats[]={
    {0x050505,0x414141,0xEAB73C,0x050505,0,L"黑猫"},
    {0xEE8E35,0xB4520F,0xFFF3D6,0x1D0D04,0xC55F14,L"橘猫"},
    {0x755943,0x57463E,0xEACE75,0x181521,0x30231E,L"狸花猫"},
    {0x98775D,0x57463E,0xEACE75,0x181521,0x453731,L"狸白"},
    {0xF1B560,0x57463E,0xEACE75,0x181521,0x86432C,L"彩狸"},
    {0xFFFAEF,0x57463E,0xEACE75,0x181521,0,L"奶牛猫"},
    {0xFFF6E9,0xAD9287,0x78D7EF,0x163049,0,L"雪白猫"},
    {0xA8B7C7,0x536379,0xB1F6B7,0x152536,0x59697E,L"银灰猫"}
};
inline Vec4 rgb(uint32_t color){return {float((color>>16)&255)/255,float((color>>8)&255)/255,float(color&255)/255,1};}
struct Frame {
    Vec4 viewport,options,eyes,effects,headX,headY,headZ,back,fur,rim,eye,pupil,stripe,bounds;
    Primitive prim[61];
    void project(const Sample& pose,double yaw,int coat){
        Pose s;
        std::memcpy(&s,pose.data(),sizeof(s));
        Camera c(yaw);
        bounds={500,500,-500,-500};
        for(int i=0;i<61;++i){
            prim[i].set(c,s.shapes[i],i);
            auto p=prim[i].p;
            float r=p.w*1.4f+7;
            bounds.x=std::min(bounds.x,p.x-r);bounds.y=std::min(bounds.y,p.y-r);
            bounds.z=std::max(bounds.z,p.x+r);bounds.w=std::max(bounds.w,p.y+r);
        }
        headX=c.project(s.right);headY=c.project(s.up);headZ=c.project(s.forward);
        back=c.project(s.back);eyes=s.eyes;effects=s.effects;
        auto& colors=coats[coat];
        fur=rgb(colors.fur);rim=rgb(colors.rim);eye=rgb(colors.eye);pupil=rgb(colors.pupil);
        stripe=rgb(colors.stripe);stripe.w=colors.stripe?1.f:0.f;
        options.x=float(coat);
    }
};
static_assert(sizeof(Frame)==16*(14+61*3));
