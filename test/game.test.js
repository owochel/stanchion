import {test} from 'node:test';
import assert from 'node:assert/strict';
import {createPlayer, movePlayer, stepWorld, colliderRadius, createSuitcases, toggleSuitcaseGrab, releaseSuitcase} from '../game.js';
test('diagonal input does not exceed movement speed',()=>{const p=createPlayer('1','human','Test');p.x=p.z=0;p.input={x:1,z:1,sprint:false};movePlayer(p,1);assert.ok(Math.abs(Math.hypot(p.x,p.z)-3.5)<1e-9);});
test('players stay inside the shared floor',()=>{const p=createPlayer('1','human','Test');p.x=12.99;p.z=-12.99;p.input={x:1,z:-1,sprint:true};movePlayer(p,1);assert.equal(p.x,13);assert.equal(p.z,-13);});
test('idle players do not move',()=>{const p=createPlayer('1','human','Test');movePlayer(p,1);assert.equal(p.x,0);assert.equal(p.z,5);assert.equal(p.moving,false);});

function body(role,x,z){const p=createPlayer(role,role,role);p.x=x;p.z=z;return p;}
function distanceToRope(p,a,b){const dx=b.x-a.x,dz=b.z-a.z;const t=Math.max(0,Math.min(1,((p.x-a.x)*dx+(p.z-a.z)*dz)/(dx*dx+dz*dz)));return Math.hypot(p.x-a.x-t*dx,p.z-a.z-t*dz);}
test('running human cannot pass through a stanchion',()=>{
 const human=body('human',-2,0),post=body('stanchion-1',0,0);
 human.input={x:1,z:0,sprint:true};
 for(let i=0;i<120;i++){stepWorld([human,post],1/30);assert.ok(post.x-human.x>=.95-1e-5);}
});
test('all bodies separate even when spawned at the same position',()=>{
 const bodies=['human','stanchion-1','stanchion-2','stanchion-3'].map(role=>body(role,0,0));
 for(let i=0;i<30;i++)stepWorld(bodies,1/30);
 for(let i=0;i<bodies.length;i++)for(let j=i+1;j<bodies.length;j++)assert.ok(Math.hypot(bodies[i].x-bodies[j].x,bodies[i].z-bodies[j].z)>=colliderRadius(bodies[i])+colliderRadius(bodies[j])-1e-4);
});
test('human cannot run through a velvet rope, including at the arena edge',()=>{
 const h=body('human',0,0),a=body('stanchion-1',-3,2),b=body('stanchion-2',3,2);h.input={x:0,z:1,sprint:true};
 for(let i=0;i<180;i++){stepWorld([h,a,b],1/30);assert.ok(distanceToRope(h,a,b)>=.465-1e-4);assert.ok(h.z<Math.max(a.z,b.z));}
});
test('moving ropes push an idle human without passing through',()=>{
 const h=body('human',0,0),a=body('stanchion-1',-3,-2),b=body('stanchion-2',3,-2);
 a.input=b.input={x:0,z:1,sprint:true};
 for(let i=0;i<60;i++){stepWorld([h,a,b],1/30);assert.ok(distanceToRope(h,a,b)>=.465-1e-4);assert.ok(h.z>Math.min(a.z,b.z));}
 assert.ok(h.z>1);
});
test('third stanchion collides with the other rope span',()=>{
 const a=body('stanchion-1',-3,0),b=body('stanchion-2',3,0),c=body('stanchion-3',0,-2);c.input={x:0,z:1,sprint:true};
 for(let i=0;i<45;i++){stepWorld([a,b,c],1/30);assert.ok(distanceToRope(c,a,b)>=.615-1e-4);}
});
test('architectural posts block players',()=>{
 const h=body('human',-12,-10);h.input={x:0,z:-1,sprint:true};
 for(let i=0;i<60;i++)stepWorld([h],1/30);
 assert.ok(h.z>=-12+.76-1e-5);
});

test('reception desk stops both human and stanchion movement',()=>{
 for(const role of ['human','stanchion-1']){
  const p=body(role,0,-5);p.input={x:0,z:-1,sprint:true};
  for(let i=0;i<60;i++)stepWorld([p],1/30);
  assert.ok(p.z>=-7.3+colliderRadius(p)-1e-5);
 }
});
test('desk ejects an overlapping body and allows sliding along its front',()=>{
 const p=body('human',0,-8);stepWorld([p],1/30);assert.ok(Math.abs(p.z+8)>=1.1-1e-5);
 p.x=0;p.z=-6.9;p.input={x:1,z:-1,sprint:true};
 for(let i=0;i<10;i++)stepWorld([p],1/30);
 assert.ok(p.x>1);assert.ok(p.z>=-6.9-1e-5);
});
test('reception staff remain solid and do not consume player roles',()=>{
 const p=body('human',-3.5,-9.35);p.input={x:1,z:0,sprint:true};
 for(let i=0;i<30;i++)stepWorld([p],1/30);
 assert.ok(p.x<=-2.5+1e-5);
});

test('desk blocks approaches from all four sides for every playable body',()=>{
 for(const role of ['human','stanchion-1','stanchion-2','stanchion-3']){
  for(const [x,z,dx,dz,axis,limit,sign] of [[0,-5,0,-1,'z',-7.3,1],[0,-11,0,1,'z',-8.7,-1],[-5,-8,1,0,'x',-3.2,-1],[5,-8,-1,0,'x',3.2,1]]){
   const p=body(role,x,z);p.input={x:dx,z:dz,sprint:true};
   for(let i=0;i<90;i++)stepWorld([p],1/30);
   assert.ok(sign*(p[axis]-limit)>=colliderRadius(p)-1e-4,`${role} approached from ${x},${z}`);
  }
 }
});


test('eight suitcases spawn as two clear bags in each corner',()=>{
 const bags=createSuitcases();assert.equal(bags.length,8);assert.equal(new Set(bags.map(b=>b.id)).size,8);
 for(const sx of [-1,1])for(const sz of [-1,1])assert.equal(bags.filter(b=>Math.sign(b.x)===sx&&Math.sign(b.z)===sz).length,2);
 const initial=bags.map(b=>[b.x,b.z]);stepWorld([],1/30,bags);assert.deepEqual(bags.map(b=>[b.x,b.z]),initial);
});
test('the human and all stanchions can push luggage without passing through',()=>{
 for(const role of ['human','stanchion-1','stanchion-2','stanchion-3']){
  const p=body(role,-2,0),bag={...createSuitcases()[0],x:0,z:0};p.input={x:1,z:0,sprint:true};
  for(let i=0;i<45;i++){stepWorld([p],1/30,[bag]);assert.ok(bag.x-p.x>=colliderRadius(p)+bag.radius-1e-4);}
  assert.ok(bag.x>2);
 }
});
test('luggage pushes luggage and stays outside the desk',()=>{
 const p=body('human',0,-4),a={...createSuitcases()[0],x:0,z:-5},b={...createSuitcases()[1],x:0,z:-6};p.input={x:0,z:-1,sprint:true};
 for(let i=0;i<90;i++)stepWorld([p],1/30,[a,b]);
 assert.ok(Math.hypot(a.x-b.x,a.z-b.z)>=a.radius+b.radius-1e-4);
 assert.ok(b.z>=-7.3+b.radius-1e-4);assert.ok(a.z>=-7.3+a.radius-1e-4);
});

test('moving velvet ropes push suitcases without crossing them',()=>{
 const a=body('stanchion-1',-3,-2),b=body('stanchion-2',3,-2);
 const bag={...createSuitcases()[0],x:0,z:0};
 a.input=b.input={x:0,z:1,sprint:true};
 for(let i=0;i<60;i++){
  stepWorld([a,b],1/30,[bag]);
  assert.ok(distanceToRope(bag,a,b)>=bag.radius+.065-1e-4);
  assert.ok(bag.z>Math.min(a.z,b.z));
 }
 assert.ok(bag.z>1,'rope should move the suitcase forward');
});
test('a rope can push a group of suitcases against the desk',()=>{
 const a=body('stanchion-1',-3,-4),b=body('stanchion-2',3,-4);
 const bags=[{...createSuitcases()[0],x:0,z:-5},{...createSuitcases()[1],x:0,z:-6}];
 a.input=b.input={x:0,z:-1,sprint:true};
 for(let i=0;i<90;i++)stepWorld([a,b],1/30,bags);
 for(const bag of bags){assert.ok(bag.z>=-7.3+bag.radius-1e-4);assert.ok(distanceToRope(bag,a,b)>=bag.radius+.065-1e-4);}
 assert.ok(Math.hypot(bags[0].x-bags[1].x,bags[0].z-bags[1].z)>=.86-1e-4);
});


test('only a nearby human can grab the nearest free suitcase and toggle release',()=>{
 const bags=createSuitcases(),h=body('human',0,0),post=body('stanchion-1',0,0);
 bags[0].x=.9;bags[0].z=0;bags[1].x=1.3;bags[1].z=0;
 assert.match(toggleSuitcaseGrab(post,bags),/Only/);assert.ok(bags.every(b=>!b.heldBy));
 assert.equal(toggleSuitcaseGrab(h,bags),null);assert.equal(bags[0].heldBy,h.id);assert.ok(!bags[1].heldBy);
 toggleSuitcaseGrab(h,bags);assert.ok(!bags[0].heldBy);
 h.x=5;assert.match(toggleSuitcaseGrab(h,bags),/closer/);assert.ok(bags.every(b=>!b.heldBy));
});
test('grabbed suitcase follows the human and remains collidable',()=>{
 const h=body('human',0,0),bag={...createSuitcases()[0],x:0,z:1};toggleSuitcaseGrab(h,[bag]);h.input={x:0,z:-1,sprint:true};
 for(let i=0;i<45;i++){
  stepWorld([h],1/30,[bag]);const distance=Math.hypot(h.x-bag.x,h.z-bag.z);
  assert.ok(distance<=1.1+1e-4);assert.ok(distance>=colliderRadius(h)+bag.radius-1e-4);
  assert.ok(bag.z>=-7.3+bag.radius-1e-4);
 }
 assert.ok(bag.z<-2);releaseSuitcase(h,[bag]);assert.ok(!bag.heldBy);
 const previous=bag.z;h.input={x:0,z:1,sprint:true};h.x=4;stepWorld([h],1/30,[bag]);assert.equal(bag.z,previous);
});
test('disconnected human automatically releases held luggage',()=>{
 const h=body('human',0,0),bag={...createSuitcases()[0],x:0,z:1};toggleSuitcaseGrab(h,[bag]);stepWorld([],1/30,[bag]);assert.ok(!bag.heldBy);
});

test('each rope stays within six metres when three stanchions run apart',()=>{
 const posts=[body('stanchion-1',-4,0),body('stanchion-2',0,0),body('stanchion-3',4,0)];
 posts[0].input={x:-1,z:-1,sprint:true};posts[1].input={x:0,z:1,sprint:true};posts[2].input={x:1,z:-1,sprint:true};
 for(let i=0;i<180;i++){
  stepWorld(posts,1/30);
  for(let j=0;j<2;j++)assert.ok(Math.hypot(posts[j+1].x-posts[j].x,posts[j+1].z-posts[j].z)<=6+1e-4);
 }
});
test('taut stanchions can still travel together',()=>{
 const a=body('stanchion-1',-3,0),b=body('stanchion-2',3,0);a.input=b.input={x:0,z:1,sprint:false};
 for(let i=0;i<30;i++)stepWorld([a,b],1/30);
 assert.ok(a.z>3);assert.ok(b.z>3);assert.ok(Math.abs(Math.hypot(a.x-b.x,a.z-b.z)-6)<1e-4);
});
test('joining an outlying stanchion resolves the new rope length without crossing desk',()=>{
 const a=body('stanchion-1',-10,-5),b=body('stanchion-3',10,-5),bags=createSuitcases();
 for(let i=0;i<30;i++)stepWorld([a,b],1/30,bags);
 assert.ok(Math.hypot(a.x-b.x,a.z-b.z)<=6+1e-4);
 assert.ok(a.z>=-7.3+.55);assert.ok(b.z>=-7.3+.55);
});
