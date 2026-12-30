#define NOMINMAX
#include <windows.h>
#include <cstdio>
#include <vector>
#include <fstream>
#include "graphics.h"
#include "motion.h"

void motionTests(){
    Pet cat;
    cat.rig.init();
    constexpr double dt=1./170;
    auto track=[](double t){
        return POINT{LONG(400+154*std::cos(t*tau)),LONG(320+88*std::sin(t*tau))};
    };
    int moved=0,rotated=0;
    for(int i=0;i<=340;++i){
        double yaw=cat.heading,x=cat.x,y=cat.y;
        cat.step(track(i*dt),i*dt,dt);
        if(i<=170)continue;
        double delta=std::abs(std::remainder(cat.heading-yaw,tau));
        double distance=std::hypot(cat.x-x,cat.y-y);
        check(delta<=17*dt+1e-8 && distance<25);
        if(delta>.0002)++rotated;
        if(distance>.01)++moved;
    }
    printf("One second at 170 Hz: %d position changes, %d heading changes\n",moved,rotated);
    check(moved>=165 && rotated>=165 && cat.current.first==clips::run.first);
    auto stop=cat.last;
    for(int i=1;i<=800;++i){
        cat.step(stop,2+i*dt,dt);
        if(i==250)check(cat.current.first==clips::sit.first);
        if(i==500)check(cat.current.first==clips::lieDown.first);
    }
    check(cat.asleep && cat.current.first==clips::sleep.first);
    auto sleepPos=cat.pose;
    cat.step(stop,301,.05);
    check(cat.asleep && cat.pose==sleepPos);
    cat.step({stop.x+1,stop.y},302,.05);
    check(!cat.asleep && cat.pose==sleepPos);
    cat.play(clips::pawLeft,.42,302.1);
    cat.step(stop,302.2,dt);
    check(cat.current.first==clips::pawLeft.first);
    cat.play(clips::roll,.64,303);
    cat.step(stop,303.1,dt);
    check(cat.current.first==clips::roll.first);
    cat.drag=true;
    cat.step({stop.x+4,stop.y},304,dt);
    check(cat.current.first==clips::stretch.first && cat.ballX==stop.x+4);
    cat.drop(304.1);
    cat.step(stop,304.1+dt,dt);
    check(cat.ballX>stop.x+4 && !cat.drag);
    cat.autoVisit=true;
    cat.step(stop,308.2,dt);
    check(cat.visiting && !cat.asleep);
    cat.step({stop.x-1,stop.y},308.3,dt);
    check(!cat.visiting);
    cat.visit(309);
    cat.step(cat.last,310,dt);
    check(cat.visiting);
    cat.step(cat.last,314,dt);
    check(!cat.visiting);
    Layer cache;
    check(cache.batch(.78,0,dt,false)==8 && cache.batch(.78,0,1./60,false)<=4);
    check(cache.batch(.78,0,dt,true)==1 && cache.batch(5,0,dt,false)==2);
    cache.index=0;cache.valid=3;cache.visible=true;cache.zoom=1;
    cache.frames[1]=cache.frames[2]=cat.frame;
    check(cache.advance(cat.frame,0,1,dt,dt));
    cat.frame.prim[46].p.x+=.51f;
    check(!cache.advance(cat.frame,0,1,2*dt,dt));
    check(!cache.advance(cache.frames[2],0,1,4*dt,dt));
    check(!cache.advance(cache.frames[2],0,.8,2*dt,dt));
    printf("PASS: continuous turns, transitions, wake, interactions and pose rejection\n");
}

struct Preview {
    static constexpr int side=192,width=side*6,height=side*4;
    std::vector<DWORD> bitmap=std::vector<DWORD>(width*height);
    Rig rig;
    Gpu gpu;
    Frame frame{};
    ComPtr<ID3D11Texture2D> target,cpu;
    void init(){
        rig.init();gpu.init();
        D3D11_TEXTURE2D_DESC d{};
        d.Width=d.Height=side;d.MipLevels=d.ArraySize=1;
        d.Format=DXGI_FORMAT_B8G8R8A8_UNORM;d.SampleDesc.Count=1;
        d.BindFlags=D3D11_BIND_RENDER_TARGET;
        hr(gpu.device->CreateTexture2D(&d,nullptr,&target));
        d.Usage=D3D11_USAGE_STAGING;d.CPUAccessFlags=D3D11_CPU_ACCESS_READ;d.BindFlags=0;
        hr(gpu.device->CreateTexture2D(&d,nullptr,&cpu));
    }
    void paint(int col,int row){
        Clip actions[]={clips::run,clips::idle,clips::sit,clips::walk};
        frame.project(rig.sample(actions[row],.05+col/6.),(col-1)*pi/4,row==3?0:3);
        frame.viewport={side*.5f,side*.73f,1/1.32f,0};
        gpu.begin(target.Get());
        gpu.draw({},side,frame);
        gpu.end();
        gpu.context->CopyResource(cpu.Get(),target.Get());
        D3D11_MAPPED_SUBRESOURCE map{};
        hr(gpu.context->Map(cpu.Get(),0,D3D11_MAP_READ,0,&map));
        int visible=0;
        for(int y=0;y<side;++y){
            auto src=static_cast<const BYTE*>(map.pData)+y*map.RowPitch;
            for(int x=0;x<side;++x,src+=4){
                int gap=255-src[3];
                if(src[3]>128)++visible;
                DWORD result=0;
                int bg[]={132,120,112};
                for(int c=0;c<3;++c)result|=DWORD(src[c]+(gap*bg[c]+127)/255)<<(8*c);
                bitmap[(row*side+y)*width+col*side+x]=result;
            }
        }
        gpu.context->Unmap(cpu.Get(),0);
        check(visible>1200 && visible<side*side*.68);
    }
    void save(){
        BITMAPINFOHEADER info{sizeof(info),width,-height,1,32,BI_RGB};
        BITMAPFILEHEADER file{};
        file.bfType=0x4d42;
        file.bfOffBits=sizeof(file)+sizeof(info);
        file.bfSize=file.bfOffBits+DWORD(bitmap.size()*4);
        std::ofstream out("poses.bmp",std::ios::binary);
        out.write((char*)&file,sizeof(file));out.write((char*)&info,sizeof(info));
        out.write((char*)bitmap.data(),bitmap.size()*4);check(out.good());
    }
};
int main(){
    try{
        motionTests();
        Preview test;test.init();
        for(int i=0;i<24;++i)test.paint(i%6,i/6);
        test.save();
        printf("PASS: 24 poses rendered via %s\n",test.gpu.software?"WARP":"hardware");
        return 0;
    }catch(const std::exception& e){printf("FAIL: %s\n",e.what());return 1;}
}
