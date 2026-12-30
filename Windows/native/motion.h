#pragma once
#include "rig.h"
#include <shellscalingapi.h>

constexpr double sleepAfter=4.4;
struct Pet {
    Rig rig;
    Sample pose{},source{};
    Frame frame{};
    Clip current{-1,0,false},action{-1,0,false};
    HMONITOR screen=nullptr;
    RECT area{};
    int size=78,coat=0;
    double inputX=0,inputY=0;
    double dpi=1,x=0,y=0,heading=-pi/4,angular=0,vx=0,vy=0,speed=0,phase=0;
    double lastMove=0,actionStart=-10,duration=0,blendStart=-10,blendLength=0;
    double ballX=0,ballY=0,ballVx=0,ballVy=0,spin=0,released=-10;
    double lastTurn=-10,lastVisit=-120,wingX=0,wingY=0;
    int direction=0,turns=0;
    bool drag=false,asleep=false,autoVisit=false,visiting=false,visited=false;
    POINT last{};
    double scale()const{return size*dpi*.01;}
    void play(Clip c,double seconds,double t){
        action=c;actionStart=lastMove=t;duration=seconds;visiting=visited=false;
    }
    void drop(double t){
        if(!drag)return;
        drag=false;released=lastMove=t;
    }
    void visit(double t){
        if(drag)return;
        visiting=visited=true;lastVisit=t;duration=0;
    }
    void reset(POINT p,double t,HMONITOR monitor){
        screen=monitor;
        MONITORINFO info{};info.cbSize=sizeof(info);
        check(GetMonitorInfo(screen,&info)!=0);
        area=info.rcMonitor;
        UINT a=96,b=96;
        if(FAILED(GetDpiForMonitor(screen,MDT_EFFECTIVE_DPI,&a,&b)))a=96;
        dpi=a/96.;
        heading=-pi/4;
        x=p.x+25*scale();y=p.y-10*scale();last=p;lastMove=t;
        vx=vy=angular=speed=ballVx=ballVy=0;
        released=-10;current.first=-1;visiting=visited=asleep=false;
    }
    void step(POINT p,double t,double dt){
        // Work in body-length units. Project ground motion through a 22 degree
        // camera. The heading uses a critically damped spring, independent of Hz.
        if(!screen || p.x<area.left || p.x>=area.right || p.y<area.top || p.y>=area.bottom){
            auto monitor=MonitorFromPoint(p,MONITOR_DEFAULTTONEAREST);
            if(monitor!=screen)reset(p,t,monitor);
        }
        double s=scale(),dx=p.x-last.x,dy=p.y-last.y;
        inputX=dx/dt;inputY=dy/dt;
        bool moved=dx!=0 || dy!=0;
        if(moved){
            lastMove=t;visiting=visited=false;
            if(!drag && std::abs(dx)>3*dpi){
                int sign=dx>0?1:-1;
                if(sign!=direction){
                    turns=t-lastTurn<.2?turns+1:1;
                    direction=sign;lastTurn=t;
                    if(turns>=6 && t-actionStart>2){play(clips::spinFall,2.2,t);turns=0;}
                }
            }
        }
        last=p;
        double quiet=t-lastMove;
        if(autoVisit && !visited && !drag && quiet>=3.6 && t-lastVisit>90)visit(t);
        double tx=p.x,ty=p.y,flight=t-lastVisit;
        if(visiting){
            if(flight>4.7){visiting=false;lastMove=t-1.1;quiet=1.1;}
            else{
                double envelope=smooth(flight/.5)*smooth((4.7-flight)/.75);
                wingX=std::clamp(tx+s*envelope*126*std::sin(flight*2.9),area.left+20*s,area.right-20*s);
                wingY=std::clamp(ty-s*envelope*(54+34*std::cos(flight*4.4)),area.top+25*s,area.bottom-22*s);
                tx=wingX;ty=wingY+8*s;quiet=0;
            }
        }
        bool sleeping=quiet>=sleepAfter && !drag && !visiting && t-actionStart>=duration;
        if(asleep && !sleeping){
            // Do not interpret the entire nap as time elapsed in one simulation step.
            dt=std::min(dt,1./120);
            vx=vy=speed=angular=0;
        }
        asleep=sleeping;
        double velocityGain=1-std::exp(-dt/.037);
        vx+=velocityGain*(std::clamp(dx/(s*dt),-4000.,4000.)-vx);
        vy+=velocityGain*(std::clamp(dy/(s*dt),-4000.,4000.)-vy);
        double ux=(tx-x)/s,uz=(ty-y)/(s*elevSin);
        double reach=drag?51:36;
        double moving=std::hypot(vx,vy);
        double lead=.045+.070*smooth((moving-150)/270);
        lead=std::min(lead,reach*1.6/std::max(1.,std::hypot(vx,vy/elevSin)));
        double desired=heading;
        if(std::hypot(ux,uz)>6 || moving>25)desired=std::atan2(ux+vx*lead,uz+vy*lead/elevSin);
        if(quiet>.40 && !drag)desired=-pi/4;
        double turn=std::remainder(desired-heading,tau);
        if(std::abs(turn)>2.55 && angular*turn<0 && std::abs(angular)>1)turn-=std::copysign(tau,turn);
        constexpr double k=23;
        double decay=std::exp(-k*dt);
        double delta=turn-(turn+(k*turn-angular)*dt)*decay;
        angular=std::clamp((angular+k*(k*turn-angular)*dt)*decay,-17.,17.);
        heading=std::remainder(heading+std::clamp(delta,-17*dt,17*dt),tau);
        if(asleep){heading=-pi/4;angular=0;}
        double targetX=tx-s*reach*std::sin(heading);
        double targetY=ty-s*reach*elevSin*std::cos(heading);
        targetX=std::clamp(targetX,area.left+32*s,area.right-32*s);
        targetY=std::clamp(targetY,area.top+78*s,area.bottom-12*s);
        double distance=std::hypot(targetX-x,targetY-y);
        double rate=drag?38:quiet>.38?17:30;
        double advance=asleep||distance<.03?1:1-std::exp(-dt*rate);
        double step=distance*advance;
        x+=(targetX-x)*advance;y+=(targetY-y)*advance;
        speed+=(step/(s*dt)-speed)*(1-std::exp(-dt/.045));

        Clip clip=clips::idle;
        double progress=t*.25;
        if(drag){clip=clips::stretch;progress=t/2.8;}
        else if(t-actionStart<duration){clip=action;progress=(t-actionStart)/duration;}
        else if(asleep){clip=clips::sleep;progress=0;}
        else if(quiet>=2.3){clip=clips::lieDown;progress=(quiet-2.3)/2.1;}
        else if(quiet>=1.1){clip=clips::sit;progress=(quiet-1.1)/4;}
        else if(speed>(current.first==clips::idle.first?20:9)){
            bool running=speed>(current.first==clips::run.first?130:185);
            clip=running?clips::run:clips::walk;
            double cycles=running?std::clamp(speed/110,1.6,4.6):std::clamp(speed/44,.45,3.5);
            phase=std::fmod(phase+cycles*dt,1.);progress=phase;
        }
        if(clip.first!=current.first){
            source=pose;blendStart=t;
            blendLength=(current.first<0 || asleep)?0:clip.first==action.first?.055:.11;
            current=clip;
        }
        auto next=rig.sample(clip,progress);
        if(t-blendStart<blendLength)pose=mixPose(source,next,float(smooth((t-blendStart)/blendLength)));
        else pose=next;
        frame.project(pose,heading,coat);
        if(drag){
            ballVx+=velocityGain*(std::clamp(dx/dt,-1100*s,1100*s)-ballVx);
            ballVy+=velocityGain*(std::clamp(dy/dt,-1100*s,1100*s)-ballVy);
            ballX=p.x;ballY=p.y+16*s;
        }else if(t-released<.9){
            ballVx*=std::exp(-5*dt);ballVy*=std::exp(-5*dt);
            ballX+=ballVx*dt;ballY+=ballVy*dt;
        }
        if(drag || t-released<.9)spin=std::fmod(spin+std::hypot(ballVx,ballVy)*dt/(17*s),tau);
    }
};
