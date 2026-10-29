import * as THREE from '/three.js';
import {addReception} from '/reception.js';
import {addLuggage} from '/luggage.js';
import {maxRopeLength} from '/room-layout.js';
const $ = s => document.querySelector(s);
const specs = [
 {id:'human',label:'Human',color:'#d85c39'},
 {id:'stanchion-1',label:'Stanchion 01',color:'#526f44'},
 {id:'stanchion-2',label:'Stanchion 02',color:'#608997'},
 {id:'stanchion-3',label:'Stanchion 03',color:'#a38a4d'}
];
let selected = 'human', myId, joined = false, players = [], socket, retry, yaw = .64, elevation = .69, distance = 33;
const keys = new Set(), touchKeys = new Set();
const scene = new THREE.Scene();scene.background = new THREE.Color('#e8e8df');scene.fog = new THREE.Fog('#e8e8df',55,95);
const camera = new THREE.PerspectiveCamera(38,innerWidth/innerHeight,.1,150);
let renderer;
try {renderer = new THREE.WebGLRenderer({antialias:true});} catch {$('#notice').textContent = 'This browser needs WebGL to display the room.';throw new Error('WebGL unavailable');}
renderer.setSize(innerWidth,innerHeight);renderer.setPixelRatio(Math.min(devicePixelRatio,2));renderer.shadowMap.enabled=true;renderer.shadowMap.type=THREE.PCFSoftShadowMap;renderer.outputColorSpace=THREE.SRGBColorSpace;$('#scene').appendChild(renderer.domElement);
scene.add(new THREE.HemisphereLight('#fff9e9','#919c80',2.4));const sun=new THREE.DirectionalLight('#fff8e7',3);sun.position.set(-10,20,12);sun.castShadow=true;sun.shadow.mapSize.set(2048,2048);Object.assign(sun.shadow.camera,{left:-24,right:24,top:24,bottom:-24,near:1,far:70});sun.shadow.bias=-.001;scene.add(sun);
const mat = (color, roughness=.8, metalness=0) => new THREE.MeshStandardMaterial({color,roughness,metalness});
const floorMat=mat('#cdd2bd'), cream=mat('#e2e3d4'), chrome=mat('#b6beb1',.23,.8), dark=mat('#394837');
function mesh(geo,material,x=0,y=0,z=0,parent=scene){const m=new THREE.Mesh(geo,material);m.position.set(x,y,z);m.castShadow=true;m.receiveShadow=true;parent.add(m);return m;}
mesh(new THREE.BoxGeometry(28,.45,28),floorMat,0,-.3,0);
const grid=new THREE.GridHelper(27,18,'#a6b197','#bdc5ae');grid.position.y=-.067;scene.add(grid);
mesh(new THREE.BoxGeometry(28,.22,.22),cream,0,0,-13.8);mesh(new THREE.BoxGeometry(.22,.22,28),cream,-13.8,0,0);
mesh(new THREE.BoxGeometry(28,.22,.22),cream,0,0,13.8);mesh(new THREE.BoxGeometry(.22,.22,28),cream,13.8,0,0);
// A quiet architectural frame around the shared floor.
for(const x of [-12,12])for(const z of [-12,12]){mesh(new THREE.CylinderGeometry(.14,.14,5,12),cream,x,2.45,z);mesh(new THREE.CylinderGeometry(.36,.36,.12,20),cream,x,.02,z);}
mesh(new THREE.BoxGeometry(24,.12,.12),cream,0,4.9,-12);mesh(new THREE.BoxGeometry(.12,.12,24),cream,-12,4.9,0);mesh(new THREE.BoxGeometry(24,.12,.12),cream,0,4.9,12);mesh(new THREE.BoxGeometry(.12,.12,24),cream,12,4.9,0);
function floorText(text,x,z,size){const c=document.createElement('canvas');c.width=1024;c.height=128;const ctx=c.getContext('2d');ctx.font='500 68px sans-serif';ctx.textAlign='center';ctx.fillStyle='#7a8969';ctx.fillText(text,512,90);const t=new THREE.CanvasTexture(c);const m=new THREE.Mesh(new THREE.PlaneGeometry(size,size/8),new THREE.MeshBasicMaterial({map:t,transparent:true,depthWrite:false}));m.rotation.x=-Math.PI/2;m.position.set(x,-.055,z);scene.add(m);}
floorText('S T A N C H I O N',0,10,9);floorText('01   /   THE COMMON ROOM',0,-6.5,6);
const updateReception=addReception(scene);
const luggage=addLuggage(scene);
const ring=new THREE.Mesh(new THREE.RingGeometry(2.8,2.84,80),new THREE.MeshBasicMaterial({color:'#9ba98b',side:THREE.DoubleSide}));ring.rotation.x=-Math.PI/2;ring.position.y=-.054;scene.add(ring);
function avatar(role,overrideColor){const root=new THREE.Group();const spec=specs.find(s=>s.id===role);const color=mat(overrideColor || spec.color,.65);let legs=[];
 if(role==='human'){
   mesh(new THREE.CapsuleGeometry(.27,.55,5,12),color,0,1.15,0,root);
   mesh(new THREE.SphereGeometry(.22,20,16),mat('#e2b691'),0,1.91,0,root);
   mesh(new THREE.SphereGeometry(.225,20,12,0,Math.PI*2,0,Math.PI*.44),dark,0,1.96,0,root);
   for(const side of [-1,1]){const leg=new THREE.Group();leg.position.set(side*.15,.91,0);mesh(new THREE.CapsuleGeometry(.1,.58,4,10),dark,0,-.38,0,leg);mesh(new THREE.BoxGeometry(.2,.13,.34),dark,0,-.76,.07,leg);root.add(leg);legs.push(leg);const arm=mesh(new THREE.CapsuleGeometry(.085,.54,4,10),color,side*.37,1.19,0,root);arm.rotation.z=side*.13;}
 }else{
   mesh(new THREE.CylinderGeometry(.48,.55,.14,40),chrome,0,.08,0,root);
   mesh(new THREE.CylinderGeometry(.11,.19,.22,24),chrome,0,.22,0,root);
   mesh(new THREE.CylinderGeometry(.065,.065,1.12,20),chrome,0,.87,0,root);
   mesh(new THREE.CylinderGeometry(.17,.17,.24,28),color,0,1.48,0,root);
   mesh(new THREE.SphereGeometry(.17,24,16),color,0,1.60,0,root);
   for(const side of [-1,1])mesh(new THREE.BoxGeometry(.025,.065,.075),dark,side*.06,1.59,.15,root);
 }
 const halo=mesh(new THREE.RingGeometry(.66,.71,40),new THREE.MeshBasicMaterial({color:spec.color,side:THREE.DoubleSide,transparent:true,opacity:.7}),0,.018,0,root);halo.rotation.x=-Math.PI/2;halo.visible=false;
 root.userData={legs,halo};scene.add(root);return root;
}
const models=new Map();const demo=specs.map((s,i)=>{const m=avatar(s.id);m.position.set([1,-3,2,5][i],0,[3,-1,-3,1][i]);m.rotation.y=[.4,.6,-.3,-.5][i];return m;});
const visitorModels=new Map();let npcVisitors=[];
function syncVisitors(visitors,limit){
 npcVisitors=visitors;
 $('#visitor-count').textContent=`${visitors.length} / ${limit} visitors`;
 $('#spawn-visitor').disabled=visitors.length>=limit || socket?.readyState!==1;
 for(const [index,npc]of visitors.entries()){
  let model=visitorModels.get(npc.id);
  if(!model){model=avatar('human',['#8b7963','#597d82','#867497','#a58451'][index%4]);model.position.set(npc.x,0,npc.z);visitorModels.set(npc.id,model);}
  model.userData.target={...npc,role:'human'};
  if(model.userData.phase!==npc.phase){
   model.userData.phase=npc.phase;
   const canvas=document.createElement('canvas');canvas.width=512;canvas.height=128;const ctx=canvas.getContext('2d');
   ctx.fillStyle='#f4f3eb';ctx.fillRect(0,0,512,128);ctx.fillStyle='#35492c';ctx.textAlign='center';ctx.font='24px sans-serif';
   const phase={'arriving':'To reception','queuing':'Joining queue','waiting':'Waiting','checking-in':'Checking in…','leaving':'Checked in · Leaving'}[npc.phase];ctx.fillText(`${npc.name} · ${phase}`,256,74);
   const texture=new THREE.CanvasTexture(canvas);
   if(!model.userData.label){const label=new THREE.Sprite(new THREE.SpriteMaterial({map:texture,depthTest:false}));label.scale.set(2.5,.625,1);label.position.y=2.65;model.add(label);model.userData.label=label;}
   else{model.userData.label.material.map.dispose();model.userData.label.material.map=texture;}
  }
 }
 for(const [id,model]of visitorModels)if(!visitors.some(p=>p.id===id)){scene.remove(model);model.traverse(o=>{o.geometry?.dispose();if(o.material){o.material.map?.dispose();o.material.dispose();}});visitorModels.delete(id);}
}
$('#spawn-visitor').onclick=()=>{if(socket?.readyState===1)socket.send(JSON.stringify({type:'spawn-visitor'}));};
// Two soft velvet spans form a chain between the occupied stanchions.
const velvet = new THREE.MeshPhysicalMaterial({color:'#781e32',roughness:1,metalness:0,sheen:1,sheenColor:'#d47c8d',sheenRoughness:.85});
const ropeSegments=32, ropeSides=8, ropeRadius=.065;
const ropes=Array.from({length:2},()=>{
 const geometry=new THREE.BufferGeometry();
 geometry.setAttribute('position',new THREE.BufferAttribute(new Float32Array((ropeSegments+1)*(ropeSides+1)*3),3).setUsage(THREE.DynamicDrawUsage));
 const indices=[];
 for(let i=0;i<ropeSegments;i++)for(let j=0;j<ropeSides;j++){const a=i*(ropeSides+1)+j,b=a+ropeSides+1;indices.push(a,b,a+1,b,b+1,a+1);}
 geometry.setIndex(indices);
 const rope=new THREE.Mesh(geometry,velvet);rope.castShadow=true;rope.receiveShadow=true;rope.visible=false;scene.add(rope);return rope;
});
function updateRopes(){
 const posts=players.length===0&&npcVisitors.length===0?demo.slice(1):specs.slice(1).map(spec=>{
   const player=players.find(p=>p.role===spec.id);return player?models.get(player.id):null;
 }).filter(Boolean);
 for(let span=0;span<ropes.length;span++){
   const rope=ropes[span],a=posts[span],b=posts[span+1];
   rope.visible=!!(a&&b);if(!rope.visible)continue;
   const dx=b.position.x-a.position.x,dz=b.position.z-a.position.z,length=Math.hypot(dx,dz);
   if(length<.35){rope.visible=false;continue;}
   const ux=dx/length,uz=dz/length,inset=.17,run=length-inset*2;
   const sag=Math.min(.5,run*.12)*Math.max(.08,Math.min(1,(maxRopeLength-length)/1.5)),dy=b.position.y-a.position.y;
   const positions=rope.geometry.attributes.position;
   for(let i=0;i<=ropeSegments;i++){
     const t=i/ropeSegments,slope=(dy-4*sag*(1-2*t))/run,norm=Math.hypot(1,slope);
     const x=a.position.x+ux*(inset+run*t),z=a.position.z+uz*(inset+run*t),y=a.position.y+1.48+dy*t-4*sag*t*(1-t);
     for(let j=0;j<=ropeSides;j++){
       const angle=j/ropeSides*Math.PI*2,c=Math.cos(angle)*ropeRadius,s=Math.sin(angle)*ropeRadius;
       positions.setXYZ(i*(ropeSides+1)+j,x-uz*c-ux*slope/norm*s,y+s/norm,z+ux*c-uz*slope/norm*s);
     }
   }
   positions.needsUpdate=true;rope.geometry.computeVertexNormals();rope.geometry.computeBoundingSphere();
 }
}
function renderLobby(){
 $('#count').textContent=`${players.length} / 4 IN THE ROOM`;
 if(players.some(p=>p.role===selected)) selected=specs.find(s=>!players.some(p=>p.role===s.id))?.id;
 $('#roles').replaceChildren();
 for(const spec of specs){const occupant=players.find(p=>p.role===spec.id);const b=document.createElement('button');b.className=`role ${selected===spec.id?'selected':''}`;b.disabled=!!occupant;b.setAttribute('aria-pressed',selected===spec.id);const swatch=document.createElement('span');swatch.className='swatch';swatch.style.setProperty('--color',spec.color);const label=document.createElement('span');label.textContent=spec.label;const small=document.createElement('small');small.textContent=occupant?occupant.name:'Available';label.appendChild(small);b.append(swatch,label);b.onclick=()=>{selected=spec.id;renderLobby();};$('#roles').append(b);}
 $('#enter').disabled=!selected || socket?.readyState!==WebSocket.OPEN;
 $('#roster').replaceChildren();for(const p of players){const spec=specs.find(s=>s.id===p.role);const row=document.createElement('div');row.className='person';const dot=document.createElement('i');dot.style.background=spec.color;const label=document.createElement('span');label.textContent=`${p.name}${p.id===myId?' (you)':''} · ${spec.label}`;row.append(dot,label);$('#roster').append(row);}
}
let rosterKey='';
function setPlaying(value){joined=value;$('#lobby').hidden=value;$('#session').hidden=!value;document.body.classList.toggle('playing',value);keys.clear();touchKeys.clear();}
function connect(){socket=new WebSocket(`${location.protocol==='https:'?'wss':'ws'}://${location.host}`);
 socket.onopen=()=>{$('#status').textContent='Local room · live';$('#status-dot').className='online';$('#notice').textContent='No score. No timer. Just a shared space.';renderLobby();};
 socket.onmessage=event=>{const m=JSON.parse(event.data);if(m.type==='welcome')myId=m.id;if(m.type==='joined'){setPlaying(true);$('#identity').textContent=specs.find(s=>s.id===selected)?.label || 'In the room';}
 if(m.type==='error'){$('#notice').textContent=m.message;renderLobby();}
 if(m.type==='interaction'){$('#grab-hint').textContent=m.message;}
 if(m.type==='state'){syncVisitors(m.visitors || [],m.visitorLimit || 8);updateGrab(m.players,m.suitcases || []);luggage.sync(m.suitcases || []);players=m.players;const next=players.map(p=>`${p.id}:${p.role}:${p.name}`).join('|');if(next!==rosterKey){rosterKey=next;renderLobby();}for(const p of players){if(!models.has(p.id)){const model=avatar(p.role);model.position.set(p.x,0,p.z);models.set(p.id,model);}models.get(p.id).userData.target=p;}for(const [id,model]of models){if(!players.some(p=>p.id===id)){scene.remove(model);model.traverse(o=>{if(o.geometry)o.geometry.dispose();});models.delete(id);}}for(const m of demo)m.visible=players.length===0&&npcVisitors.length===0;}
 };
 socket.onclose=()=>{setPlaying(false);$('#status').textContent='Reconnecting';$('#status-dot').className='';$('#notice').textContent='Connection lost. Reconnecting to the room…';players=[];rosterKey='';renderLobby();clearTimeout(retry);retry=setTimeout(connect,2000);};socket.onerror=()=>socket.close();}
$('#enter').onclick=()=>{if(selected&&socket.readyState===1)socket.send(JSON.stringify({type:'join',role:selected,name:$('#name').value || 'A visitor'}));};
$('#leave').onclick=()=>{if(socket.readyState===1)socket.send(JSON.stringify({type:'leave'}));setPlaying(false);renderLobby();};
function grabSuitcase(){if(joined&&socket.readyState===1)socket.send(JSON.stringify({type:'grab'}));}
$('#grab').onclick=grabSuitcase;
addEventListener('keydown',e=>{if(joined&&e.code==='KeyE'&&!e.repeat){e.preventDefault();grabSuitcase();}});
function updateGrab(roomPlayers,bags){
 const mine=roomPlayers.find(p=>p.id===myId),isHuman=joined&&mine?.role==='human';
 $('#grab-controls').hidden=!isHuman;if(!isHuman)return;
 const held=bags.find(b=>b.heldBy===myId),nearby=bags.some(b=>!b.heldBy&&Math.hypot(b.x-mine.x,b.z-mine.z)<=1.5);
 $('#grab').disabled=!held&&!nearby;$('#grab').textContent=held?'Release suitcase · E':'Grab suitcase · E';
 $('#grab-hint').textContent=held?'Move to drag your suitcase. Press E to let go.':nearby?'Press E or tap Grab to take the handle.':'Approach a suitcase to grab it.';
}
const motionCodes=['KeyW','KeyA','KeyS','KeyD','ArrowUp','ArrowDown','ArrowLeft','ArrowRight','ShiftLeft','ShiftRight'];
addEventListener('keydown',e=>{if(joined && motionCodes.includes(e.code)){e.preventDefault();keys.add(e.code);}});addEventListener('keyup',e=>keys.delete(e.code));
function stop(){keys.clear();touchKeys.clear();if(socket?.readyState===1)socket.send(JSON.stringify({type:'input',x:0,z:0,sprint:false}));}addEventListener('blur',stop);document.addEventListener('visibilitychange',()=>{if(document.hidden)stop();});
for(const b of document.querySelectorAll('[data-dir]')){b.onpointerdown=e=>{b.setPointerCapture(e.pointerId);touchKeys.add(b.dataset.dir);};b.onpointerup=b.onpointercancel=()=>touchKeys.delete(b.dataset.dir);}
setInterval(()=>{if(!joined||socket.readyState!==1)return;let x=Number(keys.has('KeyD')||keys.has('ArrowRight')||touchKeys.has('right'))-Number(keys.has('KeyA')||keys.has('ArrowLeft')||touchKeys.has('left'));let z=Number(keys.has('KeyS')||keys.has('ArrowDown')||touchKeys.has('down'))-Number(keys.has('KeyW')||keys.has('ArrowUp')||touchKeys.has('up'));socket.send(JSON.stringify({type:'input',x:Math.cos(yaw)*x+Math.sin(yaw)*z,z:-Math.sin(yaw)*x+Math.cos(yaw)*z,sprint:keys.has('ShiftLeft')||keys.has('ShiftRight')}));},1000/30);
let drag;renderer.domElement.onpointerdown=e=>{drag={x:e.clientX,y:e.clientY};renderer.domElement.setPointerCapture(e.pointerId);};renderer.domElement.onpointermove=e=>{if(!drag)return;yaw-=(e.clientX-drag.x)*.007;elevation=Math.max(.25,Math.min(1.2,elevation+(e.clientY-drag.y)*.005));drag={x:e.clientX,y:e.clientY};};renderer.domElement.onpointerup=renderer.domElement.onpointercancel=()=>drag=null;renderer.domElement.addEventListener('wheel',e=>{e.preventDefault();distance=Math.max(12,Math.min(52,distance+e.deltaY*.02));},{passive:false});
const focus=new THREE.Vector3();let last=performance.now();function frame(now){requestAnimationFrame(frame);const dt=Math.min((now-last)/1000,.1);last=now;const blend=1-Math.exp(-14*dt);for(const [id,m]of [...models,...visitorModels]){const p=m.userData.target;if(!p)continue;m.position.x+=(p.x-m.position.x)*blend;m.position.z+=(p.z-m.position.z)*blend;const diff=Math.atan2(Math.sin(p.angle-m.rotation.y),Math.cos(p.angle-m.rotation.y));m.rotation.y+=diff*blend;m.userData.halo.visible=id===myId&&joined;m.position.y=p.moving&&p.role!=='human'?Math.abs(Math.sin(now*.012))*.035:0;for(const [i,leg]of m.userData.legs.entries())leg.rotation.x=p.moving?Math.sin(now*.012+i*Math.PI)*.5:0;}
 luggage.update(blend,models);
 updateRopes();
 updateReception(now,[...players,...npcVisitors]);
 const mine=models.get(myId);const target=joined&&mine?new THREE.Vector3(mine.position.x,0,mine.position.z):new THREE.Vector3(-5,0,0);focus.lerp(target,1-Math.exp(-3*dt));camera.position.set(focus.x+Math.sin(yaw)*Math.cos(elevation)*distance,Math.sin(elevation)*distance,focus.z+Math.cos(yaw)*Math.cos(elevation)*distance);camera.lookAt(focus.x,0,focus.z);renderer.render(scene,camera);}
addEventListener('resize',()=>{camera.aspect=innerWidth/innerHeight;camera.updateProjectionMatrix();renderer.setSize(innerWidth,innerHeight);});
$('#share').onclick=async()=>{$('#share-panel').hidden=!$('#share-panel').hidden;try{const info=await fetch('/api/info').then(r=>r.json());$('#address').value=info.addresses[0]||location.origin;}catch{$('#address').value=location.origin;}};$('#close-share').onclick=()=>$('#share-panel').hidden=true;
$('#copy').onclick=async()=>{try{await navigator.clipboard.writeText($('#address').value);$('#copy').textContent='Copied';}catch{$('#address').select();$('#copy').textContent='Select and copy this address';}setTimeout(()=>$('#copy').textContent='Copy address',2500);};
renderLobby();connect();requestAnimationFrame(frame);
