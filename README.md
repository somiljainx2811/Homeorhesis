<div align="center">

<img src="assets/banner.svg" alt="Homeorhesis: design, stress-test and break distributed systems" width="100%">

<br>

<img src="https://img.shields.io/badge/C%2B%2B-17-5468F0?style=for-the-badge&logo=cplusplus&logoColor=white&labelColor=1A1C23" alt="C++17">
<img src="https://img.shields.io/badge/WebGPU-wgpu--native-5468F0?style=for-the-badge&logo=webgpu&logoColor=white&labelColor=1A1C23" alt="WebGPU via wgpu-native">
<img src="https://img.shields.io/badge/Window-GLFW-9B6BFF?style=for-the-badge&labelColor=1A1C23" alt="GLFW">
<img src="https://img.shields.io/badge/Tested_on-Fedora_Linux-F5A525?style=for-the-badge&logo=fedora&logoColor=white&labelColor=1A1C23" alt="Fedora Linux">
<img src="https://img.shields.io/badge/CI-GitHub_Actions-3ED68C?style=for-the-badge&logo=githubactions&logoColor=white&labelColor=1A1C23" alt="GitHub Actions">
<img src="https://img.shields.io/badge/Runs-100%25_offline-3ED68C?style=for-the-badge&labelColor=1A1C23" alt="100% offline">
<img src="https://img.shields.io/badge/%C2%A9-All_rights_reserved-F5606B?style=for-the-badge&labelColor=1A1C23" alt="All rights reserved">

<br><br>

<img src="assets/typing.svg" alt="Draw a system. Hit it with a DDoS. Watch what survives." width="900">

<br>

<b>
<a href="#why">Why</a> &nbsp;·&nbsp;
<a href="#features">Features</a> &nbsp;·&nbsp;
<a href="#how-it-works">How it works</a> &nbsp;·&nbsp;
<a href="#screenshots">Screenshots</a> &nbsp;·&nbsp;
<a href="#quick-start">Quick start</a> &nbsp;·&nbsp;
<a href="#using-it">Using it</a> &nbsp;·&nbsp;
<a href="#configuration">Configuration</a> &nbsp;·&nbsp;
<a href="#continuous-integration">CI</a> &nbsp;·&nbsp;
<a href="#faq">FAQ</a>
</b>

<br><br>

<img src="assets/divider.svg" alt="" width="80%">

<br>

<img src="assets/stats.svg" alt="11 component types, 9 threat scenarios, 4 request modes, 5 balancing algorithms, 5 templates, no account needed" width="900">

</div>

<br>

**Homeorhesis** is a desktop workbench for *thinking about* distributed systems. You draw an architecture (clients,
gateways, load balancers, services, caches, queues, databases, firewalls, CDNs), press **Run**, and watch requests
travel hop by hop on a virtual clock. Then you make it hurt: launch a DDoS, intercept a link, partition the network,
unleash a chaos monkey, and see which of your design choices (retries, circuit breakers, rate limits, autoscaling,
TLS, caching) actually keep the system standing. Any component can also be backed by a **real Python, Node.js or
Bash process** that you edit in the built-in code editor.

> **Everything runs on your machine.** There is no account, no cloud and no telemetry. The app opens no network
> connections of its own; only the scripts *you* choose to run can.

It is a native C++17 application: a GLFW window, a [wgpu-native](https://github.com/gfx-rs/wgpu-native) (Vulkan)
renderer that draws its own interface, and plain JSON project files.

<a id="why"></a>

## Why Homeorhesis?

Whiteboard diagrams are static. They cannot tell you what happens when the cache is cold, when one replica dies, or
when a botnet hits the edge at 120 requests per second. Load-testing a real stack takes infrastructure and time.
Homeorhesis sits in between: fast enough to try an idea in a minute, concrete enough that the numbers move.

> **About the name.** *Homeorhesis* (Greek *homoios* "similar" + *rhein* "to flow") is the idea, coined by the biologist
> C. H. Waddington, of a system that keeps a stable *trajectory* while it is being pushed around: it returns to its
> course after a disturbance. That is the question this tool asks of an architecture: when load spikes, a node dies
> or an attacker shows up, does the system return to its course? Projects saved under the earlier name (DistSim)
> still open: the old `distsim.project` file format and the `~/DistSim` folder are recognised.

<table>
<tr>
<td width="25%" valign="top">

### Visual
Drag components from the sidebar, connect them by dragging an edge dot, group them into zones, undo anything.

</td>
<td width="25%" valign="top">

### Honest about failure
Packet loss, timeouts, overload, crashes, partitions and attacks are first-class, not afterthoughts.

</td>
<td width="25%" valign="top">

### Scriptable
A terminal for the simulation, a code editor for real worker processes, and replayable scenarios.

</td>
<td width="25%" valign="top">

### Shareable
One click exports the diagram as PNG, JPG or SVG, and projects are small, readable JSON files.

</td>
</tr>
</table>

<a id="features"></a>

## Features

<div align="center">
<img src="assets/features.svg" alt="Build, Simulate, Attack, Script and Export" width="900">
</div>

### Home page: pick up where you left off

Homeorhesis opens on a start page: **Continue** your most recent project, **Open** any saved project or recorded scenario,
start a **blank** canvas, or begin from one of five **templates**. Click the logo (or run *Go to Home* from the
command palette) to return to it at any time.

### Components: eleven building blocks

| Component | What it does in the simulation |
| --- | --- |
| **Client** | Generates requests (see [Request generation](#request-generation)). |
| **API Gateway** | Single entry point; a natural place for rate limiting and circuit breaking. |
| **Load Balancer** | Spreads traffic with a chosen algorithm and skips unhealthy targets. |
| **Service** | Business logic with a capacity, a queue, instances and optional autoscaling. |
| **Worker** | Slow background processing. |
| **Database** | Durable storage, and the target that SQL injection tries to breach. |
| **Cache** | Answers a configurable percentage of requests without going further (hit ratio). |
| **Message Queue** | Buffers work so producers and consumers decouple. |
| **Firewall / WAF** | Blocks a configurable percentage of malicious traffic before it reaches the origin. |
| **CDN / Edge** | Edge cache plus attack absorption in front of the origin. |
| **Attacker** | A botnet or intruder you aim at any component. |

Select a component and change its **name** in the inspector (or press <kbd>F2</kbd> / double-click the label) to call
it *Checkout API* or *Mobile client*. Tiles show their live utilisation, instance count, request mode and a pulsing
red outline while compromised.

### Request generation

Each client has its own request mode, set in the inspector under **Requests**:

| Mode | Behaviour |
| --- | --- |
| **Manual** | Sends only when you press <kbd>T</kbd> or *Send message*: a one-time request. |
| **Interval** | Sends every *N* seconds, steadily. |
| **Random** | Sends at random gaps between a minimum and a maximum. |
| **Burst** | Sends *N* requests at once, every interval. |

Optionally stop after a fixed number of requests; the inspector shows how many have been sent.

### Strategies from architecture, cloud, network and distributed-systems design

<div align="center">
<img src="assets/threats.svg" alt="Matrix of which defences help against which threats" width="900">
</div>

| Area | Modelled |
| --- | --- |
| **Load balancing** | Broadcast, round robin, random, least loaded, sticky (hash). Dead targets are skipped. |
| **Scaling** | Instances per service, capacity per instance, queue length with overload drops, and an **autoscaler**: scales out above 80 % utilisation after a 2 s warm-up and 3 s cooldown, and back in below 30 % after 10 s. |
| **Caching and edge** | Cache hit ratio; CDN absorption; cache hits shorten the path and show up in the timeline. |
| **Resilience** | Retries with exponential backoff (200 ms · 2ⁿ), per-request timeouts, **circuit breaker** (opens after 5 failures for 5 s, then half-open), rate limiting. |
| **Network** | Per-link latency and packet loss, **TLS** links, cut links, a network-wide congestion multiplier, partitions. |
| **Security** | Firewall / WAF and CDN filtering, TLS tamper detection, breach rolls for SQL injection and brute force. |
| **Fault tolerance** | Crash / restart any component, zone outages for a whole group, a chaos monkey that crashes and restarts at random. |
| **Delivery** | Hop-by-hop engine on a virtual clock with 0.25× to 4× speed, step-by-step mode, and recorded scenarios you can replay exactly. |

### Threats and scenarios

Open the **Threats** tab for one-click scenarios, each with a duration of 10, 20, 40 or 90 seconds:

| Scenario | What happens |
| --- | --- |
| **DDoS flood** | An Attacker node floods the target with requests until capacity, queues or filters give. |
| **Slowloris** | Slow connections eat capacity (a 30 % penalty) without a spike in volume. |
| **SQL injection** | Malicious queries try to reach and breach the data tier; a firewall in front stops them. |
| **Brute force** | Credential guessing against a login endpoint. |
| **Man-in-the-middle** | Intercepts a selected connection. Plain links get tampered with; **TLS** links detect it. |
| **Network partition** | Cuts every link between the selected components and the rest. |
| **Congestion** | Latency across the whole network goes up fourfold. |
| **Chaos monkey** | Crashes random components and restarts them a few seconds later. |
| **Zone outage** | Takes a selection (or a whole group) down together, then brings it back. |

The Attacker node can also be configured by hand in the inspector (attack type, intensity, launch / stop).

### Terminal: drive the simulation by keyboard

The **Terminal** tab (<kbd>Ctrl</kbd>+<kbd>\`</kbd>) is a small command shell with history (<kbd>↑</kbd>/<kbd>↓</kbd>). Type
`help` for the full list.

```text
> add client
> add lb
> connect client "Load Balancer"
> set client traffic random
> set Service capacity 40
> run
> attack ddos "Load Balancer"
> sh ls ~/Homeorhesis            # or:  !ls ~/Homeorhesis
```

<details>
<summary><b>All terminal commands</b></summary>
<br>

| Group | Commands |
| --- | --- |
| Simulation | `run`, `pause`, `reset`, `step [ms]`, `speed <0.25-4>`, `send <node>`, `crash <node>`, `restart <node>`, `status` |
| Topology | `nodes`, `edges`, `show <node>`, `add <kind> [name]`, `rm <node>`, `rename <node> <name>`, `connect <a> <b>`, `disconnect <a> <b>`, `tls <a> <b> on\|off` |
| Tuning | `set <node> <property> <value>`: `latency`, `capacity`, `instances`, `maxinstances`, `autoscale`, `queue`, `retries`, `timeout`, `ratelimit`, `cache`, `block`, `breaker`, `lb`, `traffic`, `interval`, `min`, `max`, `burst`, `limit`, `attack`, `rate` |
| Threats | `attack <ddos\|slowloris\|sqli\|brute> <target>`, `stopattack`, `mitm <a> <b>`, `partition <nodes...>`, `zone <nodes...>`, `congest [factor] [s]`, `chaos [s]`, `threats`, `calm` |
| Code and system | `edit <node>`, `sh <command>` / `!<command>`, `export <file.png\|jpg\|svg>`, `save`, `clear`, `help` |

Component names with spaces go in quotes. A name matches when it is unique, or you can use `#<id>` (see `nodes`).

</details>

### Code editor: real processes behind components

Select a component and open the **Code** tab. It is a real multi-line editor: line numbers, syntax colours for Python,
Node.js and Bash, auto-indent, <kbd>Tab</kbd> indentation, selections, undo, clipboard and <kbd>Ctrl</kbd>+<kbd>/</kbd>
to comment. Every language comes with a **starter template** (an HTTP worker that reads `DSSIM_NODE_ID` and
`DSSIM_NODE_PORT`).

* **Save** (<kbd>Ctrl</kbd>+<kbd>S</kbd>) writes the script to `~/Homeorhesis/scripts/`.
* **Save & Run** (<kbd>Ctrl</kbd>+<kbd>Enter</kbd>) starts it as the component's real process. Its stdout and stderr stream into
  the output panel beside the editor, and the component follows the process: if the process dies, the component shows
  as crashed.

### Export: share the architecture

The image button in the toolbar (or <kbd>Ctrl</kbd>+<kbd>E</kbd>) exports the diagram as **PNG**, **JPG** or **SVG**,
at 1× to 4× resolution, optionally with a transparent background. The exporter draws the diagram itself (it does
not screenshot the window), so output is identical on every machine and the SVG stays editable in Inkscape or Figma.

<div align="center">
<img src="docs/screenshots/export.png" alt="An exported architecture diagram" width="900">
</div>

### An interface that gets out of the way

Command palette (<kbd>Ctrl</kbd>+<kbd>K</kbd>) for every action, dark and light themes, collapsible sidebar,
inspector and bottom panel, minimap, snap-to-grid, grouping, align and distribute, undo / redo with 100 steps,
context menus, drag-and-drop from the sidebar, and animated, GPU-drawn widgets. On a trackpad, two-finger scrolling
pans the canvas and <kbd>Ctrl</kbd>+scroll zooms.

<a id="how-it-works"></a>

## How it works

<div align="center">
<img src="assets/flow.svg" alt="Animated data flow between you, the application, real processes, image export and project files" width="100%">
</div>

### The idea: a virtual clock and a behaviour layer

The simulation is **deterministic and hop-by-hop**. A small engine moves messages along edges on a virtual clock
(so 4× speed is just a bigger time step), and fires events when they arrive, fail or time out. On top of it, a
*behaviour layer* decides what a real system would do with each event: pick a healthy target, answer from cache,
retry with backoff, trip a circuit breaker, scale out, flag a breach. The UI never computes outcomes; it only draws
what the engine and behaviour layer report.

```mermaid
flowchart LR
  U([You]) -->|click, type, script| APP
  subgraph APP["Homeorhesis - native C++17"]
    direction TB
    UI["GPU UI<br/>GLFW + wgpu-native"]
    BEH["Behaviour layer<br/>routing, retries, breakers,<br/>autoscaling, threats"]
    ENG["Simulation engine<br/>virtual clock, hop-by-hop messages"]
    EXP["Exporter<br/>PNG / JPG / SVG"]
    UI <--> BEH
    BEH <--> ENG
    UI --> EXP
  end
  APP <-->|start, stop, stdout| PROC["Real processes<br/>python3 / node / bash"]
  APP <-->|JSON| FILES[("Projects and scenarios<br/>~/Homeorhesis")]
```

<details>
<summary><b>What happens to one request (sequence diagram)</b></summary>
<br>

```mermaid
sequenceDiagram
  autonumber
  participant C as Client
  participant F as WAF
  participant L as Load balancer
  participant S as Service
  participant D as Database
  C->>F: request (every N s / random / burst)
  alt malicious and blocked
    F--xC: dropped (counted as blocked)
  else passes
    F->>L: forward
    L->>S: pick a healthy target (round robin, least loaded...)
    alt capacity or queue exceeded
      S--xL: overload drop
      L->>L: retry after 200 ms, 400 ms... (if enabled)
    else accepted
      S->>D: query (after the queue delay)
      D-->>C: delivered, latency recorded
    end
  end
```

On arrival the engine checks, in order: packet loss, destination down, TLS tamper detection, firewall / CDN
filtering, rate limit, capacity and queue, the sender's timeout, and finally the breach roll for SQL injection and
brute force.

</details>

<details>
<summary><b>The circuit breaker (state diagram)</b></summary>
<br>

```mermaid
stateDiagram-v2
  [*] --> Closed
  Closed --> Open: 5 failures to the same target
  Open --> HalfOpen: after 5 s
  HalfOpen --> Closed: probe succeeds
  HalfOpen --> Open: probe fails
```

While a breaker is open the sender fails fast instead of piling more load onto a struggling backend.

</details>

<details>
<summary><b>The project file</b></summary>
<br>

A project is one JSON document (`"format": "homeorhesis.project"`) holding the nodes with every setting, the edges
(latency, loss, TLS), groups, the code-node bindings and the view settings. Recorded scenarios are separate files
(`"format": "homeorhesis.scenario"`). Older files open fine: a legacy `traffic_per_sec` becomes an Interval request mode.
Edit them by hand, diff them, commit them.

</details>

<a id="screenshots"></a>

## Screenshots

<table>
<tr>
<td width="50%"><img src="docs/screenshots/home.png" alt="The home page"><br><sub><b>Home.</b> Continue, open, or start from a template.</sub></td>
<td width="50%"><img src="docs/screenshots/threats.png" alt="The Threats tab during a DDoS and a man-in-the-middle"><br><sub><b>Threats.</b> A DDoS and an intercepted link, with Stop buttons.</sub></td>
</tr>
<tr>
<td width="50%"><img src="docs/screenshots/metrics.png" alt="Live metrics while an autoscaled service handles random traffic"><br><sub><b>Metrics.</b> Throughput, latency, failures and in-flight messages.</sub></td>
<td width="50%"><img src="docs/screenshots/requests.png" alt="Inspector with request modes, capacity and resilience settings"><br><sub><b>Inspector.</b> Request modes, capacity, routing, resilience.</sub></td>
</tr>
<tr>
<td width="50%"><img src="docs/screenshots/code.png" alt="The code editor with a Python worker and its output panel"><br><sub><b>Code.</b> Edit the script behind a component and run it.</sub></td>
<td width="50%"><img src="docs/screenshots/terminal.png" alt="The terminal tab"><br><sub><b>Terminal.</b> Drive and tune the simulation by command.</sub></td>
</tr>
<tr>
<td width="50%"><img src="docs/screenshots/main.png" alt="Secure edge template under a DDoS"><br><sub><b>Canvas.</b> The Secure edge template under a DDoS.</sub></td>
<td width="50%"><img src="docs/screenshots/light.png" alt="Light theme"><br><sub><b>Light theme.</b> <kbd>Ctrl</kbd>+<kbd>D</kbd> toggles it.</sub></td>
</tr>
<tr>
<td width="50%"><img src="docs/screenshots/templates.png" alt="Template picker"><br><sub><b>Templates.</b> Five ready-made architectures.</sub></td>
<td width="50%"><img src="docs/screenshots/palette.png" alt="Command palette"><br><sub><b>Command palette.</b> Every action, one keystroke away.</sub></td>
</tr>
</table>

<a id="quick-start"></a>

## Quick start

**Requirements**

| | Minimum | Notes |
| --- | --- | --- |
| **OS** | Linux with a Vulkan driver (Fedora is the tested path) | Ubuntu works too, see below. |
| **GPU** | Any Vulkan-capable or integrated GPU | Software Vulkan (lavapipe) works, just slower. |
| **Toolchain** | CMake 3.20+, a C++17 compiler, Ninja (or Make), git, curl, unzip | |
| **Disk** | About 300 MB with build files | |
| **Network** | Only for the one-time dependency download | |

### 1 · Fedora (one command)

```bash
scripts/fedora-setup.sh        # packages, wgpu-native, then builds
./build/homeorhesis
```

### 2 · Ubuntu / Debian

```bash
sudo apt-get install -y build-essential cmake ninja-build git curl unzip pkg-config \
  libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev libxext-dev \
  mesa-vulkan-drivers libvulkan1
scripts/fetch-deps.sh                      # downloads wgpu-native into ./.deps (checksum-verified)
cmake -S . -B build -G Ninja -DPROJECT_DEPS_DIR="$PWD/.deps" -DHOMEORHESIS_WAYLAND=OFF
cmake --build build
./build/homeorhesis
```

### 3 · By hand

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DPROJECT_DEPS_DIR=/path/to/Project_Dependency
cmake --build build
./build/homeorhesis [project-file-or-folder]
```

`PROJECT_DEPS_DIR` must contain `wgpu-linux-x86_64-release/` (the extracted
[wgpu-native release](https://github.com/gfx-rs/wgpu-native/releases)); the three stb headers
(`stb_truetype.h`, `stb_image.h`, `stb_image_write.h`) go in an `stb/` folder inside `PROJECT_DEPS_DIR`, for example a plain
checkout of [nothings/stb](https://github.com/nothings/stb). `scripts/fetch-deps.sh` downloads both for you. GLFW is fetched by CMake. wgpu-native **v25.0.2.2 and
newer** work: the GPU layer detects whether the headers use the old or the new `WGPUInstanceDescriptor` layout. The
default is **v29.0.0.0** (`WGPU_TAG=... scripts/fetch-deps.sh` picks another).

Wayland sessions work through GLFW's native backend if `wayland-scanner` is installed at build time; otherwise
(`-DHOMEORHESIS_WAYLAND=OFF`) the app runs through X11 / XWayland.

### 4 · First five minutes

1. On the home page choose **Secure edge**.
2. Press <kbd>Space</kbd> to run. Users send a request every half second.
3. Open the **Threats** tab and click **DDoS flood**. Watch the CDN and WAF absorb it.
4. Select the WAF and set *Block* to 0 % in the inspector. Now watch the origin suffer.
5. Press <kbd>Ctrl</kbd>+<kbd>E</kbd> and export the diagram.

<a id="using-it"></a>

## Using it

### Mouse and trackpad

| Gesture | Action |
| --- | --- |
| Scroll / two-finger swipe | Pan the canvas (any direction) |
| <kbd>Ctrl</kbd>+scroll, `+` / `-` buttons, <kbd>Ctrl</kbd>+<kbd>=</kbd> / <kbd>-</kbd> | Zoom |
| Drag on empty space | Select several components |
| Drag a component's edge dot | Connect it to another component |
| Drag a component from the sidebar | Add it where you drop it |
| Right-click | Context menu for the canvas, a component or a connection |

> **Pinch to zoom.** GLFW on Linux does not report pinch gestures. Many desktops translate a pinch into
> <kbd>Ctrl</kbd>+scroll, which zooms. If yours does not, use the buttons, or turn on **Settings → Mouse wheel zooms**
> for a plain mouse.

### Keyboard shortcuts

| Key | Action |
| --- | --- |
| <kbd>Ctrl</kbd>+<kbd>K</kbd> | Command palette |
| <kbd>Space</kbd> / <kbd>.</kbd> / <kbd>R</kbd> | Run or pause / step 100 ms / reset |
| <kbd>T</kbd> / <kbd>X</kbd> | Send a test request / crash or restart the selection |
| <kbd>1</kbd> to <kbd>5</kbd> | Speed 0.25× to 4× |
| <kbd>F2</kbd> or <kbd>Enter</kbd> | Rename the selected component |
| <kbd>V</kbd> / <kbd>H</kbd> / <kbd>F</kbd> | Select tool / pan tool / fit to view |
| <kbd>Ctrl</kbd>+<kbd>S</kbd> / <kbd>O</kbd> / <kbd>N</kbd> | Save / open / new from template |
| <kbd>Ctrl</kbd>+<kbd>E</kbd> | Export image |
| <kbd>Ctrl</kbd>+<kbd>\`</kbd> | Terminal |
| <kbd>Ctrl</kbd>+<kbd>B</kbd> / <kbd>I</kbd> / <kbd>J</kbd> | Sidebar / inspector / bottom panel |
| <kbd>Ctrl</kbd>+<kbd>Z</kbd> / <kbd>Shift</kbd>+<kbd>Z</kbd> | Undo / redo |
| <kbd>Ctrl</kbd>+<kbd>G</kbd> / <kbd>Shift</kbd>+<kbd>G</kbd> | Group / ungroup |
| <kbd>Ctrl</kbd>+<kbd>D</kbd> | Toggle light and dark |
| <kbd>F1</kbd> | Shortcut sheet |
| <kbd>Esc</kbd> | Close a dialog, leave a text field, clear the selection |

While a text field or the code editor has focus, plain keys go to it (so typing a name never triggers a shortcut).

<a id="configuration"></a>

## Configuration

### Environment variables *(all optional)*

| Variable | Effect |
| --- | --- |
| `HOMEORHESIS_HOME` | Folder for projects, scenarios, `scripts/` and `exports/` (default `~/Homeorhesis`) |
| `HOMEORHESIS_SCRIPT` | Debug: run a `;`-separated list of operations at start-up (`template:3;run;term:attack ddos CDN;export:/tmp/a.png`) |
| `HOMEORHESIS_EXIT_AFTER_FRAMES` | Debug / CI: close the window after N rendered frames |
| `VK_ICD_FILENAMES` | Choose a Vulkan driver, e.g. lavapipe for a headless run |

The command line takes one optional argument: a project file to open, or a folder to use as the projects folder.

### Your data

| What | Where |
| --- | --- |
| Projects and recorded scenarios | `~/Homeorhesis/*.json` |
| Scripts from the Code tab | `~/Homeorhesis/scripts/` |
| Image exports (default) | `~/Homeorhesis/exports/` |
| Settings (theme, panels, speed, wheel behaviour...) | `~/.config/homeorhesis/settings.json` |

Copying the `Homeorhesis` folder is a complete backup.

<details>
<summary><b>Fonts</b></summary>
<br>

Inter and JetBrains Mono ship in `src/assets/fonts` and are copied next to the binary by CMake. Japanese and Chinese
labels need a CJK font: drop `NotoSansJP-Regular` / `NotoSansSC-Regular` (`.otf` or `.ttf`) into
`$PROJECT_DEPS_DIR/fonts` and rebuild, otherwise a system CJK font is used if one is installed. Use **static** font
files; a variable font renders as its thinnest weight.

</details>

<a id="continuous-integration"></a>

## Continuous integration

[`.github/workflows/ci.yml`](.github/workflows/ci.yml) runs on every push, pull request and manual dispatch:

| Step | What it guarantees |
| --- | --- |
| Install packages | Exactly the packages listed in the Ubuntu quick start, nothing else |
| `bash -n scripts/*.sh` | The helper scripts at least parse |
| `scripts/fetch-deps.sh` | wgpu-native and the stb headers (pinned commit) are downloaded with retries and SHA-256 verified; the result is cached |
| Configure and build | Release build with Ninja; stb is pinned to a commit and GLFW to 3.4, so nothing moves under you |
| Binary sanity check | The executable exists and every shared library it needs resolves |
| Package and upload | `homeorhesis-linux-x86_64.tar.gz` (binary, fonts, examples, README) as a build artifact |
| Smoke test *(informational)* | Starts the real app on software Vulkan under Xvfb, runs a DDoS scenario and checks that PNG, JPG and SVG exports are non-empty. It can never turn a good build red, because some runners have no usable software GPU. |
| Release *(tags `v*` only)* | Publishes the tarball to a GitHub release |

Run the same checks locally:

```bash
scripts/fetch-deps.sh && cmake -S . -B build -G Ninja -DPROJECT_DEPS_DIR="$PWD/.deps" -DHOMEORHESIS_WAYLAND=OFF && cmake --build build
HOMEORHESIS_EXIT_AFTER_FRAMES=240 HOMEORHESIS_SCRIPT="template:3;run;term:attack ddos CDN;term:export /tmp/d.png" \
  xvfb-run -a ./build/homeorhesis
```

<details>
<summary><b>Code map</b></summary>
<br>

| Path | What |
| --- | --- |
| `src/main.cpp` | window, GPU and input plumbing |
| `src/sim/engine.h` | the virtual-clock, hop-by-hop engine; node kinds, per-node settings, event log |
| `src/app/behavior.cpp` | routing, retries, circuit breakers, request generators, attackers, threats |
| `src/app/canvas.cpp` | the diagram: nodes, edges, pulses, groups, minimap, input |
| `src/app/panes_*.cpp` | toolbar and status bar, sidebar and inspector, bottom dock (timeline, metrics) |
| `src/app/dock_tabs.cpp` | Threats, Terminal and Code tabs, including the text editor |
| `src/app/home.cpp` | the start page |
| `src/app/export.cpp` | PNG / JPG / SVG exporter (vector scene, software rasteriser) |
| `src/app/project_io.cpp` | project and scenario files, settings, templates |
| `src/app/overlays.cpp` | command palette, settings, projects, help, export dialogs |
| `src/ui/` | the immediate-mode widget kit, SDF renderer, text layout, theme |
| `src/gpu/`, `src/window/` | wgpu-native and GLFW wrappers (v25 to v29) |
| `src/process/supervisor.*` | starts and watches the real processes behind components |
| `tools/gen_readme_assets.py` | regenerates the animated SVGs in `assets/` |
| `scripts/` | `fedora-setup.sh`, `fetch-deps.sh` |

</details>

<details>
<summary><b>Troubleshooting</b></summary>
<br>

| Symptom | Likely cause | Remedy |
| --- | --- | --- |
| `wgpu.h not found` at configure time | `PROJECT_DEPS_DIR` has no `wgpu-linux-x86_64-release/` | Run `scripts/fetch-deps.sh` and pass its output as `-DPROJECT_DEPS_DIR` |
| `no member named 'features'` in `gpu_context.cpp` | An old checkout meeting wgpu-native v26 or later | Update the project; the GPU layer now handles v25 through v29 |
| Window opens but is black, or "no adapter" | No Vulkan driver | Install `mesa-vulkan-drivers` (software Vulkan is enough) |
| Wayland build fails | Missing `wayland-scanner` or protocols | Configure with `-DHOMEORHESIS_WAYLAND=OFF` |
| Japanese / Chinese labels show as `?` | No CJK font | See *Fonts* above |
| Pinch does not zoom | GLFW exposes no pinch event on Linux | <kbd>Ctrl</kbd>+scroll, the zoom buttons, or *Mouse wheel zooms* |
| A script won't start from the Code tab | Interpreter not installed | Install `python3`, `node` or `bash`; the error shows in the output panel |

</details>

## Roadmap

**Done**

- [x] Eleven component types with per-component capacity, queues, instances and autoscaling
- [x] One-time, interval, random and burst request generation
- [x] Nine threat scenarios, TLS, firewalls, CDNs, circuit breakers, retries, rate limits
- [x] Home page, projects, templates, recorded scenarios
- [x] Terminal, code editor and real processes behind components
- [x] PNG, JPG and SVG export
- [x] Linux CI with a verified dependency download

**Not included yet**

- [ ] Native pinch-to-zoom (waiting on GLFW)
- [ ] Per-scenario security metrics (blocked, breached, intercepted) in the Metrics tab
- [ ] Multi-region latency maps and geo routing
- [ ] Consensus and replication models (Raft, quorum reads and writes)
- [ ] A tested Windows and macOS build

<a id="faq"></a>

## FAQ

<details>
<summary><b>Does it need internet?</b></summary>
<br>
Only to download the build dependencies once. At run time Homeorhesis opens no connections of its own.
</details>

<details>
<summary><b>Is the simulation a real network?</b></summary>
<br>
No. It is a model: messages are moved by a virtual clock and the outcomes come from the rules above. Components backed
by a real process (the Code tab) follow that process's lifecycle, but requests between components are still simulated.
</details>

<details>
<summary><b>Why can't I rename my component by typing a space?</b></summary>
<br>
You can. Earlier versions let plain keys leak through to shortcuts while a text field was focused; that is fixed.
</details>

<details>
<summary><b>How do I make a client send continuously?</b></summary>
<br>
Select the client and, under <b>Requests</b> in the inspector, choose Interval, Random or Burst, then press Run.
From the terminal: <code>set client traffic interval</code>.
</details>

<details>
<summary><b>How do I add my own template?</b></summary>
<br>
Build it, save it from the Projects dialog, and it appears on the home page. Built-in templates live in
<code>LoadTemplate</code> in <code>src/app/project_io.cpp</code>.
</details>

## Built with

Homeorhesis stands on excellent open-source work. Each component below is used under **its own license**, which remains
with its authors; nothing in this README relicenses them.

[GLFW](https://www.glfw.org) · [wgpu-native](https://github.com/gfx-rs/wgpu-native) ·
[stb](https://github.com/nothings/stb) (truetype, image, image_write) · [Inter](https://github.com/rsms/inter) ·
[JetBrains Mono](https://www.jetbrains.com/lp/mono/) · [Noto CJK](https://github.com/notofonts/noto-cjk).

<br>

<div align="center">

<img src="assets/divider.svg" alt="" width="80%">

<br>

## © Copyright

**Copyright © 2026 Somil Jain. All rights reserved.**

This software, its source code, documentation, graphics and all other materials in this repository are the
exclusive property of the copyright holder. **No license is granted.** You may not copy, modify, merge,
publish, distribute, sublicense, sell or create derivative works from any part of it without prior written
permission from the copyright holder.

Third-party components named above remain the property of their respective owners and are used under their
own licenses.

<br>

<sub>Made with care, for people who want to understand how systems fail.</sub>

</div>
