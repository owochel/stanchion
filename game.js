import {reception,maxRopeLength} from './public/room-layout.js';
export const roles = ['human', 'stanchion-1', 'stanchion-2', 'stanchion-3'];
export const spawns = [[0, 5], [-4, -2], [0, -4], [4, -2]];
export function createPlayer(id, role, name) {
  const [x, z] = spawns[roles.indexOf(role)];
  return {id, role, name: String(name || 'Guest').trim().slice(0, 20) || 'Guest', x, z, angle: 0, moving: false, input: {x: 0, z: 0, sprint: false}};
}
export function movePlayer(player, dt) {
  const {x, z, sprint} = player.input;
  const length = Math.hypot(x, z);
  player.moving = length > 0;
  if (!length) return;
  const speed = player.speed ?? (sprint ? 6 : 3.5);
  player.x = Math.max(-13, Math.min(13, player.x + x / Math.max(1, length) * speed * dt));
  player.z = Math.max(-13, Math.min(13, player.z + z / Math.max(1, length) * speed * dt));
  player.angle = Math.atan2(x, z);
}

export const colliderRadius = player => player.radius ?? (player.role === 'human' ? .4 : .55);
export function createSuitcases() {
  const cases=[];
  for(const x of [-10.2,10.2])for(const z of [-10.4,10.4])for(let i=0;i<2;i++) {
    cases.push({id:`suitcase-${cases.length+1}`,x,z:z-Math.sign(z)*i*1.5,angle:0,radius:.43});
  }
  return cases;
}
export function releaseSuitcase(player,suitcases){
  for(const bag of suitcases)if(bag.heldBy===player.id)delete bag.heldBy;
}
export function toggleSuitcaseGrab(player,suitcases){
  if(player.role!=='human')return 'Only the human can grab luggage.';
  if(suitcases.some(b=>b.heldBy===player.id)){releaseSuitcase(player,suitcases);return null;}
  const bag=suitcases.filter(b=>!b.heldBy && Math.hypot(b.x-player.x,b.z-player.z)<=1.5)
    .sort((a,b)=>Math.hypot(a.x-player.x,a.z-player.z)-Math.hypot(b.x-player.x,b.z-player.z))[0];
  if(!bag)return 'Move closer to a suitcase to grab its handle.';
  bag.heldBy=player.id;return null;
}
const ropeRadius = .065;
const columns = [[-12,-12],[-12,12],[12,-12],[12,12]];

function separate(a, b, radius, movableB = true) {
  const dx=a.x-b.x, dz=a.z-b.z, distance=Math.hypot(dx,dz);
  if(distance >= radius) return;
  const nx=distance>1e-8?dx/distance:1, nz=distance>1e-8?dz/distance:0;
  const correction=(radius-distance)/(movableB?2:1);
  a.x+=nx*correction;a.z+=nz*correction;
  if(movableB){b.x-=nx*correction;b.z-=nz*correction;}
}

function collideDesk(p, previous) {
  const d=reception.desk,r=colliderRadius(p);
  const left=d.x-d.width/2,right=d.x+d.width/2,back=d.z-d.depth/2,front=d.z+d.depth/2;
  // Sweep the body against the counter before resolving remaining overlap.
  // This also catches large corrections from ropes pushing nearby players.
  if(previous) {
    const bounds={x:[left-r,right+r],z:[back-r,front+r]};
    const outside=['x','z'].some(axis=>previous[axis]<bounds[axis][0] || previous[axis]>bounds[axis][1]);
    if(outside) {
      let entry=0,exit=1,hitAxis=null;
      for(const axis of ['x','z']) {
        const delta=p[axis]-previous[axis];
        if(Math.abs(delta)<1e-10) {
          if(previous[axis]<bounds[axis][0] || previous[axis]>bounds[axis][1]){exit=-1;break;}
          continue;
        }
        const t1=(bounds[axis][0]-previous[axis])/delta,t2=(bounds[axis][1]-previous[axis])/delta;
        const near=Math.min(t1,t2),far=Math.max(t1,t2);
        if(near>=entry){entry=near;hitAxis=axis;}
        exit=Math.min(exit,far);
      }
      if(hitAxis && entry<=exit && entry>=0 && entry<=1) {
        const delta=p[hitAxis]-previous[hitAxis];
        p[hitAxis]=previous[hitAxis]+delta*entry-Math.sign(delta)*1e-6;
      }
    }
  }
  const x=Math.max(left,Math.min(right,p.x)),z=Math.max(back,Math.min(front,p.z));
  if(p.x===x && p.z===z){
    const faces=[{depth:p.x-left,axis:'x',value:left-r},{depth:right-p.x,axis:'x',value:right+r},{depth:p.z-back,axis:'z',value:back-r},{depth:front-p.z,axis:'z',value:front+r}];
    const closest=faces.sort((a,b)=>a.depth-b.depth)[0];p[closest.axis]=closest.value;
  }else separate(p,{x,z},r,false);
}

// Use the same role-ordered chain as the rendered velvet ropes.
export function stepWorld(players, dt, suitcases=[]) {
  const visitors=[...players].sort((a,b)=>roles.indexOf(a.role)-roles.indexOf(b.role));
  const bodies=[...visitors,...suitcases];
  const posts=visitors.filter(p=>p.role.startsWith('stanchion'));
  const initialCasePositions=new Map(suitcases.map(p=>[p,{x:p.x,z:p.z}]));
  for(const bag of suitcases)if(bag.heldBy && !visitors.some(p=>p.id===bag.heldBy && p.role==='human'))delete bag.heldBy;
  // Small steps prevent a running body or moving rope from crossing a collider.
  const steps=Math.max(1,Math.ceil(dt/(1/120))), step=dt/steps;
  for(let substep=0;substep<steps;substep++) {
    const beforeMovement=new Map(bodies.map(p=>[p,{x:p.x,z:p.z}]));
    for(const p of visitors){const previous={x:p.x,z:p.z};movePlayer(p,step);collideDesk(p,previous);}
    // Stacked luggage against a wall needs more passes to settle the chain.
    for(let iteration=0;iteration<(suitcases.length||posts.length>1?64:16);iteration++) {
      const previousPositions=new Map(bodies.map(p=>[p,{x:p.x,z:p.z}]));
      // A short handle constraint pulls luggage along while preserving solid collisions.
      for(const bag of suitcases){
        const holder=visitors.find(p=>p.id===bag.heldBy);if(!holder)continue;
        const dx=bag.x-holder.x,dz=bag.z-holder.z,length=Math.hypot(dx,dz);
        if(length>1.1){const correction=(length-1.1)/2;bag.x-=dx/length*correction;bag.z-=dz/length*correction;holder.x+=dx/length*correction;holder.z+=dz/length*correction;}
      }
      for(let i=0;i<bodies.length;i++)for(let j=i+1;j<bodies.length;j++) {
        const a=bodies[i],b=bodies[j],clearance=colliderRadius(a)+colliderRadius(b);
        // Autonomous visitors yield to players rather than moving their barriers.
        if(a.role==='visitor' && b.role && b.role!=='visitor')separate(a,b,clearance,false);
        else if(b.role==='visitor' && a.role && a.role!=='visitor')separate(b,a,clearance,false);
        else separate(a,b,clearance);
      }
      for(let i=0;i<posts.length-1;i++) {
        const a=posts[i],b=posts[i+1];
        // A taut rope holds its endpoints together; neither can stretch it further.
        const spanX=b.x-a.x,spanZ=b.z-a.z,spanLength=Math.hypot(spanX,spanZ);
        if(spanLength>maxRopeLength){
          const correction=(spanLength-maxRopeLength)/2;
          a.x+=spanX/spanLength*correction;a.z+=spanZ/spanLength*correction;
          b.x-=spanX/spanLength*correction;b.z-=spanZ/spanLength*correction;
        }
        // Ropes sweep both players and movable luggage in the shared world.
        for(const p of bodies) {
          if(p===a || p===b)continue;
          const dx=b.x-a.x,dz=b.z-a.z,lengthSq=dx*dx+dz*dz;
          if(lengthSq<1e-8)continue;
          const t=Math.max(0,Math.min(1,((p.x-a.x)*dx+(p.z-a.z)*dz)/lengthSq));
          const ox=p.x-(a.x+t*dx),oz=p.z-(a.z+t*dz),distance=Math.hypot(ox,oz);
          const clearance=colliderRadius(p)+ropeRadius;
          if(p.role==='visitor'){
            const old=beforeMovement.get(p),oldA=beforeMovement.get(a),oldB=beforeMovement.get(b);
            const oldDx=oldB.x-oldA.x,oldDz=oldB.z-oldA.z,oldLengthSq=oldDx*oldDx+oldDz*oldDz;
            const oldT=oldLengthSq?((old.x-oldA.x)*oldDx+(old.z-oldA.z)*oldDz)/oldLengthSq:0;
            const oldSide=oldDx*(old.z-oldA.z)-oldDz*(old.x-oldA.x),side=dx*oz-dz*ox;
            const crossed=t>0&&t<1&&oldT>0&&oldT<1&&oldSide*side<0;
            if(distance<clearance || crossed){
              const length=Math.sqrt(lengthSq);
              const sign=Math.sign(oldSide)||Math.sign(side)||1;
              const nx=crossed?-dz/length*sign:(distance>1e-8?ox/distance:-dz/length*sign);
              const nz=crossed?dx/length*sign:(distance>1e-8?oz/distance:dx/length*sign);
              const correction=crossed?clearance+distance:clearance-distance;
              p.x+=nx*correction;p.z+=nz*correction;
            }
            continue;
          }
          if(distance>=clearance)continue;
          const length=Math.sqrt(lengthSq);
          const nx=distance>1e-8?ox/distance:-dz/length,nz=distance>1e-8?oz/distance:dx/length;
          const wa=1-t,wb=t,correction=(clearance-distance)/(1+wa*wa+wb*wb);
          p.x+=nx*correction;p.z+=nz*correction;
          a.x-=nx*correction*wa;a.z-=nz*correction*wa;
          b.x-=nx*correction*wb;b.z-=nz*correction*wb;
        }
      }
      for(const p of bodies) {
        collideDesk(p,previousPositions.get(p));
        for(const npc of reception.staff)separate(p,npc,colliderRadius(p)+npc.radius,false);
        for(const [x,z]of columns)separate(p,{x,z},colliderRadius(p)+.36,false);
        p.x=Math.max(-13,Math.min(13,p.x));p.z=Math.max(-13,Math.min(13,p.z));
      }
    }
  }
  for(const bag of suitcases){const previous=initialCasePositions.get(bag),dx=bag.x-previous.x,dz=bag.z-previous.z;if(Math.hypot(dx,dz)>.001)bag.angle=Math.atan2(dx,dz);}
}
