import {test} from 'node:test';
import assert from 'node:assert/strict';
import {createPlayer, movePlayer, stepWorld, colliderRadius} from '../game.js';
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
