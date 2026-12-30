#pragma once
#include <fstream>
#include <vector>

// Benchmarks use the live renderer and scheduler without the tray, mouse
// registration or system pointer replacement. They never record real input.
struct Benchmark {
    bool enabled=false,idle=false,moved=false,turns=false,deep=false;
    double start=0,cpuStart=0,sleepTime=0,sleepCpu=0;
    ULONG64 cycleStart=0,sleepCycles=0;
    int frames=0,asleepFrames=0,wakeFrames=0;
    double firstUpdate=0,restoredAt=0,slowest=0;
    std::vector<double> intervals,costs;
    static double cpuSeconds(){
        FILETIME created,exited,kernel,user;
        check(GetProcessTimes(GetCurrentProcess(),&created,&exited,&kernel,&user)!=FALSE);
        auto seconds=[](FILETIME f){return ((ULONGLONG(f.dwHighDateTime)<<32)|f.dwLowDateTime)*1e-7;};
        return seconds(kernel)+seconds(user);
    }
    static ULONG64 cycles(){
        ULONG64 count=0;
        check(QueryProcessCycleTime(GetCurrentProcess(),&count)!=FALSE);
        return count;
    }
    void begin(){start=now();cpuStart=cpuSeconds();cycleStart=cycles();}
    void parked(HWND control,const Display& d){
        check(d.parked && d.gpu.software);
        hr(d.compositor->WaitForCommitCompletion());
        begin();
        check(SetTimer(control,1,60000,nullptr)!=0);
    }
    void finishSleep(){
        sleepTime=now()-start;sleepCpu=cpuSeconds()-cpuStart;moved=true;
        sleepCycles=cycles()-cycleStart;
    }
    static void report(std::ofstream& out,double elapsed,double cpu){
        DWORD cores=GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
        out<<" cpu_ms "<<cpu*1000<<" cpu_percent "<<100*cpu/elapsed/cores<<"\n";
        out.flush();check(out.good());
    }
    bool sample(Pet& pet,double t,POINT& p,const Display& d){
        if(idle){
            double dt=t-start-sleepTime;
            p={moved?720L:700L,600};
            if(deep && moved && wakeFrames)p.x+=LONG(120*std::sin(dt*6));
            return true;
        }
        double u=t-start;
        if(u>=10){
            double cpu=cpuSeconds()-cpuStart;
            check(!intervals.empty());
            std::sort(intervals.begin(),intervals.end());
            std::sort(costs.begin(),costs.end());
            auto n=intervals.size();
            size_t missed=std::count_if(intervals.begin(),intervals.end(),[&](double ms){
                return ms>1.5*intervals[n/2];
            });
            std::ofstream out(turns?"benchmark-turns.txt":"benchmark.txt");
            out<<"seconds "<<u<<" frames "<<frames<<" fps "<<frames/u
               <<" median_ms "<<intervals[n/2]<<" p95_ms "<<intervals[n*95/100]
               <<" p99_ms "<<intervals[n*99/100]<<" max_ms "<<intervals.back()
               <<" pose_batches "<<d.cat.submissions<<" yarn_batches "<<d.yarn.submissions<<" late_frames "<<missed<<" render_p95_ms "<<costs[costs.size()*95/100];
            report(out,u,cpu);
            return false;
        }
        p={LONG(700+350*sin(u*4)),LONG(600+210*sin(u*6))};
        if(turns){
            // A rapidly reversing path with sharp corners and intermittent
            // flicks, to exercise pose invalidation rather than just cache hits.
            double x=std::abs(std::remainder(u*4.3,2.));
            p={LONG(535+330*x),LONG(500+64*std::sin(u*29)+45*std::sin(u*4))};
            if(std::fmod(u,1.)<.06)p.x+=80;
        }
        pet.drag=u>=3&&u<6;
        if(u>=6 && pet.released<0)pet.released=t;
        pet.coat=u>=7?1:3;
        if(u>=8 && pet.actionStart<0)pet.play(clips::roll,.64,t);
        return true;
    }
    bool afterFrame(HWND control,const Pet& pet,double dt,double cost,const Display& d){
        if(frames)intervals.push_back(dt*1000);
        costs.push_back(cost*1000);
        ++frames;
        if(!idle)return true;
        if(moved){
            double wake=now()-start-sleepTime;
            if(!wakeFrames){firstUpdate=wake;check(!pet.asleep && pet.last.x==720);}
            else slowest=std::max(slowest,dt);
            ++wakeFrames;
            if(!d.gpu.software && !restoredAt)restoredAt=wake;
            if(deep && wake<1.5)return true;
            int extra=frames-asleepFrames-wakeFrames;
            bool woke=!pet.asleep && (!deep || restoredAt>0);
            std::ofstream out(deep?"benchmark-standby.txt":"benchmark-idle.txt");
            out<<"sleep_seconds "<<sleepTime<<" idle_frames "<<extra<<" woke "<<woke
               <<" sleep_cycles "<<sleepCycles<<" first_update_ms "<<firstUpdate*1000;
            if(deep)out<<" gpu_ready_ms "<<restoredAt*1000<<" wake_frames "<<wakeFrames
                       <<" wake_seconds "<<wake<<" longest_interval_ms "<<slowest*1000;
            report(out,sleepTime,sleepCpu);
            check(asleepFrames && !extra && woke && sleepTime>=(deep?59.9:14.9));
            return false;
        }
        if(pet.asleep && !asleepFrames){
            asleepFrames=frames;
            if(deep){check(!d.gpu.software);return true;}
            begin();
            check(SetTimer(control,1,15000,nullptr)!=0);
        }
        return true;
    }
};
