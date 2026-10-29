import {test} from 'node:test';
import assert from 'node:assert/strict';
import {spawnVisitor,updateVisitors,visitorState,visitorLimit} from '../visitors.js';
import {stepWorld,createSuitcases} from '../game.js';
test('visitors check in one at a time and leave in arrival order',()=>{
 const visitors=[],bags=createSuitcases();
 for(let i=1;i<=3;i++)spawnVisitor(visitors,i);
 const checked=[],departed=[];let sawWaiting=false;
 for(let tick=0;tick<4000&&visitors.length;tick++){
  const ids=visitors.map(p=>p.id);
  updateVisitors(visitors,[],bags,1/30);stepWorld(visitors,1/30,bags);
  assert.ok(visitors.filter(p=>p.phase==='checking-in').length<=1);
  for(const p of visitors){if(p.phase==='waiting')sawWaiting=true;if(p.phase==='leaving'&&!checked.includes(p.id))checked.push(p.id);}
  for(const id of ids)if(!visitors.some(p=>p.id===id))departed.push(id);
 }
 assert.ok(sawWaiting,'extra visitors wait near reception');
 assert.deepEqual(checked,['visitor-1','visitor-2','visitor-3']);
 assert.deepEqual(departed,['visitor-1','visitor-2','visitor-3']);
 assert.equal(visitors.length,0);
});
test('spawn limit and wire state exclude navigation internals',()=>{
 const visitors=[];for(let i=0;i<visitorLimit;i++)assert.ok(spawnVisitor(visitors,i));
 assert.equal(spawnVisitor(visitors,99),null);
 const state=visitorState(visitors);assert.equal(state.length,8);assert.ok(!('route' in state[0]));
});

test('NPC cannot push aside or cross a stationary velvet rope',()=>{
 const visitors=[];const npc=spawnVisitor(visitors,1);npc.x=0;npc.z=2;npc.input={x:0,z:-1,sprint:false};
 const posts=[{id:'a',role:'stanchion-1',x:-3,z:0,angle:0,input:{x:0,z:0}},{id:'b',role:'stanchion-2',x:3,z:0,angle:0,input:{x:0,z:0}}];
 for(let i=0;i<180;i++){stepWorld([...posts,npc],1/30);assert.ok(npc.z>=.415-1e-5);}
 assert.equal(posts[0].x,-3);assert.equal(posts[1].x,3);assert.equal(posts[0].z,0);assert.equal(posts[1].z,0);
});
test('moving ropes push NPC visitors without passing through them',()=>{
 const visitors=[];const npc=spawnVisitor(visitors,1);npc.x=0;npc.z=0;
 const posts=[{id:'a',role:'stanchion-1',x:-3,z:-2,input:{x:0,z:1,sprint:true}},{id:'b',role:'stanchion-2',x:3,z:-2,input:{x:0,z:1,sprint:true}}];
 for(let i=0;i<60;i++){stepWorld([...posts,npc],1/30);assert.ok(npc.z>=posts[0].z+.415-1e-5);}
 assert.ok(npc.z>2);
});
