import * as THREE from '/three.js';

export function addLuggage(scene){
 const tether=new THREE.Line(new THREE.BufferGeometry().setAttribute('position',new THREE.BufferAttribute(new Float32Array(6),3)),new THREE.LineBasicMaterial({color:'#d7c5a5'}));tether.visible=false;tether.frustumCulled=false;scene.add(tether);
 const models=new Map(),colors=['#9a633f','#607989','#897644','#796c82','#576c5d','#a6635c','#515d73','#ad9676'];
 const material=color=>new THREE.MeshStandardMaterial({color,roughness:.72});
 const rubber=material('#30352e'),metal=new THREE.MeshStandardMaterial({color:'#a9aea1',metalness:.7,roughness:.3});
 function build(index){
  const root=new THREE.Group(),shell=material(colors[index%colors.length]);
  function part(geo,mat,x,y,z){const m=new THREE.Mesh(geo,mat);m.position.set(x,y,z);m.castShadow=true;m.receiveShadow=true;root.add(m);return m;}
  part(new THREE.BoxGeometry(.64,.82,.38),shell,0,.54,0);
  for(const x of [-.24,-.12,0,.12,.24])part(new THREE.BoxGeometry(.025,.65,.018),shell,x,.54,.2);
  part(new THREE.BoxGeometry(.65,.024,.39),rubber,0,.54,0);
  for(const x of [-.22,.22])for(const z of [-.13,.13]){const wheel=part(new THREE.CylinderGeometry(.065,.065,.045,12),rubber,x,.065,z);wheel.rotation.z=Math.PI/2;}
  for(const x of [-.16,.16])part(new THREE.CylinderGeometry(.015,.015,.24,8),metal,x,1.04,0);
  part(new THREE.BoxGeometry(.36,.045,.06),rubber,0,1.16,0);
  part(new THREE.BoxGeometry(.15,.04,.055),rubber,0,.98,.08);
  part(new THREE.BoxGeometry(.09,.15,.025),material('#e9e1cc'),.2,.78,.217);
  scene.add(root);return root;
 }
 return {
  sync(cases){for(const [i,bag]of cases.entries()){
    let model=models.get(bag.id);if(!model){model=build(i);model.position.set(bag.x,0,bag.z);model.rotation.y=bag.angle;models.set(bag.id,model);}model.userData.target=bag;
  }},
  update(blend,players){tether.visible=false;for(const model of models.values()){
    const bag=model.userData.target;model.position.x+=(bag.x-model.position.x)*blend;model.position.z+=(bag.z-model.position.z)*blend;
    model.rotation.y+=Math.atan2(Math.sin(bag.angle-model.rotation.y),Math.cos(bag.angle-model.rotation.y))*blend;
    const holder=players.get(bag.heldBy);
    if(holder){const points=tether.geometry.attributes.position;points.setXYZ(0,holder.position.x,1.05,holder.position.z);points.setXYZ(1,model.position.x,1.16,model.position.z);points.needsUpdate=true;tether.visible=true;}
  }}
 };
}
