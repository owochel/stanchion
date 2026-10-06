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
  const speed = sprint ? 6 : 3.5;
  player.x = Math.max(-13, Math.min(13, player.x + x / Math.max(1, length) * speed * dt));
  player.z = Math.max(-13, Math.min(13, player.z + z / Math.max(1, length) * speed * dt));
  player.angle = Math.atan2(x, z);
}

export const colliderRadius = player => player.role === 'human' ? .4 : .55;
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

// Use the same role-ordered chain as the rendered velvet ropes.
export function stepWorld(players, dt) {
  const bodies=[...players].sort((a,b)=>roles.indexOf(a.role)-roles.indexOf(b.role));
  const posts=bodies.filter(p=>p.role!=='human');
  // Small steps prevent a running body or moving rope from crossing a collider.
  const steps=Math.max(1,Math.ceil(dt/(1/120))), step=dt/steps;
  for(let substep=0;substep<steps;substep++) {
    for(const p of bodies)movePlayer(p,step);
    for(let iteration=0;iteration<16;iteration++) {
      for(let i=0;i<bodies.length;i++)for(let j=i+1;j<bodies.length;j++) {
        separate(bodies[i],bodies[j],colliderRadius(bodies[i])+colliderRadius(bodies[j]));
      }
      for(let i=0;i<posts.length-1;i++) {
        const a=posts[i],b=posts[i+1];
        for(const p of bodies) {
          if(p===a || p===b)continue;
          const dx=b.x-a.x,dz=b.z-a.z,lengthSq=dx*dx+dz*dz;
          if(lengthSq<1e-8)continue;
          const t=Math.max(0,Math.min(1,((p.x-a.x)*dx+(p.z-a.z)*dz)/lengthSq));
          const ox=p.x-(a.x+t*dx),oz=p.z-(a.z+t*dz),distance=Math.hypot(ox,oz);
          const clearance=colliderRadius(p)+ropeRadius;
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
        for(const [x,z]of columns)separate(p,{x,z},colliderRadius(p)+.36,false);
        p.x=Math.max(-13,Math.min(13,p.x));p.z=Math.max(-13,Math.min(13,p.z));
      }
    }
  }
}
