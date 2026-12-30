#define NOMINMAX
#include <windows.h>
#include <shellapi.h>
#include <shellscalingapi.h>
#include <chrono>
#include <string>
#include <fstream>
#include "graphics.h"
#include "laser.h"

constexpr double pi=3.141592653589793, tau=2*pi, interval=1./60;
constexpr double sleepAfter=4.4;
double now(){
    using namespace std::chrono;
    static auto start=steady_clock::now();
    return duration<double>(steady_clock::now()-start).count();
}
struct Pet {
    Atlas atlas;
    Layer cat,yarn;
    HMONITOR screen=nullptr;
    RECT area{};
    double dpi=1,x=0,y=0,angle=-pi/4,phase=0,lastMove=0,actionTime=-10;
    double ballX=0,ballY=0,vx=0,vy=0,spin=0,released=-10,wake=-10;
    double lastTurn=-10;
    int direction=0,turns=0;
    int size=78;
    bool orange=false,drag=false;
    POINT last{};
    Clip action{};
    double duration=0;

    void play(Clip clip,double seconds,double t){
        action=clip;duration=seconds;actionTime=t;lastMove=t;wake=-10;
    }
    void drop(double t){
        if(!drag)return;
        drag=false; released=t; lastMove=t;
    }
    static int frame(Clip c,double yaw,double progress){
        int d=(int(std::round(yaw*c.dirs/tau))%c.dirs+c.dirs)%c.dirs;
        return c.first+d*c.count+std::clamp(int(progress*c.count),0,c.count-1);
    }
    double render(POINT p,double t,double dt){
        auto monitor=MonitorFromPoint(p,MONITOR_DEFAULTTONEAREST);
        bool changed=monitor!=screen;
        if(changed){
            screen=monitor;
            MONITORINFO info{};info.cbSize=sizeof(info);
            GetMonitorInfo(screen,&info);area=info.rcMonitor;
            UINT a=96,b=96;GetDpiForMonitor(screen,MDT_EFFECTIVE_DPI,&a,&b);
            dpi=a/96.;
        }
        double s=dpi*size/100.;
        if(changed){
            x=p.x+36*s;y=p.y-10*s;last=p;lastMove=t;
            released=-10;vx=vy=0;
        }
        double dx=p.x-last.x,dy=p.y-last.y;
        if(dx||dy){
            if(t-lastMove>=sleepAfter)wake=t;
            lastMove=t;
            if(!drag && std::abs(dx)>6*dpi){
                int sign=dx>0?1:-1;
                if(sign!=direction){
                    turns=t-lastTurn<.19?turns+1:1;
                    direction=sign;lastTurn=t;
                    if(turns>=6 && t-actionTime>2){
                        play(black_spinFall,2.2,t);turns=0;
                    }
                }
            }
        }
        last=p;
        double quiet=t-lastMove;
        double ax=p.x-x,ay=p.y-y;
        double dist=std::hypot(ax,ay);
        double desired=angle;
        if(dist>6*s)desired=std::atan2(ax,ay/.55);
        if(quiet>.35&&!drag)desired=-pi/4;
        // The menu or a suspended desktop can skip the entire settling motion.
        bool sleeping=quiet>=sleepAfter && !drag;
        angle=sleeping ? desired :
            std::remainder(angle+std::clamp(std::remainder(desired-angle,tau),-14*dt,14*dt),tau);
        double gap=(drag?48:36)*s;
        double tx=p.x-gap*std::sin(angle),ty=p.y-gap*.42*std::cos(angle);
        tx=std::clamp(tx,area.left+32*s,area.right-32*s);
        ty=std::clamp(ty,area.top+80*s,area.bottom-12*s);
        double speed=std::hypot(tx-x,ty-y)/s;
        double follow=1-std::exp(-dt*(drag?28:15));
        x+=(tx-x)*follow;y+=(ty-y)*follow;
        if(sleeping||speed<.3){x=tx;y=ty;}
        Clip clip=black_idle;
        double progress=std::fmod(t/4,1.),period=interval;
        // Once tracking has settled, wait for the next baked pose or state change.
        auto nextPose=[&](double seconds,double until){
            double frameTime=seconds/clip.count;
            return std::min(until-quiet,(1-std::fmod(progress*clip.count,1.))*frameTime);
        };
        if(drag){
            clip=black_stretch;progress=std::fmod(t/2.8,1.);
        }else if(t-actionTime<duration){
            clip=action;progress=(t-actionTime)/duration;
        }else if(t-wake<.32 && speed<45){
            clip=black_wake;progress=(t-wake)/.32;
        }else if(sleeping){
            clip=black_sleep;progress=0;period=0; // Leave the last image on screen, disarm the timer.
        }else if(quiet>=2.3){
            clip=black_lieDown;progress=(quiet-2.3)/2.1;
            period=nextPose(2.1,sleepAfter);
        }else if(quiet>=1.1){
            clip=black_sit;progress=(quiet-1.1)/4;
            period=nextPose(4,2.3);
        }else if(speed>2.5){
            clip=speed>20?black_run:black_walk;
            phase=std::fmod(phase+dt*(speed>20?2.27:1.39),1.);
            progress=phase;
        }else if(quiet>.35 && speed<.3 && angle==desired){
            period=nextPose(4,1.1);
        }
        int id=frame(clip,angle,progress)+(orange?coatOffset:0);
        Sprite body{id,LONG(std::round(x)),LONG(std::round(y))},toy;
        if(drag || t-released<.9){
            if(drag){
                vx=std::clamp(.65*vx+.35*dx/dt,-1100*s,1100*s);
                vy=std::clamp(.65*vy+.35*dy/dt,-1100*s,1100*s);
                ballX=p.x;ballY=p.y+16*s;
            }else{
                vx*=std::exp(-5*dt);vy*=std::exp(-5*dt);
                ballX+=vx*dt;ballY+=vy*dt;
            }
            spin=std::fmod(spin+std::hypot(vx,vy)*dt/(tau*17*s),1.);
            int alpha=drag?255:int(255*std::min(1.,(.9-t+released)*2));
            toy={frame(ball,0,spin),LONG(std::round(ballX)),LONG(std::round(ballY)),alpha};
            period=interval;
        }
        // A fast jump after release may put the ball far from the cat. Keep
        // two small windows in that case instead of allocating a screen-sized DIB.
        if(toy.id>=0 && (std::abs(toy.x-body.x)>256 || std::abs(toy.y-body.y)>256)){
            cat.show(atlas,s/2,body);
            yarn.show(atlas,s/2,toy);
        }else{
            yarn.hide();
            cat.show(atlas,s/2,body,toy);
        }
        return period;
    }
};

// Both benchmarks use the regular message pump, timer and renderer. Neither
// installs the laser, changes preferences or moves the system pointer.
struct Benchmark {
    bool enabled=false,idle=false,moved=false;
    double start=0,cpuStart=0,shortest=1;
    double sleepTime=0,sleepCpu=0;
    int frames=0,asleepFrames=0;

    static double cpuSeconds(){
        FILETIME created,exited,kernel,user;
        check(GetProcessTimes(GetCurrentProcess(),&created,&exited,&kernel,&user)!=FALSE);
        auto seconds=[](FILETIME f){
            return ((ULONGLONG(f.dwHighDateTime)<<32)|f.dwLowDateTime)*1e-7;
        };
        return seconds(kernel)+seconds(user);
    }
    void begin(){start=now();cpuStart=cpuSeconds();}
    void finishSleep(){
        sleepTime=now()-start;
        sleepCpu=cpuSeconds()-cpuStart;
        moved=true;
    }
    void report(std::ofstream& out,double elapsed,double cpu){
        DWORD cores=GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
        out<<" cpu_ms "<<cpu*1000<<" cpu_percent "<<100*cpu/elapsed/cores<<"\n";
        out.flush();check(out.good());
    }
    bool sample(Pet& pet,double t,POINT& p){
        if(idle){
            p={moved?720L:700L,600};
            return true;
        }
        double u=t-start;
        if(u>=10){
            double cpu=cpuSeconds()-cpuStart;
            std::ofstream out("benchmark.txt");
            out<<"seconds "<<u<<" frames "<<frames<<" fps "<<frames/u
               <<" minimum_interval_ms "<<shortest*1000;
            report(out,u,cpu);
            check(shortest>=interval && frames>0);
            return false;
        }
        p={LONG(700+350*sin(u*4)),LONG(600+210*sin(u*6))};
        pet.drag=u>=3&&u<6;
        if(u>=6&&pet.released<0)pet.released=t;
        pet.orange=u>=7;
        if(u>=8&&pet.actionTime<0)pet.play(black_roll,.64,t);
        return true;
    }
    bool afterFrame(HWND control,const Pet& pet,double dt,double period){
        if(frames)shortest=std::min(shortest,dt);
        ++frames;
        if(!idle)return true;
        if(moved){
            int extra=frames-asleepFrames-1;
            bool woke=period>0 && pet.last.x==720 && pet.wake>=start;
            std::ofstream out("benchmark-idle.txt");
            out<<"sleep_seconds "<<sleepTime<<" idle_frames "<<extra<<" woke "<<woke;
            report(out,sleepTime,sleepCpu);
            check(asleepFrames && !extra && woke && sleepTime>=14.9);
            return false;
        }
        if(period==0 && !asleepFrames){
            asleepFrames=frames;
            begin();
            // Only the test schedules a synthetic move after 15 s of sleep.
            check(SetTimer(control,1,15000,nullptr)!=0);
        }
        return true;
    }
};

struct App {
    Pet pet;
    Laser laser;
    NOTIFYICONDATA tray{};
    HWND control=nullptr;
    HANDLE timer=nullptr;
    UINT taskbar=RegisterWindowMessage(L"TaskbarCreated");
    bool paused=false,held=false,dirty=true,quit=false,failed=false;
    Benchmark test;
    POINT down{};
    double report=0;
    int frames=0;
    std::wstring prefs;
    void settings(bool save){
        if(save){
            std::ofstream file(prefs.c_str());
            file<<(pet.orange?"orange":"black")<<"\n"<<pet.size<<"\n";
        }else{
            std::ifstream file(prefs.c_str());
            std::string coat;int s;
            if(file>>coat>>s){
                pet.orange=coat=="orange";
                if(s==55||s==78||s==116)pet.size=s;
            }
        }
    }
    void pause(){
        paused=!paused;held=pet.drag=false;
        if(paused){
            wcscpy_s(tray.szTip,L"猫猫光标 · 已暂停");
            Shell_NotifyIcon(NIM_MODIFY,&tray);
            laser.set(0);pet.cat.hide();pet.yarn.hide();
        }else{
            pet.screen=nullptr;dirty=true;
        }
    }
    void menu(){
        HMENU m=CreatePopupMenu();
        auto add=[&](UINT id,const wchar_t* name,bool on=false){
            AppendMenu(m,MF_STRING|(on?MF_CHECKED:0),id,name);
        };
        add(1,L"黑猫",!pet.orange);add(2,L"橘猫",pet.orange);
        AppendMenu(m,MF_SEPARATOR,0,nullptr);
        add(55,L"小",pet.size==55);add(78,L"中",pet.size==78);add(116,L"大",pet.size==116);
        AppendMenu(m,MF_SEPARATOR,0,nullptr);
        add(3,paused?L"恢复猫猫光标":L"暂停并恢复系统指针");add(4,L"退出");
        POINT p{};GetCursorPos(&p);SetForegroundWindow(control);
        int id=TrackPopupMenu(m,TPM_RETURNCMD|TPM_RIGHTBUTTON,p.x,p.y,0,control,nullptr);
        DestroyMenu(m);PostMessage(control,WM_NULL,0,0);
        if(id==3)pause();
        if(id==4)quit=true;
        if(id==1||id==2)pet.orange=id==2;
        if(id==55||id==78||id==116)pet.size=id;
        if(id)settings(true);
        dirty=true;
    }
    void input(HRAWINPUT h){
        if(paused||test.enabled)return;
        RAWINPUT ri{};UINT len=sizeof(ri);
        if(GetRawInputData(h,RID_INPUT,&ri,&len,sizeof(RAWINPUTHEADER))==UINT(-1))return;
        if(ri.header.dwType==RIM_TYPEMOUSE)mouse(ri.data.mouse);
    }
    void mouse(const RAWMOUSE& m){
        auto f=m.usButtonFlags;
        // Absolute input can move to (0,0). Coalesce motion until the next frame.
        if(!f && !(m.usFlags&MOUSE_MOVE_ABSOLUTE) && !m.lLastX && !m.lLastY)return;
        dirty=true;
        if(!f)return;
        double t=now();
        if(f&RI_MOUSE_LEFT_BUTTON_DOWN){
            GetCursorPos(&down);held=true;pet.play(black_pawLeft,.42,t);
        }
        if(f&RI_MOUSE_LEFT_BUTTON_UP){held=false;pet.drop(t);laser.set(1);}
        if(f&RI_MOUSE_RIGHT_BUTTON_DOWN)pet.play(black_pawRight,.42,t);
        if(f&RI_MOUSE_MIDDLE_BUTTON_DOWN)pet.play(black_pawBoth,.52,t);
        if(f&(RI_MOUSE_WHEEL|RI_MOUSE_HWHEEL)){
            if(pet.action.first!=black_roll.first || t-pet.actionTime>=.64)
                pet.play(black_roll,.64,t);
        }
    }
    static LRESULT CALLBACK proc(HWND w,UINT msg,WPARAM wp,LPARAM lp){
        auto self=reinterpret_cast<App*>(GetWindowLongPtr(w,GWLP_USERDATA));
        if(self)try{
            if(msg==WM_INPUT)self->input(reinterpret_cast<HRAWINPUT>(lp));
            if(msg==WM_DISPLAYCHANGE || (msg==WM_DPICHANGED && w==self->control) ||
               (msg==WM_POWERBROADCAST && wp==PBT_APMRESUMEAUTOMATIC)){
                self->pet.screen=nullptr;self->dirty=true;
            }
            if(msg==WM_TIMER && self->test.idle && w==self->control && wp==1){
                KillTimer(w,1);
                self->test.finishSleep();
                RAWMOUSE motion{};motion.lLastX=20;
                self->mouse(motion);
            }
            if(msg==WM_APP+1){
                if(lp==WM_RBUTTONUP)self->menu();
                if(lp==WM_LBUTTONDBLCLK)self->pause();
            }
            if(msg==self->taskbar&&!self->test.enabled)Shell_NotifyIcon(NIM_ADD,&self->tray);
            if(msg==WM_CLOSE||msg==WM_ENDSESSION){self->quit=true;return 0;}
        }catch(...){self->failed=self->quit=true;}
        return DefWindowProc(w,msg,wp,lp);
    }
    void init(HINSTANCE instance){
        pet.atlas.init();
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
        DWORD overlay=WS_EX_NOACTIVATE|WS_EX_TRANSPARENT|WS_EX_LAYERED|WS_EX_TOPMOST;
        pet.cat.hwnd=window(overlay);pet.yarn.hwnd=window(overlay);
        timer=CreateWaitableTimerEx(nullptr,nullptr,CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,TIMER_ALL_ACCESS);
        if(!timer)timer=CreateWaitableTimer(nullptr,FALSE,nullptr);
        check(timer!=nullptr);
        if(test.enabled)return;
        wchar_t folder[MAX_PATH]{};
        GetEnvironmentVariable(L"LOCALAPPDATA",folder,MAX_PATH);
        prefs=std::wstring(folder)+L"\\CatCursor";
        CreateDirectory(prefs.c_str(),nullptr);prefs+=L"\\preferences.txt";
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
        if(timer)CloseHandle(timer);
        for(auto w:{pet.cat.hwnd,pet.yarn.hwnd,control})if(w)DestroyWindow(w);
    }
    void setDeadline(double deadline){
        if(deadline<0){
            check(CancelWaitableTimer(timer)!=FALSE);
            return;
        }
        LARGE_INTEGER due;
        due.QuadPart=-std::max(1LL,(long long)std::ceil((deadline-now())*1e7));
        check(SetWaitableTimer(timer,&due,0,nullptr,nullptr,FALSE)!=FALSE);
    }
    void updateTray(double t,bool asleep){
        ++frames;
        if(asleep){
            if(report<0)return;
            wcscpy_s(tray.szTip,L"猫猫光标 · 睡眠中");
        }else if(report<0){
            wcscpy_s(tray.szTip,L"猫猫光标");
        }else{
            if(t-report<2)return;
            swprintf_s(tray.szTip,L"猫猫光标 · %.1f FPS",frames/(t-report));
        }
        Shell_NotifyIcon(NIM_MODIFY,&tray);
        frames=0;report=asleep?-1:t;
    }
    void run(){
        double last=-1,deadline=-1,armed=-1;
        HANDLE waits[]{timer,laser.guard};
        int count=test.enabled?1:2;
        if(test.enabled)test.begin();
        while(!quit){
            MSG msg;
            for(int i=0;i<64 && PeekMessage(&msg,nullptr,0,0,PM_REMOVE);++i){
                if(msg.message==WM_QUIT){quit=true;break;}
                TranslateMessage(&msg);DispatchMessage(&msg);
            }
            if(quit)break;
            double t=now();
            if(paused)deadline=-1;
            else if(dirty)deadline=std::max(0.,last+interval);
            if(deadline>=0 && t>=deadline){
                POINT p=pet.last;
                if(test.enabled){
                    if(!test.sample(pet,t,p))break;
                }else{
                    // RIDEV_INPUTSINK delivers motion even when another app has focus.
                    // Animation-only ticks reuse the last sampled screen position.
                    if(dirty)GetCursorPos(&p);
                    if(held && !(GetAsyncKeyState(VK_LBUTTON)&0x8000)){
                        held=false;pet.drop(t);
                    }
                    if(held && std::hypot(p.x-down.x,p.y-down.y)>=3)pet.drag=true;
                }
                dirty=false;
                double period=pet.render(p,t,std::clamp(t-last,.001,.1));
                if(test.enabled){
                    if(!test.afterFrame(control,pet,t-last,period))break;
                }else{
                    laser.set(pet.drag?2:1);
                    updateTray(t,period==0);
                }
                last=t;
                deadline=period>0 ? t+std::max(interval,period) : -1;
            }
            // With no deadline, only input, a Windows message or guard exit can wake us.
            if(armed!=deadline){setDeadline(deadline);armed=deadline;}
            DWORD result=MsgWaitForMultipleObjectsEx(count,waits,INFINITE,QS_ALLINPUT,MWMO_INPUTAVAILABLE);
            if(result==WAIT_OBJECT_0)armed=-1;
            check(result!=WAIT_FAILED && (test.enabled || result!=WAIT_OBJECT_0+1));
        }
        check(!failed);
    }
};

int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,LPWSTR args,int){
    if(!wcsncmp(args,L"--guard ",8))return guardMain(args);
    if(!wcscmp(args,L"--restore"))return restoreScheme()?0:1;
    HANDLE single=CreateMutex(nullptr,FALSE,L"Local\\CatCursor.Windows");
    if(!single||GetLastError()==ERROR_ALREADY_EXISTS)return 2;
    if(FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)))return 1;
    int code=0;
    try{
        App app;
        app.test.idle=!wcscmp(args,L"--benchmark-idle");
        app.test.enabled=app.test.idle || !wcscmp(args,L"--benchmark");
        app.init(instance);app.run();
    }catch(...){
        code=1;
        if(!*args)MessageBox(nullptr,L"猫猫光标运行失败，已尝试恢复系统指针。",L"猫猫光标",MB_ICONERROR);
    }
    CoUninitialize();CloseHandle(single);return code;
}
