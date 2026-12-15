<div align="center">

<img src="ETS2_Car_Enhance_Cover_16x9_Fel1neee.jpg" alt="ETS2 Car Enhance v3.3.0 Cover" width="100%"/>

# 🏎️ ETS2 Car Enhance `v3.3.0`

**Native C++17 / DirectX 11 plugin transforming Euro Truck Simulator 2 passenger-car mods into a raw sim-grade driving simulator with Pure 500 Hz DirectInput8 FFB.**  
**Нативный C++17 / DirectX 11 плагин, превращающий физику легковых модов в Euro Truck Simulator 2 в честный автосимулятор с чистым 500 Hz DirectInput8 FFB.**

[![Release](https://img.shields.io/github/v/release/Fel1neee/ets2-car-enhance?style=for-the-badge&color=00b4d8&label=Release)](https://github.com/Fel1neee/ets2-car-enhance/releases/latest)
[![Stars](https://img.shields.io/github/stars/Fel1neee/ets2-car-enhance?style=for-the-badge&color=f5b301&label=Star%20%E2%AD%90)](https://github.com/Fel1neee/ets2-car-enhance/stargazers)
[![Platform](https://img.shields.io/badge/ETS2-Win64_%7C_DX11-1f6feb?style=for-the-badge)](https://github.com/Fel1neee/ets2-car-enhance)
[![FFB](https://img.shields.io/badge/DirectInput8-500_Hz_Pure_FFB-f77f00?style=for-the-badge)](#-4-steering-ffb-mixer-en)
[![Showcase](https://img.shields.io/badge/YouTube-Demo_Video-ff0000?style=for-the-badge&logo=youtube)](https://youtu.be/fdftGOgZvSk)

**Language / Язык:** [🇬🇧 Full English Guide](#-english-documentation) • [🇷🇺 Полный гайд на русском](#-русская-документация)

</div>

---

> [!IMPORTANT]
> **⭐ Star the Repo & Send Feedback (500+ Installs → ATS Port!):**  
> - **EN:** Over **500+ installs**, yet almost nobody has left clear, detailed driving feedback! If you like the plugin, please **drop a ⭐ Star** at the top-right and share honest feedback (what car mods you run, wheel base, bugs, or feel) on **Discord: `fel1neee`** (or GitHub Issues). Real user feedback directly drives fixes and the upcoming **American Truck Simulator (ATS) port**!  
> - **RU:** Плагин поставили уже **500+ раз**, а внятного фидбека от вас почти ноль — пара человек отписались и тишина. Если мод зашёл — **влепи ⭐ Star репозиторию** сверху справа и напиши нормальный отзыв в **Discord: `fel1neee`** (на каких тачках/рулях катаешь, что круто, где косяки). Ваш фидбек напрямую нужен для развития физики и **портирования плагина на American Truck Simulator (ATS)**!

> [!NOTE]
> **Test Rig & Target Hardware / Тестовый стенд и управление:**  
> - **EN:** Developed and calibrated live on a **Simagic Alpha U (23 Nm Direct Drive)** wheel base + **Alien Zadrotti** pedals. Built strictly for **FFB steering wheels + pedals** — zero arcade controller/keyboard steering assists. Trucks (`>4` wheels / diesel RPM / truck brands) automatically enter full bypass, and memory physics hooks stay disabled in **TruckersMP**.  
> - **RU:** Вся физика и FFB откалиброваны на боевом риге **Simagic Alpha U (23 Нм Direct Drive)** и педалях **Alien Zadrotti**. Плагин сделан **строго под руль с FFB и педали** — без аркадных помощников для геймпадов/клавы. На грузовиках включается полный авто-байпас, а в **TruckersMP** хуки физики безопасно пропускаются.

---

## 🧩 Architecture / Как это работает

```mermaid
flowchart LR
    SCS["ETS2 SDK Telemetry<br/>(speed, G, RPM, wipers, substances)"] --> Engine
    Hooks["MinHook Memory Hooks<br/>hkTruckStep (+0x5c8 / +0x1490 / +0x520)<br/>hkVehicleStep (actor forces & 0x5F0)"] --> Engine
    subgraph Engine["Car Enhance v3.3.0 Real-Time Solver"]
        Phys["Aero & Slipstream • Tire & Brake Thermals<br/>Per-Wheel Brakes & ABS • Kamm Circle<br/>Open/LSD/Welded Diff • TC/ESP • Coilovers"]
        FFB["Pure DirectInput8 500 Hz Mixer<br/>SAT + Understeer Drop + Countersteer<br/>FL/FR Kerbs + Surface Pull + HW Damper"]
        UI["DX11 Overlay + Speed Motion Blur<br/>Hydrogen Menu • Mini-HUD • Wiki Spec Lookup"]
    end
    Phys --> Hooks
    FFB --> Wheel["FFB Steering Wheel (DirectInput8)"]
```

---

<a id="-english-documentation"></a>
## 🇬🇧 English Documentation

> [!WARNING]
> **Recommended Car Mods (`DN Modding`) — Honest Note on Badly Configured Mods:**  
> Real sim-grade FFB reflects what the underlying mod's chassis, suspension, and tire `.sii` files feed into the physics engine. **Unfortunately, we cannot magically resurrect poorly tuned third-party mods** with broken geometry, extreme caster, sky-high CoG, or absurd tire grip — on badly configured mods high-speed wheel oscillation comes directly from the mod's chassis instability.  
> For **clean, responsive, zero-oscillation FFB**, use well-built cars by **DN Modding** *(all tested OK in this generation of mods — `Lamborghini Huracan LP 580-2 2017 V2.9` up to `250 km/h` and `Mercedes-Benz W167 GLE-Class V2.4` up to `216 km/h` verified `0%` straight-line oscillation live at `400 Hz`)*:
> - **Lamborghini Huracan LP 580-2 2017 V2.9 1.62** *(DN Modding, Nimit, Slav Jerry, Mert İrşi)* — **Benchmark FFB feel, 0% oscillation**
> - **Mercedes-Benz W167 GLE-Class V2.4 1.62** *(DN Modding, Nimit)* — **AWD SUV verified stable, 0% oscillation**
> - **Audi RS6 Avant C8 2020 V2.2 1.62** *(DN Modding, Nimit, Slav Jerry, Leafeongold)*
> - **BMW M5 G90 2025 V1.6 1.62** *(DN Modding, Nimit, Slav Jerry)*
> - **BMW M8 F92 V2.0 1.62** *(DN Modding, Nimit, Slav Jerry)*
> - **Chevrolet Corvette C8 V1.5 1.62** *(DN Modding, Nimit, Slav Jerry)*
> - **Dodge Challenger SRT Hellcat Widebody 2018 V3.0 1.62** *(DN Modding, Nimit, NiamhFox, Slav Jerry, Deidra)*
> - **Lamborghini Countach LPI 800-4 2022 V2.3 1.62** *(DN Modding, Nimit, Slav Jerry)*
> - **Lexus LS 500 F-Sport 2018 V2.3 1.62** *(DN Modding, Nimit)*

### ✨ What's New in `v3.3.0`

- **🎡 True High-Res ~400–500 Hz DI8 Worker + Zero-Lag FFB Overhaul:**
  - **Independent High-Resolution FFB Thread (`ffb_worker_thread`):** Uses `CREATE_WAITABLE_TIMER_HIGH_RESOLUTION` (`1.5 ms` timer + `1.65 ms` QPC gate) so DirectInput8 motor updates hold a steady `~400–500 Hz` cadence regardless of game render FPS or UI load.
  - **2nd-Order `28 Hz` α-β Steering Velocity Observer:** Replaces noisy single-sample differentiation and multi-packet DI8 batch spikes with smooth, low-latency wheel velocity estimation for crisp gyro damping.
  - **Zero-Lag Rack SAT + `0.22 m` Tire Relaxation Length:** Instantaneous centripetal corner load (`vLong * wy / g`), direct DI wheel velocity phase lead (`ffbDeltaTrack`), and `0.22 m` tire carcass relaxation eliminate steering mushiness on straightaways and give sharp, immediate front-end bite with natural speed-progressive rack tension (`30 → 200+ km/h`).
  - **Clean Hardware Damper & Linear Gyro:** Uses native DirectInput Hardware Damper (`hwDamperActive`) without stacking redundant synthetic damper spikes, paired with bounded linear gyro (`±0.18`).
  - **Telemetry-Synced `15.9 Hz` 2nd-Order Curb & Bump High-Pass Filter:** Separates sharp kerbs, expansion joints, and landing shocks from slow body roll without ringing.
- **📊 Dual-HUD Motorsport Overlay v2 (`HUD 1` + `HUD 2`) & Embedded PNG Assets:**
  - **HUD 1 (Cluster):** Redesigned compact motorsport cluster featuring **`Analog`**, **`Digital`**, and **`Bosch Exact RPM`** radial LED ring tachometers, 3 digit styles (`Modern`, vector **`7-Seg`**, `Bosch`), `ABS/TC` lamps, and tall vertical **`Clutch / Brake / Throttle`** bars.
  - **HUD 2 (Chassis, Tires, Advisor & FFB):** Embedded PNG top-down chassis with per-corner live **`FL / FR / RL / RR`** tire & brake disc temperatures, driven-axle arrows, steering bar + `CLIP!`, optional digital **Route Advisor & G-Meter**, **Fuel**, **`FFB FORCE`**, and live plugin status (`PLUGIN ON` / `BYPASS` / `TMP SAFE` / `WARN: NO FFB`).
- **🛡️ Sub-Object Wheel Speed Verification & Safe Memory Guards:** Runtime pointer-range validation (`VirtualQuery`) around game struct hooks plus continuous verification of `sub+0x150 -> +0x168` 4-wheel angular velocities for differential & ABS accuracy.

<details>
<summary><b>📜 Previous Highlights from v3.2.0</b></summary>

- **🛑 Clean Native Brake Cutoff (`+0x5c8` instead of `+0x730`):** Scales only `wheel_max_brake_torque` during ETS2's step while keeping pedal visibility intact for gearbox/clutch disengagement (`~0.96 G` braking cleanly to `0 km/h`, ABS active down to `2.5 km/h`).
- **⚙️ `Open Diff` Default Everywhere & Smart `Auto` Drivetrain Correction:** Honest `Open` differential default across all presets and automatic ETS2 axle layout correction (`vdata + 0x520`) via Car DB / Wikipedia.
- **🚛 Trailer Braking Safety (`has_trailer`) & Tire/Aero Rebalance:** Native brake fallback with attached trailers, `Slick 1.24 / Semi-Slick 1.04 / Street 0.84` compounds, Supercar downforce `0.28 G`.

</details>

---

### 📖 Complete Encyclopedia of Every Menu, Setting & State (EN)

Toggle the overlay anytime with **`Insert`**, **`Alt + F6`**, or your bound **Wheel Button** (`1–128`). Settings auto-save cleanly to `ets2_car_enhance.ini` on close.

#### Quick Menu Map
| Section | Covers |
|---|---|
| [Header & Car Strip](#-header--active-car-strip-en) | Navigation, `EN/RU` language toggle, auto-detected class/drivetrain, per-car `.ini` profile saving |
| [Mini-HUD Overlay](#-mini-hud-telemetry-overlay-en) | Steering bar, `CLIP!`, `ABS/TC`, `C/B/T/H` pedals, 4-corner tire/brake thermals, chassis map, `G-Meter`, `Shift-Light` |
| [1. Tires](#-1-tires--road-conditions-en) | 4 compounds, thermal windows, width/staggered rear, wheel radius, 4 weather states, 5 SDK road surfaces |
| [2. Aerodynamics](#-2-body-aerodynamics--slipstream-en) | Live wind-tunnel viewport, 4 body silhouettes, `Cd`, aero `F/R` balance, traffic slipstream draft |
| [3. Brakes](#-3-brakes--thermal-fade-en) | 4 rotor tiers (`Cast Iron` to `Carbon-Ceramic`), cold bite, thermal fade, bias `F/R`, pedal force |
| [4. Steering FFB Mixer](#-4-steering-ffb-mixer-en) | 500 Hz DI8 status, `CLIP!` bar, invert, stock reset, and all 10 FFB mixer sliders |
| [5. Suspension](#-5-suspension-weight--coilovers-en) | 3 presets (`Comfort / Sport / Track`), curb & bump stabilization, 5 suspension sliders, static F/R weight |
| [6. System & Diff](#-6-system-differential--drivetrain-en) | `ABS OFF/1–10`, `TC/ESP OFF/1–10`, `Open / 1.5–2 Way LSD / Welded`, `FWD/RWD/AWD`, `Shift-Lock / Rev-Match`, Over-Rev Guard, `Launch Control`, `Drift & Hydro Handbrake` |
| [7. Settings](#-7-settings-overlays--diagnostics-en) | Themes, Mini-HUD modes/scale, Motion Blur, wheel button binder, network access, module kill-switches & counters |
| [8. Car Spec Lookup & Updates](#-8-car-spec-lookup--updates-en) | GitHub updater, 63+ car DB + Wikipedia parser, manual overrides & profile export |
| [9. Activities](#-9-activities-en) | Reserved slot (`COMING SOON`) |

---

#### 🔝 Header & Active Car Strip (EN)

| Control | Function & Behavior |
|---|---|
| **`<` Back** | Returns from any sub-page back to the `3×3` Hydrogen Hub. |
| **Title `ETS2 CAR ENHANCE v3.3.0`** | Shows active plugin build. |
| **`EN` / `RU`** | Instantly switches the entire UI & tooltips between English and Russian without restarting ETS2. |
| **`×` Close** | Closes the menu, releases cursor capture, and auto-saves `ets2_car_enhance.ini`. |
| **Active Car Strip** | Displays current mod name, auto-detected class (`Civilian / Sport / Supercar / Truck`), active drivetrain (`FWD / RWD / AWD`), and profile state (`Profile: Default` vs `Profile: ON`). |
| **`Save Profile`** | Writes a dedicated per-car config to `plugins/profiles/<slug>.ini`. Loading that car later restores its exact tires, brakes, aero, suspension, diff, and specs *(while `Overall Gain` is preserved globally if switching between cars without profiles)*. |

---

#### 📊 Mini-HUD Telemetry Overlay (EN)

Rendered over the game world; drag it anywhere with your mouse while the main menu is open.

| HUD Zone | Indicator / State | Live Meaning |
|---|---|---|
| **Top Bar** | **Steering Strip & `CLIP!`** | Dot & fill track live steering angle left/right of center. When FFB output hits clipping, the bar & side indicators flash **red** (`CLIP!`). |
| **Left Column** | **`ABS OFF` / `ABS 1..10`** | **Gray** = off; **Green** = armed; **Yellow** = actively pulsing brake pressure to stop wheel lockup right now. |
| **Left Column** | **`TC OFF` / `TC 1..10` / `TC<N>!`** | **Gray** = off; **Green** = armed; **Orange** = ESP stabilizing yaw/slide; **Red `TC<N>!`** = traction control actively cutting engine throttle right now. |
| **Left Column** | **Active Diff** | Displays `Open`, `LSD`, or `Welded`. Turns red while parking brake / hydro-handbrake is pulled. |
| **Left Column** | **`OVR-RV` / `DRAFT`** | **`OVR-RV`** *(red)* = Sequential Downshift Protection blocked an over-rev downshift; **`DRAFT`** *(accent)* = inside a traffic car's slipstream wake. |
| **Left Column** | **Pedals `C / B / T / H`** | 4 vertical bars: `C` = Clutch (blue), `B` = Brake (red), `T` = Throttle (green), `H` = Handbrake (yellow). |
| **Center** | **`TIRES` / `BRAKES` + `WET/ICE`** | Average tire temp & peak brake rotor temp across 4 corners with progress bars up to fade limit. Shows `WET` (rain) or `ICE` (winter). |
| **Right Column** | **Chassis Top-Down & `G-Meter`** | Steerable front wheels; tire quads & inner brake arcs color-code per-corner temperatures (`FL/FR/RL/RR`). Driven-axle arrows turn gold under `>15%` throttle. Center dot shows live longitudinal/lateral `G`. |
| **Bottom Strip** *(Full HUD only)* | **`Gear` / `km/h` / `LIM` / `RPM`** | Current gear (`N`, `R1..`, `G1..`), speed, navigator speed limit `LIM` (turns red at `>5 km/h` over limit), and RPM shift-light (`>78%` yellow, `>90%` red). |

---

#### 🛞 1. Tires & Road Conditions (EN)

| Compound | Peak Grip | Kamm Circle | Optimal Temp | Real Handling & State Behavior |
|---|---|---|---|---|
| **Slick** | `1.24` *(max)* | `0.86` | `~78–105°C` | Smooth racing tread with red shoulder stripe. Maximum dry peak lateral & braking grip and fastest warm-up (`1.55x`), **but sharp/unforgiving past peak slip** (`>3.5°`). Cold tires (`<80°C`) lose up to `-16%` grip; overheating (`>105°C`) drops grip up to `-22%`. |
| **Semi-Slick** | `1.04` | `0.80` | `~68–100°C` | Dual longitudinal channels + diagonal R-compound sipes (gold stripe). Ideal track-day balance: quick warm-up (`1.20x`), cleaner progression over the limit, milder thermal penalties (`-8%` cold / `-12%` hot). |
| **Street** | `0.84` | `0.66` | `~50–95°C` | Four wet evacuation channels (blue stripe). Works right from `50°C`, cools faster, gives a wide, forgiving progressive slide—breaks traction earlier under high horsepower. |
| **Drift Tire** | `0.66` | `0.56` | `~45–90°C` | Directional V-chevron tread (violet stripe). Lower peak lateral grip paired with a **wide slip plateau** (drop starts later at `5.0°` and loses only `22%` out to `12°`), letting you hold sustained `15–45°` drift angles smoothly without snappy high-side catch. |

<details>
<summary><b>🔍 All Other Tire Controls, Weather States & 5 Road Surfaces (Click to Expand)</b></summary>

- **Live 4-Corner Thermal Card (`FL / FR / RL / RR`):** Each corner heats independently from speed, cornering load transfer, wheelspin, braking, and cools via rain/snow. Blue = cold -> Green = optimal -> Orange/Red = overheated.
- **Auto Tire Width** *(checkbox)*: Sets front width from car class (`205 mm` Civilian, `235 mm` Sport, `255 mm` Supercar).
- **Front Width (`195–325 mm`):** Scales front contact patch grip (`0.90x–1.12x`) and increases **hydroplaning risk above `95 km/h`** in rain on wide tires.
- **Staggered Rear (`+0..80 mm`):** Widens rear tires only (up to `385 mm` total, `0.90x–1.18x` multiplier) for stronger launch traction and high-speed rear stability.
- **Auto Wheel Radius / Wheel Radius (`0.260–0.460 m`):** Syncs with SDK wheel config or adjusts manually (`0.93x–1.07x` sharpness).
- **Road Condition (4 States):**
  - **Auto (Wipers):** `1.00x` dry grip; switches smoothly to Rain physics whenever wipers turn on.
  - **Dry:** `1.00x` baseline grip & cooling.
  - **Rain:** `0.84x` grip, `1.45x` cooling, plus **hydroplaning above `95 km/h`** (up to `-28%` extra grip loss depending on tire width).
  - **Winter:** `0.58x` snow/ice grip and `1.65x` cooling.
- **Per-Wheel SDK Surfaces (Always Active):** `Asphalt (1.00x)` • `Cobble (0.92x)` • `Gravel (0.72x)` • `Dirt (0.64x)` • `Grass (0.52x)`. Clipping a dirt/grass shoulder on one side pulls the nose asymmetrically toward the shoulder and tugs the steering wheel.

</details>

---

#### 💨 2. Body Aerodynamics & Slipstream (EN)

| Body Silhouette | Downforce Cap | Starts At | Auto `Cd` | Real Aero Traits & Trade-Offs |
|---|---|---|---|---|
| **Sedan** | `0.14 G` | `> 100 km/h` | `0.27` | Clean 3-box laminar flow & lowest drag for maximum straight-line `Vmax`; light high-speed downforce (`>220 km/h`). |
| **Hatch / Coupe** | `0.23 G` | `> 90 km/h` | `0.31` | Fastback roof + subtle ducktail. Balanced high-speed corner grip & predictable lift-off with moderate rear wake drag. |
| **Supercar** | `0.28 G` | `> 90 km/h` | `0.34` | Wedge front splitter & rear wing on pylons. Strongest `150+` corner stability and high-speed front/rear plant; wing trims top `Vmax`. |
| **Classic / SUV** | `0.08 G` | `> 110 km/h` | `0.40` | Tall frontal area & turbulent boxy wake. Minimal downforce and a noticeable aerodynamic drag wall past `150 km/h`. |

<details>
<summary><b>🔍 Additional Aero Controls & Live Wind-Tunnel Telemetry (Click to Expand)</b></summary>

- **Live Wind-Tunnel Viewport:** Renders body silhouette, dynamic streamlines, rear wake curls, `F% / R%` downforce arrows, `DRAFT` badge during slipstream, and pros/cons.
- **Auto Cd from Body / Wiki** *(checkbox)* + **Drag Coefficient `Cd` (`0.22–0.55`):** Quadratic air resistance $F \propto C_d \cdot v^2$; auto-filled if DB/Wikipedia found a real `Cd`.
- **Aero Balance (`Front %`, `25–65%`):** Shifts high-speed downforce forward (sharper turn-in at `180+`) or rearward (planted tail stability) and induces authentic aero pitch.
- **Traffic Slipstream:** Radar scans ahead up to `40 m` behind same-direction traffic, reducing aerodynamic drag (`DRAFT`) for overtaking.
- **Live Readout:** `Downforce (G) | Drag (G) | Slipstream (% drag reduction & distance in m)`.

</details>

---

#### 🛑 3. Brakes & Thermal Fade (EN)

| Rotor Class | Fade Threshold | Cooling Rate | Behavior & Trade-Offs |
|---|---|---|---|
| **Cast Iron** | `> 430°C` | `1.00x` | Instant cold bite around town, but fades sharply (`up to -70%`) after repeated hard stops from highway speeds. |
| **Sport Drilled** | `> 560°C` | `1.18x` | Cross-drilled sport rotors with red calipers; clean cold bite and `+18%` cooling for spirited street/canyon driving. |
| **Slotted Ceramic** | `> 700°C` | `1.16x` | Heavy-duty grooved ceramic discs built for mountain descents and repeated `250+ km/h` stops without pedal fade. |
| **Carbon-Ceramic** | `> 850°C` *(Cold `< 130°C`)* | `1.24x` | Endurance track rotors (`+24%` cooling, `850°C` ceiling), **but lose up to `25%` initial bite while cold (`<130°C`)** until warmed up with 1–2 brake applications. |

<details>
<summary><b>🔍 Brake Controls & Live Visuals (Click to Expand)</b></summary>

- **Rotor Preview & `FL / FR / RL / RR` Temps:** Visual rotor style matches your chosen class and glows dynamically with peak temperature.
- **Brake Bias (`Front %`, `50–75%`):** Lower (`50–56%`) rotates the rear on trail-braking (risk of rear lock without ABS); higher (`65–75%`) prioritizes rock-solid straight-line stability.
- **Pedal Force (`%`, `60–130%`):** Scales hydraulic brake pressure relative to pedal travel.

</details>

---

#### 🎡 4. Steering FFB Mixer (EN)

Pure **DirectInput8 500 Hz** mixer (native ETS2 FFB is muted on passenger cars). Shows driver status (`HW Damper/Friction` vs `Pure Force`) and a live **Output Force + `CLIP!` meter**.

| Control | Range *(Default)* | Exact Effect |
|---|---|---|
| **Enable Car FFB** | `ON / OFF` *(`ON`)* | Master switch for the plugin's 500 Hz DirectInput8 FFB engine. |
| **Invert FFB** | `ON / OFF` *(`OFF`)* | Reverses motor force polarity (`180°`) if your wheel base pulls into the turn instead of centering. |
| **Reset Defaults** | Button | Restores the clean `v3.2` factory FFB mix. |
| **Overall Gain** | `0–200%` *(`90%`)* | Master wheel output strength *(never overwritten automatically when switching cars without a saved profile!)*. |
| **Steering Weight (SAT)** | `20–180%` *(`100%`)* | Pneumatic + mechanical trail Self-Aligning Torque, `Fz` front load scaling, and speed-progressive rack tension (`30 → 300+ km/h`). |
| **Understeer Lightening** | `0–80%` *(`50%`)* | Collapses pneumatic trail when front tires wash out or lock up—so the wheel visibly **goes light** when you lose front grip. |
| **Oversteer Countersteer** | `0–180%` *(`90%`)* | Self-centering/countersteer torque when the rear steps out, pulling the rim into the drift angle naturally. |
| **Kerb & Bump Impacts** | `0–150%` *(`70%`)* | High-pass (`>11 Hz`) asymmetric FL/FR kerb, bridge-seam, and pothole hits (ignores smooth body-roll so turns stay vibration-free). |
| **Road Surface Effects** | `0–150%` *(`45%`)* | Cobble/gravel/dirt texture plus lateral tie-rod pull when clipping a low-grip shoulder with one front wheel. |
| **Tire Scrub & Brake Lockup** | `0–150%` *(`0%`)* | Supplemental slip/lockup vibration (`0%` default for pure unpolluted rack feel). |
| **Min Force (Gear Wheels)** | `0.0–25.0%` *(`0.0%`)* | Lifts micro-forces near center to eliminate gear deadzones on Logitech G29/G920 (`4–10%`); keep `0%` on Direct Drive. |
| **Steering Damper & Friction** | `0–60%` *(`10%`)* | Native hardware (or smooth software) `Damper + Friction` for parking tire scrub & DD high-speed stability. |
| **Engine & Column Resonance** | `0–100%` *(`0%`)* | RPM column resonance feedback (`0%` default). |

---

#### 🔩 5. Suspension, Weight & Coilovers (EN)

| Preset / Control | Values | Behavior |
|---|---|---|
| **Comfort** | `Roll 0.30` / `Pitch 0.30` / `Transfer 0.72` / `Bounce 0.16` | Plush bump absorption with noticeable body roll & brake dive. |
| **Sport** *(Default)* | `Roll 0.65` / `Pitch 0.55` / `Transfer 0.80` / `Bounce 0.20` | Balanced street/canyon composure and clear weight-transfer feedback. |
| **Track** | `Roll 0.98` / `Pitch 0.85` / `Transfer 0.86` / `Bounce 0.24` | Near-zero roll & dive for sharp turn-in (firm over road seams). |
| **Curb & Bump Stabilization** | `ON / OFF` *(`ON`)* | Prevents light car mods from launching on sharp ETS2 map seams and damps crest nose-lift above `95 km/h`. |
| **Anti-Roll Bars** | `0.00–1.50` | Sway bar roll stiffness during cornering. |
| **Anti-Pitch** | `0.00–1.50` | Resists forward brake dive and rear acceleration squat. |
| **Weight Transfer** | `0.00–1.50` | Controls how strongly longitudinal acceleration/braking shifts vertical grip between axles. |
| **Anti-Bounce** | `0.00–1.00` | Vertical heave damping across high-speed highway undulations. |
| **Chassis Bump Feedback** | `0.00–1.00` | Strength of seam/surface micro-impulses fed into the chassis. |
| **Auto Static Weight / Front %** | `Auto` or `40–62%` | Static F/R bias (`55%` Civilian, `52%` Sport, `44%` Supercar) shaping oversteer/understeer balance and axle heat. |

---

#### ⚙️ 6. System, Differential & Drivetrain (EN)

| System / Setting | States | Exact Physics & Logic |
|---|---|---|
| **`ABS`** | **`OFF`** | Raw unassisted braking: exceeding tire traction physically locks wheels (`kappa → 1.0`), slashing cornering grip (`-72%` front lateral) and steering feel. |
| **`ABS`** | **`1 (Soft) .. 10 (Track)`** | Per-wheel slip modulation active down to `2.5 km/h`: level `1` lets tires slip up to `18%` for late threshold feel, level `10` holds a crisp `10%` slip target for maximum steering authority under hard braking. |
| **`TC / ESP`** | **`OFF`** | Pure mechanical driving — zero yaw stabilization and zero throttle cut. |
| **`TC / ESP`** | **`1..3` (Sport / Loose)** | Allows playful slip angles (`~8–10°`) and softens yaw correction while countersteering on throttle (`csEspBlend`). |
| **`TC / ESP`** | **`4..7` (Road / Track)** | Balanced highway & canyon catch. |
| **`TC / ESP`** | **`8..10` (Strict / Wet)** | Tight throttle cut (`GasHook` down to `5%` floor on `>0.35 m/s` spin) + instant yaw suppression past `1.4°`. |
| **Differential: `Open`** *(Default `v3.2`)* | Free differential | Zero turn-in resistance, but under heavy cornering load the unloaded inside wheel spins out and loses corner-exit drive without snapping the tail sideways. |
| **Differential: `1.5–2 Way LSD`** | + **`LSD Lock 10–95%`** | `Coast lock` steadies the rear under braking/entry; under throttle it equalizes `L/R` wheel speeds (`0x5F0 Equalizer`) and drives the outside tire for crisp exit traction and controllable throttle rotation. |
| **Differential: `Welded`** | Soft `<15 km/h` (`15%`), Locked `>=15 km/h` (`94%`) | Off-throttle resists turn-in lightly (*scrub understeer*); on-throttle locks both driven wheels into synchronous wheelspin/drift *(on `AWD` only welds the rear axle + soft `35%` front)*. |
| **Steering Stabilizer** | `0.00–1.00` | High-speed yaw damping on straights (`200+ km/h`). |
| **Drivetrain** | `Auto` / `FWD` / `RWD` / `AWD` | **`Auto`** uses mod axles and in `v3.2` automatically converts ETS2 axles if Car DB / Wikipedia corrects a wrong `.sii` layout; manual buttons switch `FWD/RWD/AWD` live in engine memory (`vdata + 0x520`). |
| **Gearbox Mode** | `Normal` / `Shift-Lock` / `Rev-Match` | **`Normal`**: light natural engine drag only at high RPM drops. **`Shift-Lock`** *(Manual / H-Shifter only — safely blocked on Automatic/Arcade)*: locks/drags driven wheels briefly on aggressive clutch-bite downshifts (`>52% RPM`) to initiate drift. **`Rev-Match`**: auto `~155 ms` throttle blip during clutched downshifts. |
| **Downshift Protection (Sequential)** | `ON/OFF` + `Bind` / `Reset` | Self-learns gear ratios (`RPM / speed`) and auto-captures (or binds) your downshift paddle/key; blocks sequential downshifts if predicted RPM exceeds `96%` redline (with `OVR-RV` flash + wheel pulse). |
| **Launch Control** | `ON/OFF` + `2800–6200 RPM` | Holds customizable standing-start launch RPM before releasing cleanly on launch. |
| **Drift Mode & Hydro Handbrake** | `ON/OFF` + `Strength 0.30–1.30` | Converts Parking Brake above `12 km/h` into a progressive hydraulic drift handbrake on the rear axle and disables ESP slide clamping. |

---

#### 🛠️ 7. Settings, Overlays & Diagnostics (EN)

- **Language & 4 Themes:** `English / Русский` + `Hydrogen Dark`, `Carbon Slate`, `Cobalt Steel`, `Ember Dark`.
- **Dual-HUD Controls (`HUD 1` + `HUD 2`):** Independently toggle **HUD 1 (Cluster)** and **HUD 2 (Chassis, FFB & Status)**, switch **Digit Style** (`Modern` / `7-Seg` / `Bosch`), switch **Tachometer Mode** (`Analog` / `Digital` / `Bosch RPM`), toggle **Route Advisor & G-Meter**, `Reset Position` (drag while menu open), `HUD Scale (0.70x–1.80x)`.
- **Speed Motion Blur (`Alt+F9`):** Toggle DX11 peripheral radial blur + `Blur Start (30–180 km/h)`, `Strength (0.005–0.080)`, `Quality (4–16 samples)`.
- **Auto-apply Class Presets:** Auto-tunes newly loaded cars without a saved profile.
- **Bind Wheel Button:** Bind buttons `1–128` on any driving device (safe even with an H-shifter gear held in!).
- **Internet Access & Update Notifications:** Allow Wikipedia lookup / GitHub release check & startup toast.
- **Advanced Modules & Diagnostics:** Per-subsystem kill-switches (`FFB Override`, `Differential Sim`, `Launch & Rev-Match`, `Traffic Slipstream`, `Surface Grip`) + live telemetry counters (`Ticks`, `Wheel Sync 0x5F0`, `Traffic Radar`).

---

#### 🔍 8. Car Spec Lookup & Updates (EN)

- **GitHub Updater:** Shows installed vs latest release with **`Check Updates Now`** and **`Open GitHub Release`**.
- **Car Spec Search (`63+ Built-in DB + Wikipedia API`):** Auto-fills **Brand / Model / Generation** from ETS2 (with clean key-release handling while typing), **`Find (DB + Wiki)`** pulls body shape, drivetrain, `Cd`, and curb weight asynchronously, or open **`Search in Browser`**.
- **Manual Car Setup & Profile Save:** Override `Body Shape`, `Drive`, `Cd (0.22–0.55)`, `Front Weight (40–62%)`, `Front Tire Width (195–325 mm)`, `Rear + (0–80 mm)` and hit **`Save Car Profile`** (`profiles/<slug>.ini`).

---

#### 🎮 9. Activities (EN)

Reserved hub slot (`COMING SOON`) for upcoming built-in challenges & events.

---

### ⚙️ Recommended In-Game ETS2 Sliders (EN)

Set inside ETS2 Options so chassis & braking match `v3.3.0` calibration:
- **Braking Intensity:** `50%`
- **Truck Stability:** `75–100%` *(use `90–100%` on light/narrow mods to eliminate native ETS2 straight-line sway)*
- **Trailer Stability:** `50–75%`
- **Suspension Stiffness:** `75–100%` *(use `85–100%` for sportcars)*
- **Driveshaft Torque:** `30–50%`
- **Steering Sensitivity:** `100%` *(do not raise above `100%`)*
- **Important:** Disable conflicting third-party `physics.sii` physics mods!

---

### 🚀 Installation, Hotkeys & Building (EN)

1. Download **`ETS2_Car_Enhance_v3.3.0_by_Fel1neee.zip`** (or `ets2_car_enhance.dll` + `ets2_car_enhance.ini`) from the **[Latest GitHub Release](https://github.com/Fel1neee/ets2-car-enhance/releases/latest)** and extract into `<ETS2_DIR>\bin\win_x64\plugins\`.
2. *(Optional Reference Car)* Drop `Porsche_Cayman_GT4_Fel1neee.scs` from v3.0.0 release assets into `<Documents>\Euro Truck Simulator 2\mod\`. *(Early mega-test chassis — expect visual/mod quirks.)*
3. Launch ETS2 in **64-bit DirectX 11**. Recommended camera companion: **MotionCab**.
- **Hotkeys:** **`Insert` / `Alt+F6` / Wheel Button** (Menu & auto-save) • **`Alt+F9`** (Motion Blur) • **`Alt+F10`** (Reload INI & car profile)
- **Build from Source:** Requires **llvm-mingw** (`g++` Win64). Dependencies are bundled in `third_party/` — run `.\build.ps1`.

---

<a id="-русская-документация"></a>
## 🇷🇺 Русская документация

> [!WARNING]
> **Рекомендуемые моды от `DN Modding` — честно про качество модов:**  
> Реалистичная отдача руля напрямую опирается на то, что заложено в шасси, подвеске и шинах самого мода (`.sii`). **Извиняемся, но реанимировать откровенно кривые / плохо настроенные моды плагин не в силах** — если у тачки в файлах сломан кастер, задрана высота ЦТ, короткие отбойники или неадекватный зацеп осей, руль на скорости 200+ км/ч будет болтать из-за самой кривой геометрии мода, и никакой софт-фильтр это без потери ощущений не спасёт.  
> Для **чистого, плотного и стабильного фидбека без осцилляции** нужны качественные моды от **DN Modding** *(на них на текущем FFB `400 Hz` всё работает отлично; в частности, `Lamborghini Huracan LP 580-2 2017 V2.9` до `250 км/ч` и `Mercedes-Benz W167 GLE-Class V2.4` до `216 км/ч` прошли прямые замеры по логу с `0%` осцилляции)*:
> - **Lamborghini Huracan LP 580-2 2017 V2.9 1.62** *(DN Modding, Nimit, Slav Jerry, Mert İrşi)* — **эталонный FFB, 0% осцилляции**
> - **Mercedes-Benz W167 GLE-Class V2.4 1.62** *(DN Modding, Nimit)* — **полный привод (AWD), 0% осцилляции на прямой**
> - **Audi RS6 Avant C8 2020 V2.2 1.62** *(DN Modding, Nimit, Slav Jerry, Leafeongold)*
> - **BMW M5 G90 2025 V1.6 1.62** *(DN Modding, Nimit, Slav Jerry)*
> - **BMW M8 F92 V2.0 1.62** *(DN Modding, Nimit, Slav Jerry)*
> - **Chevrolet Corvette C8 V1.5 1.62** *(DN Modding, Nimit, Slav Jerry)*
> - **Dodge Challenger SRT Hellcat Widebody 2018 V3.0 1.62** *(DN Modding, Nimit, NiamhFox, Slav Jerry, Deidra)*
> - **Lamborghini Countach LPI 800-4 2022 V2.3 1.62** *(DN Modding, Nimit, Slav Jerry)*
> - **Lexus LS 500 F-Sport 2018 V2.3 1.62** *(DN Modding, Nimit)*

### ✨ Что нового в `v3.3.0`

- **🎡 Большой реворк FFB — честный ~400–500 Hz поток и нулевой фазовый лаг:**
  - **Независимый высокоточный поток DirectInput8 (`ffb_worker_thread`):** работает на `CREATE_WAITABLE_TIMER_HIGH_RESOLUTION` (`1.5 мс` таймер + `1.65 мс` QPC-гейт), удерживая стабильные `~400–500 Hz` на руле независимо от FPS самой игры и оверлея.
  - **Наблюдатель скорости руля 2-го порядка (`28 Hz α-β`):** заменил шумное дифференцирование по двум тикам и вычистил импульсные всплески батчей DI8 — гироскопическое демпфирование работает гладко и без ступенек.
  - **Мгновенный SAT на рейке + длина релаксации шины (`0.22 м`):** убран фазовый лаг фильтрации продольной/центробежной загрузки (`vLong * wy / g`), добавлено прямое фазовое упреждение по скорости DI-оси и честная релаксация корда шины `0.22 м`. Пропала «ватность» около нуля, руль чётко наливается тяжестью с набором скорости (`30 → 200+ км/ч`) и моментально передаёт загрузку передка.
  - **Аппаратный демпфер без наслоения и линейное гиро:** при активном нативном Hardware Damper на руле отключается дублирующий программный демпфер, а линейный гиро-момент ограничен в пределах `±0.18`.
  - **Синхронизированный с телеметрией 2-го порядка `15.9 Hz` HPF-фильтр кочек и поребриков:** чётко выделяет стыки, ямы, поребрики и приземление колёс без звона и без реакции на плавный крен кузова.
- **📊 Двойной Motorsport HUD v2 (`HUD 1` + `HUD 2`) и векторная графика:**
  - **HUD 1 (Приборная панель):** обновлённая приборка с 3 режимами тахометра (**`Аналог`**, **`Цифра`**, **`Bosch Exact RPM`** с радиальной LED-шкалой), 3 стилями цифр (`Modern`, векторный **`7-Seg`**, `Bosch`), лампами `ABS/TC` и вертикальными барами педалей **`Сцепление / Тормоз / Газ`**.
  - **HUD 2 (Шасси, шины, адвизор и статус FFB):** встроенная PNG-схема авто с живой температурой **каждого из 4 колёс и тормозных дисков (`FL / FR / RL / RR`)**, стрелками ведущих осей, полосой угла руля с `CLIP!`, опциональным цифровым **мини-адвизором + G-метром**, индикаторами **Топлива**, текущей силы **`FFB FORCE`** и статуса плагина (`PLUGIN ON` / `BYPASS` / `TMP SAFE` / `WARN: NO FFB`).
- **🛡️ Верификация скоростей колёс (`sub+0x150 -> +0x168`) и защита памяти (`VirtualQuery`):** постоянная сверка угловых скоростей 4 колёс и безопасная проверка диапазонов указателей вокруг хуков движка игры.

<details>
<summary><b>📜 Что было в предыдущей версии v3.2.0</b></summary>

- **🛑 Честный срез родных тормозов (`+0x5c8` вместо `+0x730`):** обнуление `wheel_max_brake_torque` с сохранением педали для АКПП/сцепления (`~0.96 G` до остановки, ABS от `2.5 км/ч`).
- **⚙️ Открытый дифф (`Open`) по умолчанию + умный `Auto`-привод:** честный открытый дифф на старте + автоматическое исправление ведущих осей (`vdata + 0x520`) по базе/Wiki.
- **🚛 Безопасность с прицепом (`has_trailer`) и ребаланс шин/аэродинамики.**

</details>

---

### 📖 Полная энциклопедия меню и состояний (RU)

Открыть / закрыть меню можно в любой момент клавишами **`Insert`**, **`Alt + F6`** или **кнопкой на руле**. При закрытии настройки автоматически сохраняются в `ets2_car_enhance.ini`.

#### 🧭 Содержание меню
| Раздел | За что отвечает |
|---|---|
| [Шапка и панель машины](#-шапка-и-панель-активного-авто) | Навигация, язык `RU/EN`, класс, привод и сохранение индивидуального профиля `.ini` |
| [Mini-HUD (Оверлей)](#-mini-hud-внутриигровой-оверлей-телеметрии) | Полоса руля, `CLIP!`, `ABS/TC`, педали `C/B/T/H`, нагрев 4 шин и дисков, `G-Meter`, `Shift-Light` |
| [1. Шины](#-1-шины-и-покрытие-дороги-tires) | 4 состава резины, рабочие температуры, ширина/разноширокость, радиус, 4 режима погоды и 5 покрытий |
| [2. Аэродинамика](#-2-аэродинамика-кузова-и-слипстрим-aerodynamics) | Живая аэротруба, 4 силуэта кузова, `Cd`, баланс прижима `F/R` и воздушный мешок за трафиком |
| [3. Тормоза](#-3-тормоза-и-перегрев-brakes) | 4 типа дисков (от чугуна до карбон-керамики), `Brake Fade`, холодный прихват, баланс `F/R` и усилие |
| [4. Отдача руля (FFB)](#-4-отдача-руля-steering-ffb-mixer) | 500 Hz DirectInput8 микшер: 10 слайдеров, инверсия, полоса клиппинга и аппаратный демпфер |
| [5. Подвеска и койловеры](#-5-подвеска-развесовка-и-койловеры-suspension) | 3 пресета, стабилизация стыков и гребней, крены, анти-клевок, перенос веса и развесовка осей |
| [6. Система, дифф и привод](#-6-система-дифференциал-и-привод-system--diff) | `ABS 1–10`, `TC/ESP 1–10`, `Open/LSD/Welded`, `FWD/RWD/AWD`, `Shift-Lock`, `Rev-Match`, защита от перекрута, `Launch`, гидроручник |
| [7. Настройки и диагностика](#-7-настройки-оверлей-и-диагностика-settings) | Язык, 4 темы, настройка `Mini-HUD`, `Motion Blur`, бинд руля, сеть и рубильники модулей |
| [8. База авто и обновы](#-8-база-авто-и-обновы-car-lookup--updates) | Проверка релизов GitHub, поиск по 63+ авто и Wikipedia API, ручная подгонка ТТХ и профиль авто |
| [9. Активности](#-9-активности-activities) | Зарезервированный слот под будущие режимы (`COMING SOON`) |

---

#### 🔝 Шапка и панель активного авто

| Элемент | Описание и поведение |
|---|---|
| **Кнопка `<` (Назад)** | Возвращает из любого подменю в главный хаб `3×3`. |
| **Заголовок `ETS2 CAR ENHANCE v3.3.0`** | Показывает активную сборку плагина. |
| **`RU` / `EN`** | Мгновенно переключает язык всего меню и описаний без перезапуска игры. |
| **Кнопка `×` (Закрыть)** | Закрывает оверлей, снимает блокировку курсора и принудительно сохраняет `ets2_car_enhance.ini`. |
| **Инфо-строка авто** | Показывает текущее имя мода, автоопределённый класс (`Гражданский` / `Спорт` / `Суперкар` / `Грузовик`), активный привод (`FWD` / `RWD` / `AWD`) и статус профиля (`Профиль: База` или `Профиль: ЕСТЬ`). |
| **`Сохранить профиль`** | Создаёт индивидуальный файл `plugins/profiles/<slug>.ini` только для этой машины — в дальнейшем при пересадке на неё загрузятся именно её шины, тормоза, дифф, подвеска и ТТХ *(при этом общий `Overall Gain` руля не затирается при смене обычных машин без профиля)*. |

---

#### 📊 Mini-HUD (Внутриигровой оверлей телеметрии)

Показывается поверх экрана во время езды; пока открыто главное меню, панель можно перетащить мышкой в любое место экрана.

| Зона HUD | Элемент / Состояние | Что показывает в реальном времени |
|---|---|---|
| **Верхняя полоса** | **Полоса угла руля и `CLIP!`** | Точка и заливка показывают текущий поворот руля влево/вправо от нуля. При перегрузе FFB-движка края и полоса **вспыхивают красным** (`CLIP!`). |
| **Левая колонка** | **`ABS OFF` / `ABS 1..10`** | **Серый** — отключена; **Зелёный** — готова к работе; **Жёлтый** — ABS прямо сейчас отпускает давление на блокирующихся колёсах. |
| **Левая колонка** | **`TC OFF` / `TC 1..10` / `TC<N>!`** | **Серый** — отключена; **Зелёный** — активна; **Оранжевый** — ESP гасит боковой занос; **Красный `TC<N>!`** — антибукс прямо сейчас жёстко режет тягу дросселя. |
| **Левая колонка** | **Активный дифф** | Пишет `Open`, `LSD` или `Welded`. Краснеет при активации ручника / гидроручника. |
| **Левая колонка** | **`OVR-RV` / `DRAFT`** | **`OVR-RV`** *(красный)* — защита КПП заблокировала опасное понижение передачи на секвенталке; **`DRAFT`** *(акцент)* — машина попала в воздушный мешок за попутным трафиком. |
| **Левая колонка** | **Педали `C / B / T / H`** | 4 вертикальные шкалы: `C` — сцепление (синий), `B` — тормоз (красный), `T` — газ (зелёный), `H` — ручник / гидроручник (жёлтый). |
| **Центр** | **`TIRES` и `BRAKES` + `WET/ICE`** | Средняя температура шин и максимальная температура из 4 дисков с прогресс-барами до перегрева. Справа загорается `WET` (дождь) или `ICE` (зима). |
| **Правая колонка** | **Схема шасси и `G-Meter`** | Поворачивающиеся передние колёса; цвет каждого угла и внутреннего тормозного диска соответствует нагреву. Стрелки у колёс показывают ведущую ось (`FWD/RWD/AWD`, золотые под газом `>15%`). В центре — живой шарик продольных/боковых перегрузок `G`. |
| **Нижняя строка** *(Полный HUD)* | **`Gear` / `km/h` / `LIM` / `RPM`** | Передача (`N`, `R1..`, `G1..`), текущая скорость, ограничение скорости навигатора `LIM` (краснеет при превышении `>5 км/ч`) и шифт-лайт (`>78%` жёлтый, `>90%` красный). |

---

#### 🛞 1. Шины и покрытие дороги (`Tires`)

| Состав | Держак (`Grip`) | Круг Камма (`Kamm`) | Оптимум температур | Подробное поведение и состояния |
|---|---|---|---|---|
| **Слик (`Slick`)** | `1.24` *(макс.)* | `0.86` | `~78–105°C` | Гладкий гоночный протектор с красной полосой. Выдаёт предельный боковой и тормозной зацеп на сухом прогретом асфальте, греется быстрее всех (`1.55x`), но **резкий и злой на грани срыва** — после `3.5°` увода держит узкую грань. На холодную теряет до `-16%` держака, при перегреве `>105°C` — до `-22%`. |
| **Полуслик (`Semi-Slick`)** | `1.04` | `0.80` | `~68–100°C` | Две продольные канавки и диагональные прорези (золотая маркировка). Лучший баланс для быстрых спорткаров и трек-дней: быстро прогревается (`1.20x`), предсказуемее слика при переходе за предел сцепления и мягче реагирует на недогрев/перегрев (`-8%` / `-12%`). |
| **Дорожная (`Street`)** | `0.84` | `0.66` | `~50–95°C` | Четыре водоотводные канавки (синяя полоса). Гражданская резина — выходит на рабочий держак уже с `50°C`, медленнее перегревается, срыв широкий и прощающий ошибки. На сильной мощи легко проворачивается в букс и рано уходит в скольжение. |
| **Дрифт шины (`Drift Tire`)** | `0.66` | `0.56` | `~45–90°C` | Направленная «ёлочка» (фиолетовая маркировка). Заниженное боковое сцепление, но **широкое плато увода** (срыв начинается позже, с `5.0°`, и падает всего на `22%` до `12°`). Позволяет долго и стабильно ехать в угле `15–45°` без внезапных «отстрелов» и резких зацепов. |

<details>
<summary><b>🔍 Все остальные настройки вкладки «Шины» и физика 5 покрытий дороги (нажми чтобы раскрыть)</b></summary>

- **Живая карточка `FL / FR / RL / RR`:** температура каждого колеса считается индивидуально от скорости, загрузки в повороте (внешние шины греются сильнее внутренних), пробуксовки, торможения и охлаждения дождём/снегом. Цвет: **синий** (холодная, слабый зацеп) → **зелёный** (рабочий оптимум) → **оранжевый/красный** (перегрев, резина «плывёт»).
- **Авто-ширина шин** *(чекбокс)*: для новых авто подставляет класс (`205 мм` Гражданский, `235 мм` Спорт, `255 мм` Суперкар).
- **Ширина переда (`195–325 мм`):** задаёт реальный коэффициент пятна контакта передней оси (`0.90x–1.12x`). Прямо влияет на цепкость входа в поворот и **усиливает аквапланирование на воде >95 км/ч** (чем шире шина, тем сильнее всплывает).
- **Зад шире переда (`+0..80 мм`):** конфиг разноширокой резины (`Staggered`, до `385 мм` сзади, коэффициент `0.90x–1.18x`). Даёт заднеприводным/среднемоторным машинам больше зацепа на разгоне и убирает лишний занос кормы под газом.
- **Авто-радиус колеса / Радиус (`0.260–0.460 м`):** синхронизируется с колёсами `.scs`-мода через SDK или корректируется вручную. Меньший радиус (ниже профиль) чуть обостряет отклик (`0.93x–1.07x`).
- **Погода / Покрытие (`Road Condition`):**
  - **Авто (Дворники):** в ясную погоду сцепление `1.00x`; как только включаются дворники ETS2 — плавно активируется режим дождя.
  - **Сухо (`Dry`):** базовый зацеп `1.00x`, нормальное охлаждение шин.
  - **Дождь (`Rain`):** множитель сцепления `0.84x`, ускоренное охлаждение (`1.45x`) и динамическое **аквапланирование выше `95 км/ч`** (дополнительная потеря до `-28%` зацепа в зависимости от ширины передних шин).
  - **Зима (`Winter`):** множитель сцепления `0.58x` (снег/лёд), усиленное выстуживание шин (`1.65x`) и дисков.
- **Типы дорожного покрытия под каждым колесом (читаются из ETS2 SDK):**
  `Асфальт (1.00x)` • `Брусчатка (0.92x)` • `Гравий (0.72x)` • `Грунт (0.64x)` • `Трава (0.52x)`. Если одной стороной зацепить обочину (грунт/траву), появляется **асимметричный момент**, разворачивающий нос на обочину и передающий реальный толчок в руль.

</details>

---

#### 💨 2. Аэродинамика кузова и слипстрим (`Aerodynamics`)

| Силуэт кузова | Потолок прижима | Старт прижима | Авто `Cd` | Аэродинамический характер и компромиссы |
|---|---|---|---|---|
| **Седан (`Sedan`)** | `0.14 G` | `> 100 км/ч` | `0.27` | Чистое ламинарное обтекание 3-объёмного кузова и минимальный `Cd`. Максималка на прямой раскрывается лучше всех, но после `220 км/ч` прижим лёгкий — на скоростных волнах машина остаётся «живой». |
| **Хэтч / Купе (`Hatch / Coupe`)** | `0.23 G` | `> 90 км/ч` | `0.31` | Фастбэк-крыша и небольшой дактейл. Даёт заметно лучший прижим на скорости и предсказуемый баланс входа без гигантской потери максималки (лёгкий срыв потока за кормой). |
| **Суперкар (`Supercar`)** | `0.28 G` | `> 90 км/ч` | `0.34` | Передний сплиттер, низкий капот и заднее антикрыло на стойках. Максимум прижимной силы на дуге `150+ км/ч` и железобетонная стабильность, но антикрыло создаёт лобовое сопротивление и немного подрезает предельную скорость. |
| **Классика / SUV (`Classic / SUV`)** | `0.08 G` | `> 110 км/ч` | `0.40` | Вертикальное стекло, высокий клиренс и «кирпичная» корма с турбулентным вихрем сзади. Почти нулевой прижим и отчётливая «стена воздуха» на скоростях выше `150 км/ч`. |

<details>
<summary><b>🔍 Все остальные элементы вкладки «Аэродинамика» (нажми чтобы раскрыть)</b></summary>

- **Интерактивная аэротруба:** рисует силуэт кузова, живые линии обтекания, вихревую зону за кормой (особенно у SUV/хэтча), стрелки прижимной силы `F% / R%`, надпись `DRAFT` при входе в слипстрим и сводку плюсов/минусов.
- **Авто Cd от кузова / Вики** *(чекбокс)*: автоматически берёт `Cd` от силуэта или найденного автомобиля в базе/Wikipedia.
- **Коэффициент сопротивления `Cd` (`0.22–0.55`):** задаёт квадратичный аэро-драг $F \propto C_d \cdot v^2$. Меньше — выше максималка и накат на скорости; больше — машина быстрее тормозит воздухом при отпускании газа на `200+`.
- **Баланс прижима (`Перёд %`, `25–65%`):** двигает вектор аэродинамического прижима вперёд (машина острее держит морду и лучше поворачивает на `180+`, но задняя ось становится чуть свободнее) или назад (стабильная задняя ось без срывов на сверхвысоких скоростях). При смещении баланса прижим пропорционально создаёт реалистичный аэродинамический тангаж на скорости.
- **Слипстрим (`Traffic Slipstream`):** радар ищет попутный трафик спереди (до `40 м`). В воздушном мешке падает лобовое сопротивление `Drag`, позволяя добрать скорость на обгоне.
- **Живая строка телеметрии:** `Прижим (G)` • `Сопротивление (G)` • `Слипстрим (% снижения драга и дистанция в метрах)`.

</details>

---

#### 🛑 3. Тормоза и перегрев (`Brakes`)

| Тип дисков | Порог `Brake Fade` | Охлаждение | Особенности и поведение |
|---|---|---|---|
| **Чугун (`Cast Iron`)** | `> 430°C` | `1.00x` | Гражданские сплошные диски. Хватают стабильно сразу «с холодной», но при 2–3 жёстких торможениях с `200+ км/ч` быстро раскаляются свыше `430°C`, после чего эффективность тормозов начинает резко плыть (падение усилия до `-70%`). |
| **Перфорация (`Sport Drilled`)** | `> 560°C` | `1.18x` | Спортивные перфорированные роторы с красным суппортом. Уверенный холодный прихват, держат температуру до `560°C` и на `18%` быстрее остывают на ходу — идеал для города/трассы и активной езды. |
| **Керамика (`Slotted Ceramic`)** | `> 700°C` | `1.16x` | Спортивная керамика с радиальными насечками. Почти не устаёт на горных серпантинах и затяжных спусках, выдерживает серию торможений со скоростей под `250+ км/ч`. |
| **Карбон-керамика (`Carbon-Ceramic`)** | `> 850°C` *(+ холод `< 130°C`)* | `1.24x` | Топовые гоночные роторы. Невероятный запас до `850°C` и максимальный отвод тепла (`1.24x`), но **пока диски холодные (`< 130°C`), прихват снижен до `-25%`** — требуют 1–2 разогревочных торможений, как в реале на суперкарах. |

<details>
<summary><b>🔍 Настройки тормозной системы и живая индикация (нажми чтобы раскрыть)</b></summary>

- **Живой превью-диск и температуры `FL / FR / RL / RR`:** ротор на картинке меняет дизайн под выбранный класс и раскаляется цветом (тёмно-серый → жёлтый → оранжевый → алый) в зависимости от пиковой температуры. Передняя ось при стандартном балансе греется пропорционально быстрее задней.
- **Тормозной баланс (`Перёд %`, `50–75%`):** определяет распределение давления между передними и задними суппортами. Ближе к `50–56%` — зад помогает вкрутить машину в поворот (но при выключенном ABS может сорвать корму); ближе к `65–75%` — максимально стабильное прямое торможение с загрузкой переда (перед быстрее перегревается и упирается в ABS).
- **Усилие педали (`%`, `60–130%`):** масштабирует общую мощность тормозных механизмов относительно хода педали. `80–95%` даёт длинный и тонко дозируемый ход без ABS; `110–130%` — резкий, моментальный «спорт-прихват» от малейшего касания.

</details>

---

#### 🎡 4. Отдача руля (`Steering FFB Mixer`)

Чистый **DirectInput8 500 Hz** движок (на легковых авто штатный FFB ETS2 полностью заглушен). Верхняя панель показывает статус драйвера (`HW Демпфер/Трение` или `Pure Force`) и живую шкалу **Сила на руле + индикатор `CLIP!`**.

| Параметр | Диапазон *(Сток)* | Что делает и как крутить под себя |
|---|---|---|
| **Включить отдачу руля** | `Вкл / Выкл` *(`Вкл`)* | Главный тумблер DI8 FFB плагина. Выключай, если играешь с геймпада/клавы или без FFB-базы. |
| **Инверсия FFB** | `Вкл / Выкл` *(`Выкл`)* | Разворачивает знак силы мотора на `180°` — включи, если руль при повороте вырывает дальше в поворот вместо возврата в центр. |
| **Сброс настроек** | Кнопка | Сбрасывает все 10 ползунков микшера в эталонный заводской пресет (`v3.2`). |
| **Общая сила (`Overall Gain`)** | `0–200%` *(`90%`)* | Мастер-множитель выходного усилия под мощность твоей базы (Logitech / Thrustmaster / Moza / Simagic и др.). **Не сбрасывается авто-пресетом при смене авто без сохранённого профиля.** |
| **Усилие и тяжесть руля (`SAT`)** | `20–180%` *(`100%`)* | Пневматический + механический след шины и загрузка передней рейки `Fz`. На торможении и росте скорости (`30 → 150 → 300 км/ч`) руль наливается плотным упругим усилием и стремится в центр. |
| **Ослабление при сносе передка** | `0–80%` *(`50%`)* | Коллапс пневматического следа при андерстире или блокировке передка: чем выше процент, тем отчетливее руль **«проваливается в пустоту»**, предупреждая о потере сцепления передних шин раньше глаз. |
| **Самовозврат при заносе** | `0–180%` *(`90%`)* | Физический момент выравнивания колёс при срыве кормы (`Oversteer SAT`) — руль сам охотно крутится в сторону заноса, помогая ловить машину при контррулении. |
| **Поребрики и удары** | `0–150%` *(`70%`)* | Высокочастотный (`>11 Hz`) асимметричный удар от стыков мостов, ям и наезда передним колесом на бордюр/поребрик (отфильтрован от обычных кренов — никакого паразитного зуда в поворотах). |
| **Покрытие и обочина** | `0–150%` *(`45%`)* | Текстура дороги (брусчатка, гравий, грунт) и тянущее усилие в сторону обочины при асимметричном зацепе `FL/FR`. |
| **Вибрация скольжения и блокировки** | `0–150%` *(`0%`)* | Добавленная вибрация скраба резины при сильном сносе/блокировке (в `v3.2` по умолчанию `0%` для чистоты ощущений рейки; можно поднять на слабых рулях). |
| **Мин. усилие (`Min Force`)** | `0.0–25.0%` *(`0.0%`)* | Поднимает самые слабые сигналы около нуля, чтобы убрать «мёртвую зону» у шестерёнчатых баз (G29/G920/G27 — оптимально `4–10%`). На Direct Drive и ременных базах оставляй `0%`. |
| **Демпфер руля и трение шин** | `0–60%` *(`10%`)* | Нативный аппаратный (или программный) `Damper + Friction` для вязкости руля на парковке и гашения паразитного маятника на мощных DD-рулях. |
| **Резонанс двигателя и рулевой** | `0–100%` *(`0%`)* | Фоновая передача вибрации оборотов двигателя на рулевую колонку (в `v3.2` по умолчанию `0%`). |

---

#### 🔩 5. Подвеска, развесовка и койловеры (`Suspension`)

| Пресет / Параметр | Значения | Что меняет в поведении машины |
|---|---|---|
| **Комфорт (`Comfort`)** | `Roll 0.30` / `Pitch 0.30` / `Transfer 0.72` / `Bounce 0.16` | Мягкая гражданская подвеска — хорошо глотает неровности, но машина ощутимо кренится в дугах и глубоко клюёт при торможении. |
| **Спорт (`Sport`)** | `Roll 0.65` / `Pitch 0.55` / `Transfer 0.80` / `Bounce 0.20` | Заводской баланс на каждый день: собранный кузов, информативный перенос веса и живое отрабатывание серпантинов. |
| **Трек (`Track`)** | `Roll 0.98` / `Pitch 0.85` / `Transfer 0.86` / `Bounce 0.24` | Кольцевая настройка — почти нулевой крен, мгновенный перенос веса и жёсткое удержание горизонта на высокой скорости (на стыках трясёт сильнее). |
| **Стабилизация на стыках и бордюрах** | `Вкл / Выкл` *(`Вкл`)* | Гасит паразитные «выпрыгивания» лёгких модов на острых стыках геометрии карты ETS2 и придерживает отрыв передка на гребнях трамплинов `>95 км/ч`. |
| **Стабилизаторы (`Anti-Roll Bars`)** | `0.00–1.50` | Жёсткость поперечных стабилизаторов — напрямую уменьшает боковой крен кузова в поворотах. |
| **Анти-клевок (`Anti-Pitch`)** | `0.00–1.50` | Сопротивление продольному кивку вперёд при торможении и приседанию кормы при резком старте. |
| **Перенос веса (`Weight Transfer`)** | `0.00–1.50` | Чувствительность перераспределения вертикальной нагрузки на шины при торможении/разгоне (влияет на догрузку переда на входе в поворот и срыв). |
| **Анти-подскок на волнах (`Anti-Bounce`)** | `0.00–1.00` | Вертикальное демпфирование раскачки кузова на длинных волнах шоссе. |
| **Отклик стыков в кузов** | `0.00–1.00` | Сила передачи микроимпульсов дорожных швов и неровностей в шасси. |
| **Авто-развесовка П/З / Перёд (%)** | `Авто` или `40–62%` | Статическая развесовка по осям (`55%` Гражданский, `52%` Спорт, `44%` Суперкар). Смещение к `40%` — поведение средне-/заднемоторного авто (острее вход, тяжелее корма), к `60%` — классический переднемоторный баланс. |

---

#### ⚙️ 6. Система, дифференциал и привод (`System & Diff`)

| Система / Настройка | Состояния | Точная логика работы |
|---|---|---|
| **`ABS`** | **`OFF`** | Полная механика без антиблокировки. При избыточном давлении на педаль колесо физически клинит (`kappa → 1.0`), теряя до `28%` продольного и до `72%` бокового сцепления — при заблокированном передке машина едет мимо поворота прямо, а руль проваливается. |
| **`ABS`** | **`1 (Soft) .. 10 (Track)`** | Модулирует тормозное усилие на грани сцепления каждого колеса (`2.5+ км/ч`): уровень `1` допускает проскальзывание до `18%`, уровень `10` держит жёсткие `10%` оптимального скольжения для максимальной рулёжки в торможении. |
| **`TC / ESP`** | **`OFF`** | Полностью чистая физика: без удушения угла заноса и без принудительного среза газа. |
| **`TC / ESP`** | **`1..3` (Sport / Loose)** | Допускает игровой угол заноса до `~8–10°`, а при открытии газа в контррулении смягчает вмешательство (`csEspBlend`) — можно ставить машину боком, страхуясь от разворота. |
| **`TC / ESP`** | **`4..7` (Road / Track)** | Универсальный дорожно-трековый баланс стабилизации. |
| **`TC / ESP`** | **`8..10` (Strict / Wet)** | Жёсткий контроль: срезка дросселя при буксе `>0.35 m/s` (до `5%` потолка) и мгновенное гашение заноса свыше `1.4°`. |
| **Дифф: Открытый (`Open`)** *(Дефолт `v3.2`)* | Свободный дифференциал | Машина легко заныривает в поворот без сопротивления, но под сильным газом в крутом повороте внутреннее разгруженное колесо буксует и теряет часть тяги на выходе **без заноса**. |
| **Дифф: Блокировка `LSD`** | **`1.5–2 Way LSD`** + **`Жёсткость 10–95%`** | На сбросе (`coast lock`) чуть стабилизирует корму на входе; под газом поджимает разницу вращения левого и правого колеса (`0x5F0 Equalizer`), вытягивая на выходе и давая ровный контролируемый докрут кормы. |
| **Дифф: Заварка (`Welded`)** | Мягко `<15 км/ч` (`15%`), Зажата `>=15 км/ч` (`94%`) | На входе без газа упирается против поворота (*scrub understeer*), а под газом синхронно срывает оба колеса ведущей оси в занос *(на `AWD` заваривается только зад + мягкий перед `35%`)*. |
| **Стабилизация руля** | `0.00–1.00` | Скоростной демпфер курсового рыскания для ровного хода на `200+ км/ч`. |
| **Привод (`Drivetrain`)** | `Авто` / `FWD` / `RWD` / `AWD` | **`Авто`** использует привод модели (а при расхождении с базой/Wikipedia в `v3.2` автоматически исправляет оси мода!). Кнопки **`FWD / RWD / AWD`** переключают ведущие оси прямо в памяти КПП ETS2. |
| **Режим КПП** | `Обычный` / `Shift-Lock` / `Rev-Match` | **`Обычный`**: лёгкий естественный эффект торможения мотором на высоких оборотах. **`Shift-Lock`** *(только Механика / H-Shifter; заблокирован на АКПП)*: подклинивает ведущую ось при сбросе передачи без газа (`>52% RPM`) для постановки в занос. **`Rev-Match`**: автоперегазовка (`~155 мс`) при выжатом сцеплении на понижении. |
| **Защита от перекрута (Секвенталка)** | `Вкл / Выкл` + `Назначить` / `Сброс` | Самообучается передаточным числам и блокирует сброс передачи, если расчётные обороты превысят `96%` отсечки (всплывает `OVR-RV` + импульс в руль). |
| **Launch Control** | `Вкл / Выкл` + `2800–6200 RPM` | Держит стартовые обороты лаунча на месте для ровного старта без провала в отсечку. |
| **Режим Дрифта и Гидроручник** | `Вкл / Выкл` + `Усилие 0.30–1.30` | Переводит кнопку ручника (`>12 км/ч`) в прогрессивный спортивный гидроручник на заднюю ось и снимает ограничитель угла у ESP/TC. |

---

#### 🛠️ 7. Настройки, оверлей и диагностика (`Settings`)

- **Язык и 4 цветовые темы:** `English / Русский` + `Hydrogen Dark`, `Carbon Slate`, `Cobalt Steel`, `Ember Dark`.
- **Двойной HUD (`HUD 1` + `HUD 2`):** отдельное включение **HUD 1 (Приборка)** и **HUD 2 (Шасси, ФФБ и статус)**, выбор **Стиля цифр** (`Modern` / `7-Seg` / `Bosch`), **Режима тахометра** (`Аналог` / `Цифра` / `Bosch RPM`), тумблер **Мини-адвизора и G-метра**, `Сброс позиции` (оба окна перетаскиваются мышкой при открытом меню), `Масштаб (0.70x–1.80x)`.
- **Размытие скорости (`Alt+F9`):** DX11 радиальный Motion Blur + `Старт размытия (30–180 км/ч)`, `Сила (0.005–0.080)`, `Качество (4–16 сэмплов)`.
- **Авто-пресеты при смене авто:** стартовая подгонка под класс (`Гражданский / Спорт / Суперкар`), если на машину нет личного профиля.
- **Назначить кнопку меню на руль:** кнопки `1–128` (безопасно биндится даже при включённой передаче H-Shifter); также работают `Insert` и `Alt+F6`.
- **Доступ в сеть и Уведомления:** доступ к Wikipedia / GitHub Releases + тост об обновах.
- **Дополнительные модули и диагностика:** рубильники (`FFB`, `Дифференциал`, `Launch и перегазовка`, `Слипстрим`, `Покрытия`) и счётчики (`Тики физики`, `Синхр. колёс 0x5F0`, `Радар трафика`).

---

#### 🔍 8. База авто и обновы (`Car Lookup & Updates`)

- **Апдейтер:** текущая версия vs последний релиз на GitHub, `Проверить обновы` и `Открыть релиз`.
- **Поиск авто (`Встроенная база 63+ моделей + Wikipedia API`):** поля **Марка / Модель / Поколение** заполняются из имени мода ETS2 (при вводе текста игра не теряет отпускание педалей), `Найти (База + Wiki)` тянет кузов, привод, `Cd` и массу, либо `Поиск в браузере`.
- **Ручная настройка и профиль:** ручная подстройка `Кузов`, `Привод`, `Cd (0.22–0.55)`, `Перёд % (40–62%)`, `Ширина переда (195–325 мм)`, `Зад + (0–80 мм)` и сохранение в **`profiles/<slug>.ini`**.

---

#### 🎮 9. Активности (`Activities`)

Зарезервированный слот меню **`COMING SOON`** под будущие встроенные заезды / челленджи.

---

### ⚙️ Эталонные ползунки внутри ETS2 (RU)

- **Интенсивность торможения:** `50%`
- **Устойчивость тягача:** `75–100%` *(для лёгких/узких модов лучше `90–100%`, чтобы исключить маятник на прямой)*
- **Устойчивость прицепа:** `50–75%`
- **Жёсткость подвески:** `75–100%` *(для спорткаров лучше `85–100%`)*
- **Момент кардана:** `30–50%`
- **Чувствительность руля:** `100%` *(не задирай выше `100%`)*
- **Важно:** отключи сторонние моды на физику (`physics.sii`), иначе они сломают калибровку.

---

### 🚀 Установка, клавиши и сборка (RU)

1. Скачай **`ETS2_Car_Enhance_v3.3.0_by_Fel1neee.zip`** (или отдельно `ets2_car_enhance.dll` и `ets2_car_enhance.ini`) из **[последнего релиза на GitHub](https://github.com/Fel1neee/ets2-car-enhance/releases/latest)** и скопируй в `<Папка_ETS2>\bin\win_x64\plugins\`.
2. *(По желанию, эталонный тестовый мод)* Положи `Porsche_Cayman_GT4_Fel1neee.scs` (лежит в релизе v3.0.0) в `<Документы>\Euro Truck Simulator 2\mod\`.
3. Запусти ETS2 в режиме **`64-bit` + `DirectX 11`**. Рекомендуемый мод на камеру: **MotionCab**.
- **Горячие клавиши:** **`Insert` / `Alt+F6` / Кнопка на руле** (Меню + автосохранение) • **`Alt+F9`** (Motion Blur) • **`Alt+F10`** (Перезагрузка INI и профиля авто)
- **Сборка из исходников:** нужен **llvm-mingw** (`g++` Win64); все библиотеки в `third_party/` — запуск `.\build.ps1`.

---

<div align="center">

### ⭐ Нравится плагин / Enjoying the plugin?
**Поставь ⭐ Star сверху справа и напиши фидбек в Discord: `fel1neee` — это помогает допиливать ETS2 и готовить порт на ATS!**  
**Hit ⭐ Star at the top right & send your driving feedback on Discord: `fel1neee` — your feedback directly fuels ETS2 updates & the ATS port!**

</div>
