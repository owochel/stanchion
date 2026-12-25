# Stanchion

A shared 3D room for **four players: three stanchions and one human**. Move around together, connect the stanchions with velvet ropes, and push against other players and barriers.

This is a free-roam local-network prototype. There are no scores, accounts, or saved sessions!

## Omniwheel controller PCB

[Stanchion 2026 v1 board files and JLCPCB ordering guide](hardware/RevD/2026-v1/) · [Bare-board ZIP](hardware/RevD/2026-v1/Stanchion-2026-v1-JLCPCB.zip)

This PCB uses D5 for motor 1 direction and D0 for voltage sensing. Check the firmware pin map before flashing.

## Host a room

Only the host needs to install the project. Everyone else joins in a browser.

### 1. Get the project

Install **Node.js 20 or newer** and Git. Clone the repository and install its dependencies:

```sh
git clone https://github.com/owochel/stanchion.git
cd stanchion
npm ci
```

If the repository is private, your GitHub account needs access to clone it. Alternatively, download and extract the repository ZIP from GitHub, then open a terminal in the extracted folder.

### 2. Start the server

```sh
npm start
```

The terminal prints two types of addresses:

```text
Local: http://localhost:3000
Wi-Fi: http://192.168.1.42:3000
```

**The Wi-Fi address above is only an example. Use the actual address printed by your server.** It can change when you change networks or reconnect.

Open **http://localhost:3000** on the host computer. Keep the server terminal open and the computer awake while playing. If your operating system asks, allow Node.js incoming connections on your trusted local network.

### 3. Invite the other players

Click **Invite your people** in the game and copy the address, or share the Wi-Fi address from the terminal. All players must connect to the same Wi-Fi or reachable local network.

If the server prints multiple addresses, use the one belonging to your shared Wi-Fi or Ethernet connection. The invite panel uses the first address; a VPN or virtual network adapter can cause it to choose the wrong one.

## Join a room

1. Connect your computer, phone, or tablet to the host's Wi-Fi.
2. Open the **address supplied by the host** in a modern browser with WebGL support. Include `http://` and the port, such as `:3000`.
3. Enter your name.
4. Choose an available body: **Human**, **Stanchion 01**, **Stanchion 02**, or **Stanchion 03**.
5. Click **Enter the room**.

Joining players do **not** need Node.js, Git, a GitHub account, or repository access. Do not use `localhost` on another device: that refers to that device, not the host computer.

There is one slot per body. When all four are occupied, new visitors must wait for someone to leave. Click **Leave body** to release your slot. Closing a tab also releases it once the server detects the disconnect. You can use multiple browser tabs on one computer to try multiplayer.

## Controls

| Action | Control |
| --- | --- |
| Move relative to the camera | WASD or arrow keys |
| Run | Hold Shift while moving |
| Orbit the camera | Drag the scene |
| Zoom | Scroll |
| Move on a phone or tablet | On-screen arrows |
| Free your player slot | Leave body |

## Collisions and ropes

The three occupied stanchion roles form a chain of burgundy velvet ropes. Ropes appear when at least two stanchions are present and follow them as they move.

The human and stanchion bases have circular colliders. Ropes act as solid barriers, and players and ropes push one another on contact. The room's four corner posts also block movement; the floor bounds keep players inside. Each rope has a maximum span of **6 metres between stanchion centres**. At full stretch it becomes taut and holds the connected stanchions together, so they must move together to travel farther. The two spans are constrained independently.

The server computes movement and collisions for everyone at 30 updates per second, with smaller collision steps to prevent tunneling. Browsers smooth the received positions.

## Suitcases

Eight wheeled suitcases start in the corners, two per corner. Walk into one as the human or any stanchion to push it. Suitcases collide with players, velvet ropes, one another, the desk, staff, and room posts. Moving the stanchions sweeps their ropes into the luggage and pushes it. The human can approach a suitcase and press **E** (or tap **Grab suitcase**) to take its handle. Move to drag it; press **E** again to release. Leaving or disconnecting releases the handle. Positions are shared by the server and reset when it restarts.

## NPC visitors

Click **+ Spawn visitor** to add a shared NPC at the entrance. Visitors walk to the reception desk, queue in arrival order, check in for three seconds, then walk out and disappear. Extra visitors wait in a line near reception. Labels show each visitor’s current task. Visitors navigate around players, ropes, luggage, and furniture and have solid colliders. A completely blocked route makes them wait until a path opens. Up to eight can be active at once; they do not take player slots.

## Reception

A timber reception counter sits at the back of the room with two non-player staff members, Alex and Sam. They idle behind their workstations, look toward nearby players, and wave in greeting. They do not occupy any of the four player slots. The desk and staff block player movement; the staff stay at their posts.

## Stop, restart, and update

- **Stop:** press `Ctrl+C` in the server terminal.
- **Restart:** run `npm start` again. Players reconnect and choose their roles again.
- **Update:** stop the server, run `git pull` and `npm ci`, then run `npm start`. Players should refresh their browsers to load updated visuals.

Restarting the server resets the room. Player names and positions are stored only in memory.

### Use a different port

macOS / Linux:

```sh
PORT=3001 npm start
```

Windows PowerShell:

```powershell
$env:PORT=3001
npm start
```

Share the address with the matching port, such as `http://192.168.1.42:3001`.

## Troubleshooting

| Problem | What to check |
| --- | --- |
| Other devices cannot open the room | Confirm the same local network, correct host address and port, and that the server is running. |
| The host can play but nobody else can connect | Allow Node.js or the chosen port through the host's firewall on your trusted network. Guest, school, or hotel Wi-Fi may block connections between devices. |
| Invite link points to the wrong network | Use the Wi-Fi or Ethernet address printed in the terminal instead of a VPN or virtual adapter address. |
| `EADDRINUSE` on startup | Another process is using the port. Stop the previous server or choose another port. |
| A body is unavailable | Someone is using it. Ask them to leave, close their tab, or wait for disconnect detection. |
| Old visuals after an update | Refresh the page; if necessary, perform a hard refresh. |
| The browser says it needs WebGL | Use a browser/device with WebGL support and hardware acceleration enabled. |
| Copy address does not work | Select the address in the invite panel and copy it manually. Some browsers restrict clipboard access over local HTTP. |

## Hosting on the internet

**Creating this GitHub repository does not host the game. GitHub Pages cannot run this Node.js/WebSocket server.** The instructions above host it on your own computer for your local network.

For players on different networks, deployment would need a continuously running Node.js service that supports WebSockets, serves this project with `npm start`, and routes HTTPS and WebSocket connections to the same server. Use one server instance because room state lives in memory. This project reads the `PORT` environment variable and binds to `0.0.0.0`.

Public deployment is not configured here. There are no passwords, private room codes, or access controls; anyone who can reach the running server can occupy an open slot. Add those features before using it as a private internet game.

## Development

```sh
npm test
```

Tests cover movement speed and bounds, player/rope/post collisions, four-player joining, duplicate role rejection, synchronized movement, slot release, and served resources. The integration test temporarily uses port **3107**; leave that port free when testing.

| File | Purpose |
| --- | --- |
| `server.js` | HTTP assets, WebSocket connections, role slots, and simulation loop |
| `game.js` | Shared-world movement and server-side collision rules |
| `public/app.js` | Three.js room, avatars, ropes, input, and networking |
| `public/index.html` | Lobby and game interface |
| `public/style.css` | Interface styling and responsive layouts |
| `test/` | Movement, collision, and multiplayer tests |

Three.js and WebSocket dependencies are served locally after installation. Optional Google Fonts fall back to system fonts offline.
