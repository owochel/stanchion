import {reception} from './public/room-layout.js';
import {colliderRadius} from './game.js';
export const visitorLimit=8;
export function spawnVisitor(visitors,serial){
 if(visitors.length>=visitorLimit)return null;
 const candidates=[-6,-7.2,-4.8,-8.4,-3.6,-9.6,-2.4,-10.8];
 const x=candidates.find(x=>visitors.every(p=>Math.hypot(p.x-x,p.z-12.3)>.9));
 if(x===undefined)return null;
 const npc={id:`visitor-${serial}`,role:'visitor',name:`Visitor ${serial}`,x,z:12.3,angle:Math.PI,radius:.35,speed:2.3,moving:false,input:{x:0,z:0,sprint:false},phase:'arriving',checkInTime:0,route:[],replan:0,exitStage:0};
 visitors.push(npc);return npc;
}
function blocked(x,z,npc,obstacles,posts){
 const r=npc.radius,d=reception.desk;
 if(Math.abs(x-d.x)<d.width/2+r+.08 && Math.abs(z-d.z)<d.depth/2+r+.08)return true;
 for(const sx of [-12,12])for(const sz of [-12,12])if(Math.hypot(x-sx,z-sz)<r+.44)return true;
 for(const p of [...obstacles,...reception.staff])if(p!==npc && Math.hypot(x-p.x,z-p.z)<r+colliderRadius(p)+.06)return true;
 for(let i=0;i<posts.length-1;i++){
  const a=posts[i],b=posts[i+1],dx=b.x-a.x,dz=b.z-a.z,length=dx*dx+dz*dz;
  if(!length)continue;const t=Math.max(0,Math.min(1,((x-a.x)*dx+(z-a.z)*dz)/length));
  if(Math.hypot(x-a.x-t*dx,z-a.z-t*dz)<r+.13)return true;
 }
 return false;
}
// A small navigation grid routes visitors around players, ropes, luggage and furniture.
function routeTo(npc,goal,obstacles,posts){
 const cell=.6,size=43,index=(x,z)=>z*size+x;
 const gx=Math.round((goal.x+12.6)/cell),gz=Math.round((goal.z+12.6)/cell);
 const sx=Math.max(0,Math.min(size-1,Math.round((npc.x+12.6)/cell))),sz=Math.max(0,Math.min(size-1,Math.round((npc.z+12.6)/cell)));
 const start=index(sx,sz),queue=[start],parents=new Map([[start,null]]);let best=start,bestDistance=Infinity;
 for(let cursor=0;cursor<queue.length;cursor++){
  const key=queue[cursor],x=key%size,z=Math.floor(key/size),distance=(x-gx)**2+(z-gz)**2;
  if(distance<bestDistance){best=key;bestDistance=distance;}if(distance===0)break;
  for(const [dx,dz]of [[1,0],[-1,0],[0,1],[0,-1]]){
   const nx=x+dx,nz=z+dz,next=index(nx,nz);
   if(nx<0||nx>=size||nz<0||nz>=size||parents.has(next)||blocked(nx*cell-12.6,nz*cell-12.6,npc,obstacles,posts)||blocked((x+nx)*cell/2-12.6,(z+nz)*cell/2-12.6,npc,obstacles,posts))continue;
   parents.set(next,key);queue.push(next);
  }
 }
 const route=[];for(let key=best;key!==start&&key!==null;key=parents.get(key))route.push({x:(key%size)*cell-12.6,z:Math.floor(key/size)*cell-12.6});
 route.reverse();if(bestDistance===0)route.push(goal);return route;
}
export function updateVisitors(visitors,players,suitcases,dt){
 const line=visitors.filter(p=>p.phase!=='leaving');
 const posts=players.filter(p=>p.role.startsWith('stanchion')).sort((a,b)=>a.role.localeCompare(b.role));
 for(const npc of visitors){
  const position=line.indexOf(npc);
  const goal=npc.phase==='leaving'?{x:5,z:npc.exitStage?12.3:-5.1}:{x:0,z:-6.6+position*1.2};
  const distance=Math.hypot(npc.x-goal.x,npc.z-goal.z);
  npc.input={x:0,z:0,sprint:false};
  if(npc.phase==='leaving'&&distance<.35){if(!npc.exitStage){npc.exitStage=1;npc.replan=0;}else npc.finished=true;continue;}
  if(npc.phase!=='leaving'&&distance<.35){
   npc.angle=Math.PI;npc.phase=position===0?'checking-in':'waiting';
   if(position===0){npc.checkInTime+=dt;if(npc.checkInTime>=3){npc.phase='leaving';npc.replan=0;}}
   continue;
  }
  if(npc.phase!=='leaving')npc.phase=position===0?'arriving':'queuing';
  npc.checkInTime=0;npc.replan-=dt;
  if(npc.replan<=0){npc.route=routeTo(npc,goal,[...players,...suitcases,...visitors],posts);npc.replan=.65;}
  while(npc.route.length&&Math.hypot(npc.x-npc.route[0].x,npc.z-npc.route[0].z)<.18)npc.route.shift();
  const target=npc.route[0];if(target){const dx=target.x-npc.x,dz=target.z-npc.z,length=Math.hypot(dx,dz);npc.input={x:dx/length,z:dz/length,sprint:false};}
 }
 for(let i=visitors.length-1;i>=0;i--)if(visitors[i].finished)visitors.splice(i,1);
}
export function visitorState(visitors){return visitors.map(({id,name,x,z,angle,moving,phase})=>({id,name,x,z,angle,moving,phase}));}
