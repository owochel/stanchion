import http from 'node:http';
import {readFile} from 'node:fs/promises';
import {networkInterfaces} from 'node:os';
import {fileURLToPath} from 'node:url';
import {WebSocketServer, WebSocket} from 'ws';
import {randomUUID} from 'node:crypto';
import {roles, createPlayer, stepWorld} from './game.js';
const port = Number(process.env.PORT || 3000);
const addresses = Object.values(networkInterfaces()).flat().filter(n => n.family === 'IPv4' && !n.internal).map(n => `http://${n.address}:${port}`);
const files = {'/': ['public/index.html','text/html'], '/style.css':['public/style.css','text/css'], '/app.js':['public/app.js','text/javascript'], '/three.js':['node_modules/three/build/three.module.js','text/javascript'], '/three.core.js':['node_modules/three/build/three.core.js','text/javascript']};
const server = http.createServer(async (req,res) => {
  const path = new URL(req.url, 'http://localhost').pathname;
  if (path === '/api/info') {res.writeHead(200, {'Content-Type':'application/json'}); res.end(JSON.stringify({addresses})); return;}
  const entry = files[path];
  if (!entry) {res.writeHead(404); res.end('Not found'); return;}
  try {const body = await readFile(fileURLToPath(new URL(entry[0], import.meta.url))); res.writeHead(200, {'Content-Type':entry[1], 'Cache-Control':'no-cache'}); res.end(body);} catch {res.writeHead(500);res.end('Unable to load resource');}
});
const wss = new WebSocketServer({server, maxPayload: 2048});
const players = new Map();
const send = (ws, data) => {if(ws.readyState === WebSocket.OPEN) ws.send(JSON.stringify(data));};
function broadcast() {
  const state = {type:'state', players:[...players.values()].map(({input,...p}) => p)};
  for (const ws of wss.clients) if(ws.bufferedAmount < 65536) send(ws,state);
}
wss.on('connection', ws => {
  ws.id = randomUUID(); ws.alive = true;
  ws.on('pong', () => ws.alive = true);
  send(ws,{type:'welcome',id:ws.id}); broadcast();
  ws.on('message', raw => {
    let m; try {m = JSON.parse(raw);} catch {return;}
    if (!m || typeof m !== 'object') return;
    if(m.type === 'join') {
      if(players.has(ws.id)) return;
      if(!roles.includes(m.role) || [...players.values()].some(p => p.role === m.role)) {send(ws,{type:'error',message:'That role was just taken. Choose an open slot.'});return;}
      players.set(ws.id, createPlayer(ws.id,m.role,m.name));send(ws,{type:'joined'});broadcast();
    }
    if(m.type === 'leave') {players.delete(ws.id);broadcast();}
    if(m.type === 'input' && players.has(ws.id)) {
      if(typeof m.x !== 'number' || typeof m.z !== 'number' || !Number.isFinite(m.x) || !Number.isFinite(m.z)) return;
      players.get(ws.id).input = {x:Math.max(-1,Math.min(1,m.x)),z:Math.max(-1,Math.min(1,m.z)),sprint:m.sprint === true};
      players.get(ws.id).lastInput = Date.now();
    }
  });
  ws.on('close', () => {players.delete(ws.id);broadcast();});
  ws.on('error', () => ws.terminate());
});
setInterval(() => {for(const p of players.values()) {if(Date.now() - (p.lastInput || 0) > 1000) p.input = {x:0,z:0,sprint:false};}stepWorld(players.values(),1/30);broadcast();},1000/30);
setInterval(() => {for(const ws of wss.clients) {if(!ws.alive) {ws.terminate();continue;}ws.alive=false;ws.ping();}},10000);
server.listen(port,'0.0.0.0', () => console.log(`\nSTANCHION — four bodies, one room\nLocal: http://localhost:${port}\n${addresses.map(a => `Wi-Fi: ${a}`).join('\n')}\n`));
