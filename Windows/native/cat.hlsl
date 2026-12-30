// Orthographic implicit surfaces. Keep the 3-D part positions so turns, eye
// visibility, tucked paws, tail overlaps and markings all change continuously.
struct Primitive {float4 p,q,depth;};
cbuffer Model : register(b0) {
    float4 viewport,options,eyes,effects,headX,headY,headZ,back,fur,rim,eye,pupil,stripe,bounds;
    Primitive prim[61];
};
float4 vertex(uint id:SV_VertexID):SV_Position {
    return float4(id==1 ? 3 : -1, id==2 ? -3 : 1,0,1);
}
static const float3 sticker=float3(246,246,243)/255.;
static const float3 white=float3(255,250,239)/255.;
static const float3 ink=float3(40,39,50)/255.;
float sq(float x){return x*x;}
float smin(float a,float b,float k){
    float u=max(0,k-abs(a-b));
    return min(a,b)-u*u*(.25/k);
}
float cover(float d,float aa){return saturate(.5-d/aa);}
float oval(float2 p,float2 r){return (length(p/r)-1)*min(r.x,r.y);}
float segment(float2 p,float2 a,float2 b,out float t){
    float2 v=b-a;
    t=saturate(dot(p-a,v)/max(.001,dot(v,v)));
    return length(p-a-v*t);
}
float4 ball(float2 p,float aa){
    float turn=options.z,fade=options.w;
    float l=length(p);
    float x=cos(turn)*p.x+sin(turn)*p.y;
    float y=-sin(turn)*p.x+cos(turn)*p.y;
    float z=sqrt(max(0,17*17-l*l));
    float line1=abs(frac((x+.31*z)/5.2+.5)-.5)*5.2;
    float line2=abs(frac((y-.32*z)/5.2+.5)-.5)*5.2;
    float edge=abs(y-.21*x)<8 ? line2 : line1;
    float3 col=lerp(float3(.91,.71,.23),float3(.72,.5,.11),cover(edge-.9,aa));
    float t;
    float tail=segment(p,float2(0,8),float2(19,17),t);
    tail=min(tail,segment(p,float2(19,17),float2(33,11+sin(turn)*4),t));
    float a=cover(min(l-20,tail-3.4),aa)*fade;
    col=lerp(lerp(sticker,float3(.91,.71,.23),cover(tail-1.1,aa)),col,cover(l-17,aa));
    return float4(col*a,a);
}
float4 butterfly(float2 p,float aa){
    float w=.32+.68*abs(sin(options.z*17));
    float2 q=float2(abs(p.x)/w,p.y);
    float d=min(oval(q-float2(6,-4),float2(6,5)),oval(q-float2(5,3),float2(4,4)));
    float body=oval(p,float2(1.1,5));
    float a=cover(min(d,body)-1.8,aa)*options.w;
    float3 col=lerp(sticker,ink,cover(min(d,body)-.6,aa));
    col=lerp(col,lerp(float3(.99,.40,.13),float3(1,.82,.32),saturate(.5+q.y*.08)),cover(d+.65,aa));
    return float4(col*a,a);
}
float4 pixel(float4 sv:SV_Position):SV_Target{
    float2 p=(sv.xy-viewport.xy)*viewport.z;
    float aa=viewport.z*1.35;
    if(options.y==1) return ball(p,aa);
    if(options.y==2) return butterfly(p,aa);

    float2 mid=(prim[0].p.xy+prim[5].p.xy)*.5;
    float2 ground=float2(mid.x+9,2);
    float shadow=exp2(-dot((p-ground)/float2(27,7),(p-ground)/float2(27,7))*1.5)*.18*effects.x;
    float3 h=prim[46].p.xyz;
    float torso=100,legs=100,tail=100,head=100,ear=100,depth=-1000;
    int hit=-1;
    float partDist=100,tailAt=0;
    float2 q=p-h.xy;
    // Skip distant pixels before testing individual limb sections.
    [branch] if(any(p<bounds.xy)||any(p>bounds.zw))return float4(0,0,0,shadow);
    [loop] for(int i=0;i<=46;++i){
        Primitive s=prim[i];
        float2 v=p-s.p.xy;
        float vv=dot(v,v);
        if(vv>s.q.w*2.3+90) continue;
        float r=dot(s.q.xyz,float3(v.x*v.x,v.x*v.y,v.y*v.y));
        float d=(sqrt(max(0,r))-1)*s.p.w;
        float z=s.p.z+dot(s.depth.xy,v)+s.depth.z*sqrt(saturate(1-r));
        if(i<9)torso=smin(torso,d,1.9);
        else if(i<33)legs=smin(legs,d,1.55);
        else if(i<46)tail=min(tail,d);
        else head=d;
        if(d<aa*.38 && z>depth){depth=z;hit=i;partDist=d;}
    }
    // A tapered link spans adjacent tail joints even when foreshortened.
    [loop] for(int j=34;j<=45;++j){
        float4 a=prim[j-1].p,b=prim[j].p;
        float t;
        float d=segment(p,a.xy,b.xy,t)-lerp(a.w,b.w,t);
        float r=lerp(a.w,b.w,t);
        float z=lerp(a.z,b.z,t)+sqrt(max(0,r*r-sq(max(0,d+r))));
        if(d<=tail+.001){tailAt=j-34+t;tail=min(tail,d);}
        if(d<aa && z>=depth-.001){depth=z;hit=j;partDist=d;}
    }
    [unroll] for(int side=0;side<2;++side){
        int base=47+7*side;
        float4 a=prim[base].p,b=prim[base+5].p;
        float t;
        float2 start=lerp(a.xy,b.xy,.07),endPt=lerp(b.xy,h.xy,.24);
        float d=segment(p,start,endPt,t)-lerp(1.7,b.w+.6,t);
        ear=min(ear,d);
    }
    float outline=smin(smin(torso,legs,3.2),smin(head,ear,4.6),4);
    outline=min(outline,tail);
    float alpha=cover(outline-3.1,aa);
    if(alpha<=0)return float4(0,0,0,shadow);
    int coat=(int)options.x;
    bool bib=coat==3 || coat==4;
    bool multi=coat==4 || coat==5;
    float3 col=fur.rgb;
    float edge=100;
    if(hit>=0 && outline<aa){
        float3 pos=float3(p,depth);
        if(hit==46){
            float3 r=pos-h;
            float3 local=float3(dot(r,headX.xyz),dot(r,headY.xyz),dot(r,headZ.xyz))*1.5625;
            float2 face=float2(abs(local.x),local.y);
            if(multi){
                float mark=oval(face-float2(14,10),float2(15,17));
                if(local.z>0)col=lerp(col,coat==4 && local.x>0 ? float3(.92,.54,.21):ink,cover(mark,aa));
            }
            if(bib && local.z>5){
                float patchDist=min(oval(face-float2(0,-10),float2(15,10)),oval(face-float2(0,1),float2(4.7,10)));
                col=lerp(col,white,cover(patchDist,aa));
            }
            if(stripe.w>0){
                edge=min(oval(face-float2(0,13),float2(1.6,5.8)),oval(face-float2(5.8,12.6),float2(1.4,5)));
                if(face.x>14)edge=min(edge,oval(float2(local.z-10,abs(local.y+5)-2.1),float2(6,1.25)));
                col=lerp(col,stripe.rgb,cover(edge,aa));
            }
            if(local.z>6){
                float2 o=face-float2(10.5,2.5);
                float openness=saturate(eyes.x);
                float eyelid=abs(o.y+.6-.06*o.x*o.x)-.85;
                if(openness<.24 || eyes.y>.5){
                    col=lerp(col,coat==0?eye.rgb:rim.rgb,cover(max(eyelid,abs(o.x)-5.1),aa));
                }else{
                    float d=oval(o,float2(5.8,max(.65,openness*5.95)));
                    col=lerp(col,eye.rgb,cover(d,aa*.95));
                    col=lerp(col,pupil.rgb,cover(d+1.65,aa*.8));
                }
            }
        }else if(hit<9){
            float3 a=prim[0].p.xyz,b=prim[5].p.xyz;
            float progress=dot(pos-a,b-a)/max(1,dot(b-a,b-a));
            float3 normal=pos-lerp(a,b,progress);
            float up=dot(normal,back.xyz);
            if(multi && length(pos-a)<16 && progress<.3)col=ink;
            if(bib && progress>.82 && up<2)col=lerp(col,white,cover((.97-progress)*20+up*.35,aa));
            float stripeD=abs(frac(progress*4.0+.5)-.5)*7.5;
            edge=max(stripeD-1.7*saturate((up+7)/14),max(-.09-progress,progress-1.07)*20);
            if(stripe.w>0 && up>-6)col=lerp(col,stripe.rgb,cover(edge,aa));
        }else if(hit<33){
            int first=9+int((uint(hit-9)/6u)*6u);
            float distanceToToe=length(p-prim[first+5].p.xy);
            if(bib)col=lerp(col,white,cover(distanceToToe-7,aa));
            float3 a=prim[first].p.xyz,b=prim[first+4].p.xyz;
            float u=dot(pos-a,b-a)/max(1,dot(b-a,b-a));
            edge=min(abs(u-.43),abs(u-.69))*19-1.2;
            if(stripe.w>0 && distanceToToe>6)col=lerp(col,stripe.rgb,cover(edge,aa));
        }else{
            if(multi && tailAt>8)col=ink;
            edge=abs(frac(tailAt*.62+.5)-.5)*7-1.45;
            if(stripe.w>0)col=lerp(col,stripe.rgb,cover(edge,aa));
        }
        // Interior outlines only where one part covers another.
        float mark=hit==46 ? head : hit>=33 ? tail : hit>=9 ? legs : -10;
        if(hit==46 && ear<1)mark=-10;
        if(outline< -1.3)col=lerp(col,rim.rgb,cover(abs(mark+.3)-.35,aa)*.65);
    }
    if(multi && ear<head && ear<0)col=(coat==4 && p.x>h.x) ? float3(.92,.54,.21) : ink;
    col=lerp(sticker,col,cover(outline,aa));
    return float4(col*alpha,alpha+(1-alpha)*shadow);
}
