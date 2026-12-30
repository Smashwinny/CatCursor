// Build-time adapter for the same rig used on macOS. Capture the 3-D ellipsoids
// *before* projection, including the original foot squash and ear taper.
// No baked viewing directions, raster images or JavaScript VM at runtime.
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');
const out = process.argv[2];
fs.mkdirSync(out,{recursive:true});
const rig = fs.readFileSync(path.join(__dirname,'../../macOS/animals.js'),'utf8');
const capture = 'Q[w]=e,Nq[w]=r.y';
const project = 'Pq(m,r,!1),e.save()';
if (!rig.includes(capture) || !rig.includes(project)) throw Error('Rig changed: check the geometry export points');
const runtime = vm.createContext({parts:[]});
vm.runInContext(rig.replace(capture,'kA.parts.push([e,r.x,r.y,r.z,V,a,E,I,R,T]),'+capture)
    .replace(project,'Pq(m,r,!1);return m;e.save()'),runtime);
const {CatRig,CatClips} = runtime;
const header=[], samples=[];
let expectedParts;
for(const name of ['idle','walk','run','sit','lieDown','sleep','wake','pawLeft','pawRight','pawBoth','spinFall','purr360','stretch','roll']){
    const clip=CatClips.clips[name];
    const count=Math.max(40, Math.ceil(clip.duration*36));
    header.push('constexpr Clip '+name+'{'+samples.length+','+count+','+clip.loop+'};');
    // Include the end sample for seamless interpolation through a loop boundary.
    for(let i=0;i<=count;++i){
        const t=clip.loop && i===count ? 0 : i/count;
        const pose=name==='stretch'?CatClips.stretchAt(t,24):clip.pose(t,0);
        runtime.parts.length=0;
        const body=CatRig.draw({},pose,{coat:'black'});
        const ids=runtime.parts.map(p=>p[0]);
        if(!expectedParts) expectedParts=ids;
        if(ids.join()!==expectedParts.join())throw Error('Inconsistent rig topology in '+name);
        const values=runtime.parts.flatMap(p=>p.slice(1));
        for(const v of [body.headAxes.x,body.headAxes.y,body.headAxes.z,body._.back]){
            values.push(v.x,v.y,v.z);
        }
        values.push(pose.eyes.open,pose.eyes.happy,pose.eyes.dizzy,pose.eyes.phase,
            pose.shadow.alpha,pose.shadow.scale,pose.fx.impactL,pose.fx.impactR);
        if(!values.every(Number.isFinite))throw Error('Invalid pose '+name);
        samples.push(new Float32Array(values));
    }
}
const data=Buffer.concat(samples.map(a=>Buffer.from(a.buffer)));
// The shader indexes individual joints. Checking the totals alone would
// silently put markings on the wrong parts if the rig were reordered.
if(expectedParts.join('')!=='0000000001111112222223333334444445555555555555677777768888886')
    throw Error('Update shader for layout: '+expectedParts);
header.unshift('constexpr unsigned poseCount='+samples.length+';');
fs.writeFileSync(path.join(out,'poses.h'),header.join('\n')+'\n');
fs.writeFileSync(path.join(out,'poses.bin'),data);
console.log(samples.length+' poses, '+expectedParts.length+' ellipsoids per pose, '+data.length+' bytes');
