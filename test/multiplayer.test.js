import {test} from 'node:test';
import assert from 'node:assert/strict';
import {spawn} from 'node:child_process';
import {WebSocket} from 'ws';
const pause = ms=>new Promise(resolve=>setTimeout(resolve,ms));
async function until(fn){for(let i=0;i<100;i++){if(fn())return;await pause(25);}throw new Error('Timed out waiting for multiplayer state');}
test('four roles, authoritative movement, duplicate rejection, slot release, and static routes', {timeout:15000}, async t=>{
 const server=spawn(process.execPath,['server.js'],{env:{...process.env,PORT:'3107'},stdio:['ignore','pipe','pipe']});
 const clients=[];t.after(()=>{for(const c of clients)c.ws.terminate();server.kill();});
 let ready=false,errors='';server.stdout.on('data',d=>{if(String(d).includes('Local:'))ready=true;});server.stderr.on('data',d=>errors+=d);
 await until(()=>ready||errors);assert.equal(errors,'');
 for(const path of ['/','/app.js','/style.css','/three.js','/three.core.js','/api/info'])assert.equal((await fetch(`http://localhost:3107${path}`)).status,200);
 for(let i=0;i<5;i++){const c={ws:new WebSocket('ws://localhost:3107'),messages:[]};clients.push(c);c.ws.on('message',d=>{const m=JSON.parse(d);c.messages.push(m);if(m.type==='welcome')c.id=m.id;if(m.type==='state')c.state=m;});await until(()=>c.id);}
 const roles=['human','stanchion-1','stanchion-2','stanchion-3'];for(let i=0;i<4;i++)clients[i].ws.send(JSON.stringify({type:'join',role:roles[i],name:`Player ${i}`}));
 await until(()=>clients.every(c=>c.state?.players.length===4));
 clients[4].ws.send(JSON.stringify({type:'join',role:'human'}));await until(()=>clients[4].messages.some(m=>m.type==='error'));assert.equal(clients[4].state.players.length,4);
 clients[0].ws.send(JSON.stringify({type:'input',x:1,z:0,sprint:true}));await until(()=>clients[1].state.players.find(p=>p.id===clients[0].id)?.x>.5);
 clients[0].ws.send(JSON.stringify({type:'input',x:0,z:0}));
 const p=clients[1].state.players.find(p=>p.id===clients[0].id);assert.ok(p.x<3,'server limits movement by elapsed time');
 clients[0].ws.close();await until(()=>clients[4].state.players.length===3);clients[4].ws.send(JSON.stringify({type:'join',role:'human'}));await until(()=>clients[4].messages.some(m=>m.type==='joined'));
 clients[4].ws.send(JSON.stringify({type:'leave'}));await until(()=>clients[1].state.players.length===3);
});
