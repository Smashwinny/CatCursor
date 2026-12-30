#pragma once
#include <wincodec.h>
#include <wrl/client.h>
#include <array>
#include <vector>
#include <cstring>
#include <algorithm>
#include <cmath>
#include <stdexcept>
using Microsoft::WRL::ComPtr;
struct Clip {int first, dirs, count;};
#include "clips.h"
struct Frame {int x,y,w,h,offset,length;};
static_assert(sizeof(Frame)==24);
inline void check(bool ok) { if(!ok) throw std::runtime_error("Windows operation failed"); }
inline void hr(HRESULT result) { check(SUCCEEDED(result)); }

struct Bitmap {
    int id=-1, width=0,height=0,x=0,y=0;
    double scale=0;
    std::vector<BYTE> pixels;
};

// Only a bounded set of scaled, premultiplied BGRA frames is resident.
// Yarn has separate slots so decoding it cannot evict the current cat frame.
class Atlas {
    ComPtr<IWICImagingFactory> factory;
    const BYTE* bytes=nullptr;
    std::array<Bitmap,64> cache;
    std::array<Bitmap,ball.count> yarn;
    unsigned next=0;
public:
    void init(){
        hr(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory)));
        auto res=FindResource(nullptr,MAKEINTRESOURCE(102),RT_RCDATA);
        check(res!=nullptr);
        bytes=static_cast<const BYTE*>(LockResource(LoadResource(nullptr,res)));
        check(bytes!=nullptr);
    }
    const Bitmap& get(int id,double scale){
        for(auto& b:cache) if(b.id==id && b.scale==scale) return b;
        auto& b=id>=ball.first ? yarn.at(id-ball.first) : cache[next++%cache.size()];
        if(b.id==id && b.scale==scale)return b;
        const Frame& f=reinterpret_cast<const Frame*>(bytes)[id];
        ComPtr<IWICStream> stream;
        hr(factory->CreateStream(&stream));
        hr(stream->InitializeFromMemory(const_cast<BYTE*>(bytes+f.offset),f.length));
        ComPtr<IWICBitmapDecoder> decoder;
        hr(factory->CreateDecoderFromStream(stream.Get(),nullptr,WICDecodeMetadataCacheOnDemand,&decoder));
        ComPtr<IWICBitmapFrameDecode> png;
        hr(decoder->GetFrame(0,&png));
        ComPtr<IWICFormatConverter> rgba;
        hr(factory->CreateFormatConverter(&rgba));
        hr(rgba->Initialize(png.Get(),GUID_WICPixelFormat32bppPBGRA,WICBitmapDitherTypeNone,nullptr,0,WICBitmapPaletteTypeCustom));
        b.width=std::max(1,int(std::round(f.w*scale)));
        b.height=std::max(1,int(std::round(f.h*scale)));
        b.x=int(std::round(f.x*scale)); b.y=int(std::round(f.y*scale));
        ComPtr<IWICBitmapScaler> scaled;
        hr(factory->CreateBitmapScaler(&scaled));
        hr(scaled->Initialize(rgba.Get(),b.width,b.height,WICBitmapInterpolationModeLinear));
        b.pixels.resize(4*b.width*b.height);
        hr(scaled->CopyPixels(nullptr,4*b.width,UINT(b.pixels.size()),b.pixels.data()));
        b.id=id;b.scale=scale;
        return b;
    }
};

struct Sprite {
    int id=-1;
    LONG x=0,y=0;
    int alpha=255;
    bool operator==(const Sprite& other) const {
        return id==other.id && x==other.x && y==other.y && alpha==other.alpha;
    }
    RECT bounds(const Bitmap& b) const {
        LONG l=x+b.x,t=y+b.y;
        return {l,t,l+b.width,t+b.height};
    }
};

// Leave room for short moves inside the transparent window. Changing HWND
// position/size on every pose is much more expensive than updating a dirty rect.
struct Layer {
    HWND hwnd=nullptr;
    HDC dc=CreateCompatibleDC(nullptr);
    HBITMAP image=nullptr;
    BYTE* pixels=nullptr;
    SIZE size{};
    POINT origin{};
    RECT painted{};
    Sprite last,overlay;
    double zoom=0;

    ~Layer(){DeleteDC(dc);if(image)DeleteObject(image);}
    void hide(){
        if(last.id!=-1)ShowWindow(hwnd,SW_HIDE);
        last={};overlay={};
    }
    void allocate(LONG width,LONG height){
        constexpr LONG padding=304;
        size={width+padding,height+padding};
        BITMAPINFO info{};
        info.bmiHeader={sizeof(BITMAPINFOHEADER),size.cx,-size.cy,1,32,BI_RGB};
        void* data=nullptr;
        auto next=CreateDIBSection(nullptr,&info,DIB_RGB_COLORS,&data,nullptr,0);
        check(next!=nullptr);
        if(!SelectObject(dc,next)){DeleteObject(next);check(false);}
        if(image)DeleteObject(image);
        image=next;pixels=static_cast<BYTE*>(data);
        std::memset(pixels,0,4*size.cx*size.cy);
        painted={};
    }
    BYTE* row(LONG x,LONG y){return pixels+4*(y*size.cx+x);}
    void draw(const Bitmap& b,RECT rect,int opacity,bool over){
        for(int y=0;y<b.height;++y){
            auto dst=row(rect.left-origin.x,rect.top-origin.y+y);
            auto src=b.pixels.data()+4*b.width*y;
            if(!over && opacity==255){
                std::memcpy(dst,src,4*b.width);
                continue;
            }
            // Source-over in premultiplied BGRA, including the yarn fade.
            for(int x=0;x<b.width;++x,src+=4,dst+=4){
                int remaining=255-(opacity*src[3]+127)/255;
                for(int c=0;c<4;++c)
                    dst[c]=BYTE((opacity*src[c]+remaining*dst[c]+127)/255);
            }
        }
    }
    void show(Atlas& atlas,double scale,Sprite base,Sprite top={}){
        if(last==base && overlay==top && zoom==scale)return;
        const auto& b=atlas.get(base.id,scale);
        RECT first=base.bounds(b),bounds=first,second{};
        const Bitmap* extra=nullptr;
        if(top.id>=0){
            extra=&atlas.get(top.id,scale);
            second=top.bounds(*extra);
            UnionRect(&bounds,&first,&second);
        }
        LONG w=bounds.right-bounds.left,h=bounds.bottom-bounds.top;
        bool reset=last.id<0 || zoom!=scale || bounds.left<origin.x || bounds.top<origin.y ||
                   bounds.right>origin.x+size.cx || bounds.bottom>origin.y+size.cy;
        if(zoom!=scale || w>size.cx || h>size.cy)allocate(w,h);
        if(reset)origin={bounds.left-(size.cx-w)/2,bounds.top-(size.cy-h)/2};

        OffsetRect(&bounds,-origin.x,-origin.y);
        RECT dirty{};
        UnionRect(&dirty,&painted,&bounds);
        for(LONG y=painted.top;y<painted.bottom;++y)
            std::memset(row(painted.left,y),0,4*(painted.right-painted.left));
        draw(b,first,base.alpha,false);
        if(extra)draw(*extra,second,top.alpha,true);

        BLENDFUNCTION blend{AC_SRC_OVER,0,255,AC_SRC_ALPHA};
        POINT src{};
        UPDATELAYEREDWINDOWINFO update{sizeof(update),nullptr,reset?&origin:nullptr,
            reset?&size:nullptr,dc,&src,0,&blend,ULW_ALPHA,reset?nullptr:&dirty};
        check(UpdateLayeredWindowIndirect(hwnd,&update)!=FALSE);
        if(last.id<0)ShowWindow(hwnd,SW_SHOWNOACTIVATE);
        painted=bounds;last=base;overlay=top;zoom=scale;
    }
};
