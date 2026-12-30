#define NOMINMAX
#include <windows.h>
#include <shellapi.h>
#include <shellscalingapi.h>
#include <chrono>
#include <string>
#include <fstream>
#include <memory>
#include "graphics.h"
#include "motion.h"
#include "laser.h"

double now(){
    using namespace std::chrono;
    static auto start=steady_clock::now();
    return duration<double>(steady_clock::now()-start).count();
}
#include "benchmark.h"

// On Windows 11 use the compositor's own tick, not an independent 60 Hz
// timer. A one-shot timer covers older Windows and unavailable display clocks.
struct FrameClock {
    using ClockFn=DWORD(WINAPI*)(UINT,const HANDLE*,DWORD);
    ClockFn clock=nullptr;
    HANDLE timer=nullptr;
    double interval=1./60;
    ~FrameClock(){if(timer)CloseHandle(timer);}
    void init(){
        auto fn=GetProcAddress(GetModuleHandle(L"dcomp.dll"),"DCompositionWaitForCompositorClock");
        static_assert(sizeof(fn)==sizeof(clock));
        std::memcpy(&clock,&fn,sizeof(fn));
        timer=CreateWaitableTimerEx(nullptr,nullptr,CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,TIMER_ALL_ACCESS);
        if(!timer)timer=CreateWaitableTimer(nullptr,FALSE,nullptr);
        check(timer!=nullptr);
    }
    void refresh(HMONITOR monitor){
        MONITORINFOEX info{};info.cbSize=sizeof(info);
        DEVMODE mode{};mode.dmSize=sizeof(mode);
        if(GetMonitorInfo(monitor,&info) && EnumDisplaySettings(info.szDevice,ENUM_CURRENT_SETTINGS,&mode)
           && mode.dmDisplayFrequency>1)
            interval=1./std::clamp(double(mode.dmDisplayFrequency),30.,360.);
    }
    void wait(double last,bool software){
        if(clock && !software){
            DWORD result=clock(0,nullptr,40);
            if(result==0 && now()-last>.0015)return;
            if(result==0xC01E0006u){ // STATUS_GRAPHICS_PRESENT_OCCLUDED
                MsgWaitForMultipleObjectsEx(0,nullptr,500,QS_ALLINPUT,MWMO_INPUTAVAILABLE);
                return;
            }
        }
        double remaining=last+(software?1./45:interval)-now();
        LARGE_INTEGER due{};
        due.QuadPart=-std::max(10000LL,(long long)std::ceil(remaining*1e7));
        check(SetWaitableTimer(timer,&due,0,nullptr,nullptr,FALSE)!=FALSE);
        check(WaitForSingleObject(timer,INFINITE)==WAIT_OBJECT_0);
    }
};

struct App {
    Pet pet;
    Laser laser;
    FrameClock clock;
    Benchmark test;
    std::unique_ptr<Display> display;
    NOTIFYICONDATA tray{};
    HWND control=nullptr,overlay=nullptr;
    UINT taskbar=RegisterWindowMessage(L"TaskbarCreated");
    bool paused=false,held=false,dirty=true,quit=false,failed=false;
    bool systemPointer=false,layout=false,checkDevice=false,redraw=true;
    POINT down{};
    double report=0;
    int frames=0;
    std::wstring prefs;
    void settings(bool save){
        if(save){
            std::ofstream file(prefs.c_str());
            file<<pet.coat<<' '<<pet.size<<' '<<systemPointer<<' '<<pet.autoVisit<<"\n";
            return;
        }
        // Preserve the coat from the earlier eight-coat Windows build or the
        // two-coat Win32 build. Only this version's own settings are written.
        DWORD coat=0,bytes=sizeof coat;
        if(RegGetValue(HKEY_CURRENT_USER,L"Software\\CatCursor",L"Coat",RRF_RT_REG_DWORD,nullptr,&coat,&bytes)==ERROR_SUCCESS
            && coat<std::size(coats))pet.coat=int(coat);
        std::ifstream in(prefs.c_str());
        int id=0,size=78;
        bool sys=false,automatic=false;
        if(in>>id>>size>>sys>>automatic){
            if(id>=0 && id<int(std::size(coats)))pet.coat=id;
            systemPointer=sys;pet.autoVisit=automatic;
        }else{
            auto path=prefs.substr(0,prefs.find_last_of(L'\\'))+L"\\preferences.txt";
            std::ifstream legacy(path.c_str());
            std::string old;
            if(legacy>>old>>size)pet.coat=old=="orange"?1:0;
        }
        if(size==55||size==78||size==116)pet.size=size;
    }
    void pause(){
        paused=!paused;held=pet.drag=false;
        if(paused){
            wcscpy_s(tray.szTip,L"猫猫光标 · 已暂停");
            Shell_NotifyIcon(NIM_MODIFY,&tray);
            laser.set(0);display->hide();
        }else{
            pet.screen=nullptr;dirty=true;report=-1;
        }
    }
    void menu(){
        HMENU m=CreatePopupMenu();
        auto add=[&](UINT id,const wchar_t* name,bool on=false){
            AppendMenu(m,MF_STRING|(on?MF_CHECKED:0),id,name);
        };
        for(UINT i=0;i<std::size(coats);++i)add(i+100,coats[i].name,pet.coat==int(i));
        AppendMenu(m,MF_SEPARATOR,0,nullptr);
        add(55,L"小",pet.size==55);add(78,L"中",pet.size==78);add(116,L"大",pet.size==116);
        AppendMenu(m,MF_SEPARATOR,0,nullptr);
        add(6,L"保留系统指针",systemPointer);
        add(7,L"和蝴蝶玩");
        add(8,L"空闲时自动追蝶",pet.autoVisit);
        add(3,paused?L"恢复猫猫光标":L"暂停并恢复系统指针");add(4,L"退出");
        POINT p{};GetCursorPos(&p);SetForegroundWindow(control);
        int id=TrackPopupMenu(m,TPM_RETURNCMD|TPM_RIGHTBUTTON,p.x,p.y,0,control,nullptr);
        DestroyMenu(m);PostMessage(control,WM_NULL,0,0);
        if(id==3)pause();
        if(id==4)quit=true;
        if(id==6)systemPointer=!systemPointer;
        if(id==7 && !paused){pet.last=p;pet.visit(now());}
        if(id==8)pet.autoVisit=!pet.autoVisit;
        if(id>=100 && id<100+int(std::size(coats)))pet.coat=id-100;
        if(id==55||id==78||id==116)pet.size=id;
        if(id>=6 && id!=7)settings(true);
        dirty=redraw=true;
    }
    void input(HRAWINPUT h){
        if(paused||test.enabled)return;
        RAWINPUT ri{};UINT len=sizeof(ri);
        if(GetRawInputData(h,RID_INPUT,&ri,&len,sizeof(RAWINPUTHEADER))==UINT(-1))return;
        if(ri.header.dwType==RIM_TYPEMOUSE)mouse(ri.data.mouse);
    }
    void mouse(const RAWMOUSE& m){
        auto f=m.usButtonFlags;
        if(!f && !(m.usFlags&MOUSE_MOVE_ABSOLUTE) && !m.lLastX && !m.lLastY)return;
        dirty=true;
        if(!f)return;
        double t=now();
        if(f&RI_MOUSE_LEFT_BUTTON_DOWN){
            GetCursorPos(&down);held=true;pet.play(clips::pawLeft,.42,t);
        }
        if(f&RI_MOUSE_LEFT_BUTTON_UP){held=false;pet.drop(t);}
        if(f&RI_MOUSE_RIGHT_BUTTON_DOWN)pet.play(clips::pawRight,.42,t);
        if(f&RI_MOUSE_MIDDLE_BUTTON_DOWN)pet.play(clips::pawBoth,.52,t);
        if(f&(RI_MOUSE_WHEEL|RI_MOUSE_HWHEEL)){
            if(pet.action.first!=clips::roll.first || t-pet.actionStart>=.64)pet.play(clips::roll,.64,t);
        }
    }
    static LRESULT CALLBACK proc(HWND w,UINT msg,WPARAM wp,LPARAM lp){
        auto self=reinterpret_cast<App*>(GetWindowLongPtr(w,GWLP_USERDATA));
        if(self)try{
            if(msg==WM_NCHITTEST && w==self->overlay)return HTTRANSPARENT;
            if(msg==WM_INPUT)self->input(reinterpret_cast<HRAWINPUT>(lp));
            if(msg==WM_DISPLAYCHANGE || (msg==WM_DPICHANGED && w==self->control) ||
               (msg==WM_POWERBROADCAST && wp==PBT_APMRESUMEAUTOMATIC)){
                self->pet.screen=nullptr;self->layout=self->dirty=true;
            }
            if(msg==WM_PAINT && w==self->overlay)self->checkDevice=true;
            if(msg==WM_TIMER && self->test.idle && w==self->control && wp==1){
                KillTimer(w,1);self->test.finishSleep();
                RAWMOUSE motion{};motion.lLastX=20;self->mouse(motion);
            }
            if(msg==WM_APP+1 && !self->test.enabled){
                if(lp==WM_RBUTTONUP)self->menu();
                if(lp==WM_LBUTTONDBLCLK)self->pause();
            }
            if(msg==self->taskbar&&!self->test.enabled)Shell_NotifyIcon(NIM_ADD,&self->tray);
            if(msg==WM_CLOSE||(msg==WM_ENDSESSION && wp)){self->quit=true;return 0;}
        }catch(...){self->failed=self->quit=true;}
        return DefWindowProc(w,msg,wp,lp);
    }
    void init(HINSTANCE instance){
        pet.rig.init();clock.init();
        WNDCLASS cls{};
        cls.lpfnWndProc=proc;cls.hInstance=instance;cls.lpszClassName=L"CatCursor.Native";
        check(RegisterClass(&cls)!=0);
        auto window=[&](DWORD extra){
            HWND w=CreateWindowEx(WS_EX_TOOLWINDOW|extra,cls.lpszClassName,L"CatCursor",
                WS_POPUP,0,0,1,1,nullptr,nullptr,instance,nullptr);
            check(w!=nullptr);
            SetWindowLongPtr(w,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(this));
            return w;
        };
        control=window(0);
        overlay=window(WS_EX_NOACTIVATE|WS_EX_TRANSPARENT|WS_EX_LAYERED|WS_EX_TOPMOST|WS_EX_NOREDIRECTIONBITMAP);
        initDisplay();
        if(test.enabled)return;
        wchar_t folder[MAX_PATH]{};
        GetEnvironmentVariable(L"LOCALAPPDATA",folder,MAX_PATH);
        prefs=std::wstring(folder)+L"\\CatCursor";
        CreateDirectory(prefs.c_str(),nullptr);prefs+=L"\\smooth.txt";
        settings(false);
        laser.init();
        RAWINPUTDEVICE device{1,2,RIDEV_INPUTSINK,control};
        check(RegisterRawInputDevices(&device,1,sizeof(device))!=FALSE);
        tray.cbSize=sizeof(tray);tray.hWnd=control;tray.uID=1;
        tray.uFlags=NIF_MESSAGE|NIF_ICON|NIF_TIP;tray.uCallbackMessage=WM_APP+1;
        tray.hIcon=LoadIcon(instance,MAKEINTRESOURCE(101));
        wcscpy_s(tray.szTip,L"猫猫光标");
        check(Shell_NotifyIcon(NIM_ADD,&tray)!=FALSE);
    }
    ~App(){
        laser.set(0);
        if(tray.hWnd)Shell_NotifyIcon(NIM_DELETE,&tray);
        display.reset();
        if(overlay)DestroyWindow(overlay);
        if(control)DestroyWindow(control);
    }
    void initDisplay(){
        display.reset();
        display=std::make_unique<Display>();
        display->init(overlay);
        dirty=redraw=true;layout=false;
    }
    void updateTray(double t){
        ++frames;
        if(pet.asleep){
            if(report<0)return;
            wcscpy_s(tray.szTip,L"猫猫光标 · 睡眠中");
        }else if(report<0){
            wcscpy_s(tray.szTip,L"猫猫光标");
        }else{
            if(t-report<2)return;
            swprintf_s(tray.szTip,L"猫猫光标 · %.1f FPS",frames/(t-report));
        }
        Shell_NotifyIcon(NIM_MODIFY,&tray);
        frames=0;report=pet.asleep?-1:t;
    }
    void render(double t){
        auto& d=*display;
        double scale=pet.scale(),tick=d.slow()?1./45:clock.interval;
        bool hasBall=pet.drag || t-pet.released<.9;
        auto props=[](const Pet& state,double time,int kind){
            Frame f{};
            if(kind==1){
                f.options.z=float(state.spin);
                f.options.w=state.drag?1.f:float(unit((.9-time+state.released)*2));
            }else{
                f.options.z=float(time-state.lastVisit);
                f.options.w=float(smooth((4.7-time+state.lastVisit)*4));
            }
            return f;
        };
        bool single=pet.asleep || d.gpu.software;
        int body=pet.asleep || !d.cat.advance(pet.frame,0,scale,t,tick) ? d.cat.batch(scale,0,tick,single) : 0;
        int toy=hasBall && !d.yarn.advance(props(pet,t,1),1,scale,t,tick) ? d.yarn.batch(scale,1,tick,single) : 0;
        int wings=pet.visiting && !d.butterfly.advance(props(pet,t,2),2,scale,t,tick) ? d.butterfly.batch(scale,2,tick,single) : 0;
        if(body || toy || wings){
            Pet next=pet;
            POINT p=pet.last;
            for(int i=0;i<std::max({body,toy,wings});++i){
                double future=t+i*tick;
                if(i && !pet.asleep){
                    POINT estimate{p.x+LONG(std::round(pet.inputX*i*tick)),p.y+LONG(std::round(pet.inputY*i*tick))};
                    next.step(estimate,future,tick);
                }
                if(i<body)d.cat.frames[i]=next.frame;
                if(i<toy)d.yarn.frames[i]=props(next,future,1);
                if(i<wings)d.butterfly.frames[i]=props(next,future,2);
            }
            if(body)d.cat.upload(d.gpu,d.factory.Get(),scale,0,t,body);
            if(toy)d.yarn.upload(d.gpu,d.factory.Get(),scale,1,t,toy);
            if(wings)d.butterfly.upload(d.gpu,d.factory.Get(),scale,2,t,wings);
        }
        d.cat.show(pet.x-d.origin.x,pet.y-d.origin.y,0);
        if(hasBall)d.yarn.show(pet.ballX-d.origin.x,pet.ballY-d.origin.y,1);
        else d.yarn.hide();
        if(pet.visiting)d.butterfly.show(pet.wingX-d.origin.x,pet.wingY-d.origin.y,2);
        else d.butterfly.hide();
        d.commit();
    }

    void run(){
        double last=-1,parkAt=-1;
        if(test.enabled)test.begin();
        while(!quit){
            MSG msg;
            for(int i=0;i<128 && PeekMessage(&msg,nullptr,0,0,PM_REMOVE);++i){
                if(msg.message==WM_QUIT){quit=true;break;}
                TranslateMessage(&msg);DispatchMessage(&msg);
            }
            if(quit)break;
            if(!test.enabled)check(WaitForSingleObject(laser.guard,0)==WAIT_TIMEOUT);
            if(checkDevice || layout){
                checkDevice=false;
                BOOL valid=FALSE;
                if(FAILED(display->compositor->CheckDeviceState(&valid)) || !valid ||
                    FAILED(display->gpu.device->GetDeviceRemovedReason()))initDisplay();
                if(layout){display->layout();layout=false;}
            }
            if(paused || (pet.asleep && !dirty)){
                // One delayed release after a long idle, then a fully blocking
                // wait. There is no periodic timer, mouse query or frame tick.
                DWORD timeout=INFINITE;
                if(!display->gpu.software && (!test.enabled || test.deep)){
                    // Avoid creating a new hardware context on short pauses.
                    constexpr double longIdle=15*60;
                    if(parkAt<0)parkAt=now()+(test.deep?.25:longIdle);
                    if(std::isfinite(parkAt))timeout=DWORD(std::ceil(std::max(0.,parkAt-now())*1000));
                }
                DWORD result=MsgWaitForMultipleObjectsEx(test.enabled?0:1,&laser.guard,timeout,QS_ALLINPUT,MWMO_INPUTAVAILABLE);
                check(result!=WAIT_FAILED && (test.enabled || result!=WAIT_OBJECT_0));
                if(result==WAIT_TIMEOUT){
                    parkAt=INFINITY;
                    try{
                        if(display->park()){
                            if(paused)hr(display->compositor->Commit());
                            else render(now());
                        }
                    }catch(const std::runtime_error&){initDisplay();}
                    if(test.deep)test.parked(control,*display);
                }
                continue;
            }
            double t=now();
            POINT p=pet.last;
            if(test.enabled){
                if(!test.sample(pet,t,p,*display))break;
            }else{
                if(dirty)GetCursorPos(&p);
                if(held && !(GetAsyncKeyState(VK_LBUTTON)&0x8000)){held=false;pet.drop(t);}
                if(held && std::hypot(p.x-down.x,p.y-down.y)>=6)pet.drag=true;
            }
            dirty=false;
            // Raw motion at a screen edge can keep arriving with an unchanged
            // cursor. Ignore those packets without scheduling a new sleep pose.
            if(!redraw && pet.asleep && pet.screen && !pet.visiting && !pet.drag &&
                p.x==pet.last.x && p.y==pet.last.y && t-pet.lastMove>=sleepAfter)continue;
            redraw=false;
            auto previous=pet.screen;
            pet.step(p,t,last<0 ? 1./120 : std::clamp(t-last,.0005,.05));
            if(previous!=pet.screen)clock.refresh(pet.screen);
            try{
                if(!pet.asleep){
                    parkAt=-1;
                    display->resume();
                }
                render(t);
            }
            catch(const std::runtime_error&){initDisplay();render(t);}
            if(test.enabled){
                if(!test.afterFrame(control,pet,t-last,now()-t,*display))break;
            }else{
                laser.set(systemPointer?0:pet.drag?2:1);
                updateTray(t);
            }
            last=t;
            if(!pet.asleep && !quit)clock.wait(last,display->slow());
        }
        check(!failed);
    }
};

int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,LPWSTR args,int){
    if(!wcsncmp(args,L"--guard ",8))return guardMain(args);
    if(!wcscmp(args,L"--restore"))return restoreScheme()?0:1;
    bool idle=!wcscmp(args,L"--benchmark-idle");
    bool deep=!wcscmp(args,L"--benchmark-standby");
    bool turns=!wcscmp(args,L"--benchmark-turns");
    bool test=idle || deep || turns || !wcscmp(args,L"--benchmark");
    HANDLE single=CreateMutex(nullptr,FALSE,test?L"Local\\CatCursor.Test":L"Local\\CatCursor.Windows");
    if(!single||GetLastError()==ERROR_ALREADY_EXISTS)return 2;
    if(FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)))return 1;
    int code=0;
    try{
        App app;
        app.test.idle=idle||deep;app.test.deep=deep;app.test.turns=turns;app.test.enabled=test;
        app.init(instance);app.run();
    }catch(...){
        code=1;
        if(!*args)MessageBox(nullptr,L"猫猫光标运行失败，已尝试恢复系统指针。",L"猫猫光标",MB_ICONERROR);
    }
    CoUninitialize();CloseHandle(single);return code;
}
