#pragma once
#include <d3d11.h>
#include <dcomp.h>
#include <wrl/client.h>
#include <cstring>
#include <future>
#include "rig.h"
#include "vertex.h"
#include "pixel.h"

using Microsoft::WRL::ComPtr;

struct Gpu {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<ID3D11VertexShader> vertex;
    ComPtr<ID3D11PixelShader> pixel;
    ComPtr<ID3D11Buffer> constants;
    ComPtr<ID3D11RasterizerState> raster;
    bool software=false;
    void init(bool standby=false){
        auto create=[&](D3D_DRIVER_TYPE type){
            const D3D_FEATURE_LEVEL level=D3D_FEATURE_LEVEL_11_0;
            // Hardware creation can finish on a background thread after a long nap.
            return D3D11CreateDevice(nullptr,type,nullptr,D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                &level,1,D3D11_SDK_VERSION,&device,nullptr,&context);
        };
        if(standby || FAILED(create(D3D_DRIVER_TYPE_HARDWARE))){
            software=true;hr(create(D3D_DRIVER_TYPE_WARP));
        }
        hr(device->CreateVertexShader(catVertex,sizeof catVertex,nullptr,&vertex));
        hr(device->CreatePixelShader(catPixel,sizeof catPixel,nullptr,&pixel));
        D3D11_BUFFER_DESC b{};
        b.ByteWidth=sizeof(Frame);b.Usage=D3D11_USAGE_DYNAMIC;b.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
        b.CPUAccessFlags=D3D11_CPU_ACCESS_WRITE;
        hr(device->CreateBuffer(&b,nullptr,&constants));
        D3D11_RASTERIZER_DESC r{};
        r.FillMode=D3D11_FILL_SOLID;r.CullMode=D3D11_CULL_NONE;r.DepthClipEnable=TRUE;
        hr(device->CreateRasterizerState(&r,&raster));
        context->RSSetState(raster.Get());
        context->VSSetShader(vertex.Get(),nullptr,0);
        context->PSSetShader(pixel.Get(),nullptr,0);
        context->PSSetConstantBuffers(0,1,constants.GetAddressOf());
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    }
    void begin(ID3D11Texture2D* target){
        ComPtr<ID3D11RenderTargetView> view;
        hr(device->CreateRenderTargetView(target,nullptr,&view));
        context->OMSetRenderTargets(1,view.GetAddressOf(),nullptr);
    }
    void draw(POINT offset,UINT size,const Frame& f){
        D3D11_VIEWPORT viewport{float(offset.x),float(offset.y),float(size),float(size),0,1};
        context->RSSetViewports(1,&viewport);
        D3D11_MAPPED_SUBRESOURCE map{};
        hr(context->Map(constants.Get(),0,D3D11_MAP_WRITE_DISCARD,0,&map));
        std::memcpy(map.pData,&f,sizeof f);
        context->Unmap(constants.Get(),0);
        context->Draw(3,0);
    }
    void end(){
        context->OMSetRenderTargets(0,nullptr,nullptr);
    }
};

// A short vertical filmstrip amortizes BeginDraw/EndDraw. The parent visual
// crops one cell. Only the pose is cached: pointer position always comes from
// the current input, including on the ticks that need no new D3D submission.
constexpr int cells=8;
struct Layer {
    ComPtr<IDCompositionVisual> visual,content;
    ComPtr<IDCompositionSurface> surface;
    UINT size=0;
    bool visible=false;
    int index=cells,valid=0;
    unsigned submissions=0;
    Frame frames[cells]{};
    double zoom=0,stamp=0;
    static float anchor(int kind){return kind==0?.62f:.5f;}
    static UINT side(double scale,int kind){
        return UINT(std::ceil((kind==0?260:kind==1?88:44)*scale));
    }
    // Limit storage on large / high-DPI displays and look ahead at most 50 ms.
    // Shorten the next batch if several predictions had to be discarded.
    static int capacity(UINT n){return std::clamp(3072/int(n),1,cells);}
    int batch(double scale,int kind,double tick,bool single)const{
        if(single)return 1;
        return std::min({capacity(side(scale,kind)),1+int(.05/tick),2*(index+1)});
    }
    void hide(){
        if(visible)hr(content->SetContent(nullptr));
        visible=false;index=cells;
    }
    void init(IDCompositionDevice* dev,IDCompositionVisual* root){
        hr(dev->CreateVisual(&visual));
        hr(dev->CreateVisual(&content));
        hr(content->SetBitmapInterpolationMode(DCOMPOSITION_BITMAP_INTERPOLATION_MODE_LINEAR));
        hr(visual->AddVisual(content.Get(),TRUE,nullptr));
        hr(root->AddVisual(visual.Get(),TRUE,nullptr));
    }
    bool advance(const Frame& f,int kind,double scale,double time,double tick){
        if(index+1>=valid || !visible || zoom!=scale || std::abs(time-stamp-(index+1)*tick)>tick*.55)return false;
        const auto& estimate=frames[index+1];
        if(kind==0){
            if(f.options.x!=estimate.options.x || std::abs(f.eyes.x-estimate.eyes.x)>.035)return false;
            // Reject a prediction when a projected joint would be off by even
            // half a pixel. Fast turns and interactions can redraw every tick.
            for(int i=0;i<61;++i){
                auto a=f.prim[i].p,b=estimate.prim[i].p;
                if(((a.x-b.x)*(a.x-b.x)+(a.y-b.y)*(a.y-b.y))*scale*scale>.25)return false;
            }
        }else if(std::abs(f.options.z-estimate.options.z)>.04 || std::abs(f.options.w-estimate.options.w)>.01)return false;
        ++index;
        return true;
    }
    void upload(Gpu& gpu,IDCompositionSurfaceFactory* factory,double scale,int kind,double time,int count){
        UINT n=side(scale,kind);
        int rows=gpu.software?1:capacity(n);
        check(count>0 && count<=rows);
        if(n!=size){
            surface.Reset();
            hr(factory->CreateSurface(n,n*rows,DXGI_FORMAT_B8G8R8A8_UNORM,DXGI_ALPHA_MODE_PREMULTIPLIED,&surface));
            hr(visual->SetClip(D2D_RECT_F{0,0,float(n),float(n)}));
            size=n;visible=false;
        }
        ComPtr<IDXGISurface> dxgi;
        POINT p{};
        RECT region{0,0,LONG(n),LONG(n*count)};
        hr(surface->BeginDraw(visible?&region:nullptr,IID_PPV_ARGS(&dxgi),&p));
        ComPtr<ID3D11Texture2D> texture;
        hr(dxgi.As(&texture));
        gpu.begin(texture.Get());
        for(int i=0;i<count;++i){
            auto& f=frames[i];
            f.viewport={p.x+n*.5f,p.y+n*anchor(kind),float(1/scale),0};
            f.options.y=float(kind);
            gpu.draw(p,n,f);
            p.y+=n;
        }
        gpu.end();
        texture.Reset();dxgi.Reset();
        hr(surface->EndDraw());
        if(!visible){hr(content->SetContent(surface.Get()));visible=true;}
        index=0;valid=count;zoom=scale;stamp=time;++submissions;
    }
    void show(double x,double y,int kind){
        hr(content->SetOffsetY(-float(index*size)));
        hr(visual->SetOffsetX(float(x-size*.5)));
        hr(visual->SetOffsetY(float(y-size*anchor(kind))));
    }
};

struct Display {
    Gpu gpu;
    std::future<Gpu> waking;
    bool parked=false;
    ComPtr<IDCompositionDevice> compositor;
    ComPtr<IDCompositionSurfaceFactory> factory;
    ComPtr<IDCompositionTarget> target;
    ComPtr<IDCompositionVisual> root;
    Layer cat,yarn,butterfly;
    HWND hwnd=nullptr;
    POINT origin{};
    bool shown=false;
    bool slow()const{return gpu.software && !parked;}

    // A long-lived hardware context may keep driver service threads awake,
    // even with no application timers. Keep the last pose on an independent
    // software surface and rebuild the hardware context off the input thread.
    bool park(){
        if(gpu.software || waking.valid())return false;
        Gpu standby;
        try{standby.init(true);}
        catch(const std::runtime_error&){return false;}
        use(std::move(standby));
        parked=true;
        return true;
    }
    void resume(){
        if(!parked)return;
        if(!waking.valid()){
            try{
                waking=std::async(std::launch::async,[]{
                    Gpu engine;
                    engine.init();
                    return engine;
                });
            }catch(const std::system_error&){parked=false;}
            return;
        }
        if(waking.wait_for(std::chrono::seconds(0))!=std::future_status::ready)return;
        parked=false;
        Gpu next;
        try{next=waking.get();}
        catch(const std::exception&){return;}
        if(!next.software)use(std::move(next));
    }
    // Keep the same visual tree and window across renderer changes. Replace
    // its surfaces in one Commit so there is no blank frame on wake.
    void use(Gpu next){
        ComPtr<IDCompositionDevice2> host;
        ComPtr<IDCompositionSurfaceFactory> nextFactory;
        ComPtr<IDXGIDevice> dxgi;
        hr(compositor.As(&host));
        hr(next.device.As(&dxgi));
        hr(host->CreateSurfaceFactory(dxgi.Get(),&nextFactory));
        for(Layer* layer:{&yarn,&cat,&butterfly}){
            layer->hide();
            layer->surface.Reset();
            layer->size=0;
        }
        factory=std::move(nextFactory);
        gpu=std::move(next);
    }
    void init(HWND window){
        hwnd=window;
        Gpu first;
        first.init();
        hr(DCompositionCreateDevice2(nullptr,IID_PPV_ARGS(&compositor)));
        use(std::move(first));
        hr(compositor->CreateTargetForHwnd(hwnd,TRUE,&target));
        hr(compositor->CreateVisual(&root));
        hr(target->SetRoot(root.Get()));
        for(Layer* layer:{&yarn,&cat,&butterfly})layer->init(compositor.Get(),root.Get());
        check(SetLayeredWindowAttributes(hwnd,0,255,LWA_ALPHA)!=0);
        layout();
    }
    void layout(){
        origin={GetSystemMetrics(SM_XVIRTUALSCREEN),GetSystemMetrics(SM_YVIRTUALSCREEN)};
        const int w=GetSystemMetrics(SM_CXVIRTUALSCREEN),h=GetSystemMetrics(SM_CYVIRTUALSCREEN);
        check(SetWindowPos(hwnd,HWND_TOPMOST,origin.x,origin.y,w,h,SWP_NOACTIVATE)!=FALSE);
    }
    void hide(){
        if(shown){ShowWindow(hwnd,SW_HIDE);shown=false;}
    }
    void commit(){
        hr(compositor->Commit());
        if(!shown){
            check(SetWindowPos(hwnd,HWND_TOPMOST,0,0,0,0,SWP_NOACTIVATE|SWP_NOMOVE|SWP_NOSIZE|SWP_SHOWWINDOW)!=FALSE);
            shown=true;
        }
    }
};
