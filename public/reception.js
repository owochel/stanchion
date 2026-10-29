import * as THREE from '/three.js';
import {reception} from '/room-layout.js';

export function addReception(scene) {
  const material=color=>new THREE.MeshStandardMaterial({color,roughness:.85});
  const wood=material('#95735a'),stone=material('#eee6d4'),trim=material('#ba9b60'),ink=material('#34443c');
  function piece(geometry,mat,x,y,z,parent=scene){
    const m=new THREE.Mesh(geometry,mat);m.position.set(x,y,z);m.castShadow=true;m.receiveShadow=true;parent.add(m);return m;
  }
  function sign(text,width,height,fontSize=44){
    const canvas=document.createElement('canvas');canvas.width=1024;canvas.height=256;
    const ctx=canvas.getContext('2d');ctx.fillStyle='#eee6d4';ctx.fillRect(0,0,1024,256);
    ctx.fillStyle='#34443c';ctx.font=`500 ${fontSize}px sans-serif`;ctx.textAlign='center';ctx.textBaseline='middle';ctx.fillText(text,512,128);
    return new THREE.Mesh(new THREE.PlaneGeometry(width,height),new THREE.MeshBasicMaterial({map:new THREE.CanvasTexture(canvas)}));
  }
  const d=reception.desk;
  piece(new THREE.BoxGeometry(d.width-.12,d.height-.14,d.depth-.12),wood,d.x,(d.height-.14)/2,d.z);
  piece(new THREE.BoxGeometry(d.width,.14,d.depth),stone,d.x,d.height-.07,d.z);
  piece(new THREE.BoxGeometry(d.width-.2,.08,.035),trim,d.x,.15,d.z+d.depth/2-.04);
  const plaque=sign('R E C E P T I O N',3.1,.52,64);plaque.position.set(d.x,.76,d.z+d.depth/2+.006);scene.add(plaque);
  // Thin timber strips give the counter a tactile, slatted front.
  for(let x=-d.width/2+.2;x<d.width/2;x+=.22)piece(new THREE.BoxGeometry(.045,.78,.025),trim,d.x+x,.68,d.z+d.depth/2-.035);
  const staff=reception.staff.map((npc,index)=>{
    const root=new THREE.Group();root.position.set(npc.x,0,npc.z);scene.add(root);
    const uniform=material(npc.uniform),skin=material(npc.skin),hair=material(index?'#47362c':'#242b28');
    const torso=piece(new THREE.CapsuleGeometry(.27,.55,5,12),uniform,0,1.15,0,root);
    const head=new THREE.Group();head.position.y=1.91;root.add(head);
    piece(new THREE.SphereGeometry(.22,20,16),skin,0,0,0,head);
    piece(new THREE.SphereGeometry(.228,20,12,0,Math.PI*2,0,Math.PI*.47),hair,0,.045,0,head);
    for(const side of [-1,1]){
      piece(new THREE.SphereGeometry(.023,8,8),ink,side*.075,.005,.203,head);
      piece(new THREE.CapsuleGeometry(.10,.6,4,10),ink,side*.15,.48,0,root);
      piece(new THREE.BoxGeometry(.2,.13,.34),ink,side*.15,.10,.07,root);
    }
    const arms=[];
    for(const side of [-1,1]){
      const arm=new THREE.Group();arm.position.set(side*.34,1.43,0);root.add(arm);
      piece(new THREE.CapsuleGeometry(.085,.4,4,10),uniform,0,-.25,0,arm);
      piece(new THREE.SphereGeometry(.085,10,10),skin,0,-.52,0,arm);arms.push(arm);
    }
    // Cream shirt insert and a staff badge distinguish NPCs from the visitor.
    piece(new THREE.BoxGeometry(.12,.32,.035),stone,0,1.33,.27,root);
    piece(new THREE.BoxGeometry(.14,.085,.025),trim,.17,1.28,.25,root);
    const name=sign(`${npc.name.toUpperCase()}  /  STAFF`,1.05,.22,62);name.position.set(npc.x,d.height+.13,d.z+.45);scene.add(name);
    piece(new THREE.BoxGeometry(.65,.035,.27),ink,npc.x,d.height+.025,d.z-.15);
    piece(new THREE.BoxGeometry(.06,.2,.06),ink,npc.x,d.height+.12,d.z-.3);
    piece(new THREE.BoxGeometry(.65,.4,.07),ink,npc.x,d.height+.36,d.z-.3);
    const screen=piece(new THREE.BoxGeometry(.55,.3,.012),material('#a4beb2'),npc.x,d.height+.36,d.z-.342);
    screen.castShadow=false;
    return {npc,head,torso,arms,index};
  });
  return function updateReception(now,players){
    for(const {npc,head,torso,arms,index} of staff){
      const nearby=players.filter(p=>Math.hypot(p.x-npc.x,p.z-npc.z)<5 && p.z>npc.z).sort((a,b)=>Math.hypot(a.x-npc.x,a.z-npc.z)-Math.hypot(b.x-npc.x,b.z-npc.z))[0];
      head.rotation.y=nearby?Math.max(-.8,Math.min(.8,Math.atan2(nearby.x-npc.x,nearby.z-npc.z))):Math.sin(now*.00045+index)*.12;
      torso.scale.y=1+Math.sin(now*.002+index)*.008;
      arms[0].rotation.x=-.22+Math.sin(now*.002+index)*.06;
      arms[1].rotation.z=nearby?-2.25+Math.sin(now*.006+index)*.18:-.12;
      arms[1].rotation.x=nearby?-.25:-.2+Math.sin(now*.002+index)*.06;
    }
  };
}
