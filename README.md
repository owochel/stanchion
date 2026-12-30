# Stanchion

Three queue posts, two velvet ropes and one human. What happens when the barriers start moving?

- **[Physical build](#robots)** — Drive three stanchions on omniwheels from a single controller. [Firmware](#firmware) · [Board files and CAD](#board-files-and-cad)
- **[Browser room](#browser-room)** — Play a stanchion or the human with up to three friends. No robot hardware needed. [Host](#host-a-room) · [Join](#join-a-room) · [Controls](#controls)

## Robots

Steer the leader from its browser controls. It sends motion commands to the other two posts over ESP-NOW.

| Mode | What the three robots do |
| --- | --- |
| Mirror | All three respond to the same command together. |
| Caterpillar | The second and third robots replay the command in sequence. With a one-second delay, they start one and two seconds after the leader. |

The followers copy commands, so their paths depend on where they start. The map estimates each robot’s position and heading from its motion. Those estimates can drift.

### Firmware

- [Caterpillar](ArduinoCode/Stanchion_Caterpillar/) includes both modes, the browser controls and the position map. Start here to switch between formations.
- [Follow Sync Map](ArduinoCode/Stanchion_Follow_Sync_Map/) is the earlier synchronized version with position estimates.
- [Individual stanchion diagnostics](ArduinoCode/Individual_Stanchion/) covers step timing on a single base.

The firmware guides are in Chinese. Use the same firmware version across the group and assign each robot a different `ROBOT_ID`. Robot 1 leads. Robots 2 and 3 follow.

### Board files and CAD

[<img src="hardware/RevD/2026-v1/top.png" width="48%" alt="Component side of the Stanchion omniwheel controller with three driver sockets">](hardware/RevD/2026-v1/top.png) [<img src="hardware/RevD/2026-v1/bottom.png" width="48%" alt="Reverse side with a gold stanchion in the exposed copper">](hardware/RevD/2026-v1/bottom.png)

*Omniwheel controller, Rev D · 2026 v1 · 70 × 50 mm · two layers*

| Part | Files |
| --- | --- |
| Controller | [Schematic](hardware/RevD/2026-v1/Fusion/Stanchion-RevD.sch) · [Board layout](hardware/RevD/2026-v1/Fusion/Stanchion-RevD.brd) |
| Fabrication | [Ordering guide and checks](hardware/RevD/2026-v1/) · [Bare-board ZIP](hardware/RevD/2026-v1/Stanchion-2026-v1-JLCPCB.zip) |
| Mechanical base | [Editable STEP model](stanchion_base.stp) · [STL preview](stanchion_base.stl) |

**Before flashing Rev D**, check the pin map. This board uses D5 for motor 1 direction and D0/A0 for motor voltage sensing through R2 and R3. Older sketches that drive direction on D0 are incompatible. Follow the [firmware checks](ArduinoCode/Stanchion_Caterpillar/README.md) with the wheels raised before floor testing.

## Browser room

Up to four players share a 3D room over a local network. Try opening two tabs on one computer and choosing a different stanchion in each. A rope appears between them. Move apart until it pulls taut, then try moving together.

### Host a room

The host needs Git and Node.js 20 or newer. Run these commands on the host computer.

```sh
git clone https://github.com/owochel/stanchion.git
cd stanchion
npm ci
npm start
```

1. Open [localhost:3000](http://localhost:3000) on the host. Keep the terminal open and the computer awake.
2. Select **Invite your people** and share the Wi-Fi address with players on the same network. You can also copy it from the terminal.
3. If several addresses appear, choose the host’s shared Wi-Fi or Ethernet address. Other devices need the full address including the port. On a phone, `localhost` points to the phone itself.

Use a trusted network. Anyone who can reach the server can join an open slot. The room has no accounts or access codes.

### Join a room

Open the host’s link in a WebGL browser on the same network. Enter a name, choose **Human** or one of the three **Stanchion** roles, then select **Enter the room**. You only need a browser.

Each body belongs to one player at a time. **Leave body** releases a slot immediately. Closing a tab releases it when the server detects the disconnect.

### Controls

| Action | Control |
| --- | --- |
| Move relative to the camera | WASD, arrow keys or on-screen arrows |
| Run | Hold Shift while moving |
| Orbit or zoom | Drag to orbit, scroll to zoom |
| Grab or release a suitcase as the human | E or **Grab suitcase** |
| Add a visitor | **+ Spawn visitor** |
| Release your slot | **Leave body** |

<details>
<summary><strong>How the ropes, luggage and visitors interact</strong></summary>

- **Ropes** connect occupied posts in a chain. Each span stretches up to six metres between post centres. A taut rope limits how far the posts can move apart. Players can push against the ropes.
- **Luggage** starts in the four corners, two suitcases per corner. Push a suitcase with a body, sweep it with a rope or take its handle as the human. Disconnecting releases the handle.
- **Visitors** queue at reception, check in for three seconds and leave. Up to eight can be present without taking player slots. They wait when the path is blocked.
- **Reception** has two staff members, Alex and Sam. They greet nearby players. The desk, staff and corner posts block movement.

</details>

<details>
<summary><strong>Restart, update or change the port</strong></summary>

Press Ctrl+C to stop the server. Run `npm start` from the project directory to restart. The room lives in memory, so everyone will need to rejoin and choose a body.

To update a Git checkout, stop the server, run `git pull` and `npm ci`, then start it again. Refresh each browser.

To use port 3001 on macOS or Linux, run `PORT=3001 npm start`. In Windows PowerShell, run the following commands.

```powershell
$env:PORT=3001
npm start
```

Share the new address with its matching port.

</details>

<details>
<summary><strong>Troubleshooting and hosting</strong></summary>

| Symptom | What to check |
| --- | --- |
| Only the host can connect | Check the address, port and shared network. A VPN can change the suggested address. Guest Wi-Fi may isolate devices. Check local firewall permissions for Node.js. |
| Copy address fails | Select and copy the address manually. Some browsers restrict clipboard access over HTTP. |
| `EADDRINUSE` | Stop the previous server or choose another port. |
| All roles are taken | Wait for a slot or ask someone to select **Leave body**. |
| The scene looks outdated or fails to load | Refresh after updating. Check WebGL support and hardware acceleration. |

The project runs a single Node.js process on `0.0.0.0` using the `PORT` environment variable or port 3000. Static hosting alone cannot run the room. Internet hosting would require a persistent server for HTTP and WebSockets, encrypted connections and access controls. This repository only configures local play.

</details>

## Development

Run `npm test` after `npm ci`. The multiplayer test uses port 3107. The server computes movement and collisions 30 times per second, and each browser smooths the positions it receives.

| System | Source |
| --- | --- |
| HTTP, WebSockets and room state | [server.js](server.js) |
| Movement, collisions and rope constraints | [game.js](game.js) · [room layout](public/room-layout.js) |
| Visitor navigation and queues | [visitors.js](visitors.js) |
| Three.js scene, controls and networking | [app.js](public/app.js) · [luggage](public/luggage.js) · [reception](public/reception.js) |
| Lobby and interface | [index.html](public/index.html) · [style.css](public/style.css) |
| Tests | [Physics](test/game.test.js) · [Multiplayer](test/multiplayer.test.js) · [Visitors](test/visitors.test.js) |
