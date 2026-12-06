# ETS2 Car Enhance v3.0.0 (by Fel1neee)

**Language / Язык:** [English](#-english) | [Русский](#-русский)

![ETS2 Car Enhance Cover](ETS2_Car_Enhance_Cover_16x9_Fel1neee.jpg)

**Demo & Showcase Video (YouTube):** https://youtu.be/fdftGOgZvSk

---

## 🇬🇧 English

Native C++17 / DirectX 11 plugin (`Win64`) for **Euro Truck Simulator 2** that replaces heavy-truck defaults with dedicated passenger car / supercar physics, **Pure DirectInput8 500 Hz Force Feedback**, 4-corner tire & brake thermal simulation, surface grip, differential & drivetrain control, traffic slipstream, automated vehicle spec lookup, and an in-game **EN / RU** telemetry HUD & tuning menu.

> **Important — Input Devices (FFB Wheel + Pedals):**  
> This plugin is engineered strictly for **Force Feedback steering wheels and pedals**. There are **no arcade gamepad/keyboard steering helpers or artificial stick stabilization** — if you drive on a controller or keyboard/mouse, expect full unfiltered physics realism.

> **Trucks & TruckersMP Safety:**  
> Trucks (`> 4` wheels, diesel RPM ceiling, or truck chassis brands) automatically enter full physics & FFB bypass. When **TruckersMP** is detected, internal memory physics hooks are skipped safely.

---

### Recommended Mod & Compatibility Guide

#### Reference Base Mod — Porsche Cayman GT4 (`Porsche_Cayman_GT4_Fel1neee.scs`)
All baseline handling, weight distribution, aerodynamics, and DirectInput8 FFB curves in v3.0.0 were calibrated first and foremost around **`Porsche_Cayman_GT4_Fel1neee.scs`** (attached directly in the **[v3.0.0 GitHub Release](https://github.com/Fel1neee/ets2-car-enhance/releases/tag/v3.0.0)** assets). You will get the **best, most responsive driving feel** on this car.

> **WARNING — Experimental / Mega-Test Build:**  
> **`Porsche_Cayman_GT4_Fel1neee.scs`** is an early **mega-test mod** and currently still contains **many bugs** (visual/chassis/mod quirks in active iteration). Use it as the reference physics testbed and keep this in mind while driving.

#### Other Car Mods & Physics Mods
- Any regular 4-wheel passenger car / supercar mod works with the plugin (class presets `Civilian / Sport / Supercar` + built-in 63-car registry & Wikipedia lookup automatically tune weight, `Cd`, drive layout, and tire width).
- **Disable conflicting `physics.sii` physics mods** (or custom truck physics overhauls), otherwise they stack on top of SCS vehicle parameters and ruin brake/suspension calibration.
- Tested companion mods in our setup include standalone passenger chassis/def mods (e.g. `Porsche Cayman GT4`, `BMW M3 G80 Touring`, `Aston Martin DB12`, `Lamborghini Huracan LP580`, `Porsche 991 Turbo S AWD`) without third-party `physics.sii` overrides.

---

### Key Features in v3.0.0

- **Pure DirectInput8 500 Hz FFB Mixer:**
  - True `500 Hz` QPC-paced loop, hardware native **Damper** & **Friction** condition effects (with smooth software fallback if unsupported), per-device rate limiting, and isolation from active pedals / FFB flight sticks (`DI8DEVTYPE_DRIVING` / verified wheel axis).
  - **Self-Aligning Torque (SAT)** with front slip/lockup **Understeer Lightening**, longitudinal **Fz rack loading**, **Oversteer Countersteer**, asymmetric **FL/FR kerb & bump impacts**, **road surface texture** from SCS wheel substances, **tire scrub / ABS / lockup vibration**, **engine & steering column resonance**, continuous **gyro precession**, **Min Force** boost for geared wheels (e.g. Logitech G29/G920), and soft-knee headroom above `86%`.
  - Clean **Alt+Tab / `DIERR_INPUTLOST` auto-recovery** with a `0.5 s` force fade-in.
- **Tires, Surfaces, Weather & 4-Corner Thermals:**
  - 4 compounds (`Slick`, `Semi-Slick`, `Street`, `Drift Tire`), auto or manual front width (`195–325 mm`), staggered rear offset (`+0..80 mm`), and SDK wheel radius sync.
  - Per-wheel grip & rolling resistance (`Asphalt`, `Cobble`, `Gravel`, `Dirt`, `Grass`) with left/right shoulder yaw pull + weather modes (`Auto` from wipers, `Dry`, `Rain`, `Winter`) including wide-tire hydroplaning above `95 km/h`.
  - Live 4-wheel tire temps (`FL / FR / RL / RR`) with compound-specific optimal thermal windows.
- **4 Brake Tiers, Brake Dive & Honest Fade:**
  - `Cast Iron`, `Sport Drilled`, `Slotted Ceramic`, `Carbon-Ceramic` (`<130°C` cold bite penalty, fade ceiling up to `850°C`) with independent **ABS** (`OFF`, `1–10`) and **TC / ESP** (`OFF`, `1–10`) + front lockup detection when ABS is disabled.
- **Drivetrain, Differential & Gearbox (`GasHook`):**
  - `Open`, `1.5–2 Way LSD` (`10–95%` lock), and `Welded` diff (with low-speed parking unlock below `15 km/h`), live **`Auto / FWD / RWD / AWD`** drive mode override, **Dynamic Wheel Sync** memory scanner, **Launch Control** (`2800–6200 RPM`), **Rev-Match** (manual/H-shifter), **Shift-Lock** (safely blocked on Automatic/Arcade), and **Drift Mode + Hydro Handbrake** (`0.30–1.30`).
- **Body Aerodynamics, Slipstream & Suspension:**
  - `Sedan`, `Hatch/Coupe`, `Supercar`, `Classic/SUV` silhouettes with interactive wind-tunnel preview, realistic downforce caps, `Cd` drag, and dynamic **Traffic Slipstream** behind same-direction AI traffic.
  - Coilover presets (`Comfort`, `Sport`, `Track`), Anti-Roll, Anti-Pitch, Weight Transfer, Anti-Bounce, Curb & Bump Stabilization, and static F/R weight bias.
- **Vehicle Spec Lookup (Built-in Registry + Wikipedia API) & Per-Car Profiles:**
  - Built-in local database (**63 cars**) + asynchronous `en.wikipedia.org` API spec parser (`Body Shape`, `Drivetrain`, `Cd`, `Curb Weight`) with manual override fields (`Brand / Model / Generation`).
  - Saves/loads per-car settings cleanly into `plugins/profiles/<car_slug>.ini` and includes background GitHub release checking.

---

### Menu Tutorial (`3×3` Hub & Mini-HUD)

Open or close the menu anytime with **`Insert`**, **`Alt+F6`**, or your bound **Wheel Button** (`1–128` supported). Settings save automatically when closing the menu.

#### Top Bar & Car Strip
- **Header:** Back button (`<`), `EN / RU` instant language switch, Close (`×`).
- **Active Car Bar:** Displays the detected vehicle name, class (`Civilian / Sport / Supercar / Truck`), active drivetrain, profile status (`Profile: Default` / `Profile: ON`), and quick **`Save Profile`** button (`plugins/profiles/<slug>.ini`).

#### 1. Tires (`Шины`)
- Choose between **Slick** (`78–105°C` opt), **Semi-Slick** (`68–100°C`), **Street** (`52–95°C`), or **Drift Tire** (`45–90°C`).
- Watch the live tire tread & 4-corner temperature card (`FL / FR / RL / RR`) change color from cold blue -> optimal green -> overheating orange/red.
- Adjust **Front Width (mm)** (or `Auto Tire Width`), **Staggered Rear (+mm)**, **Wheel Radius (m)**, and **Weather Condition** (`Auto`, `Dry`, `Rain`, `Winter`).

#### 2. Aerodynamics (`Аэродинамика`)
- Pick a body silhouette (`Sedan`, `Hatch / Coupe`, `Supercar`, `Classic / SUV`) to view the live airflow simulation, pros/cons, downforce ceiling, and drag behavior.
- Enable **Auto Cd from Body / Wiki** or dial custom **`Cd` (`0.22–0.55`)**, adjust **Aero Balance (Front %)**, and toggle **Traffic Slipstream**.

#### 3. Brakes (`Тормоза`)
- Select rotor class (`Cast Iron`, `Sport Drilled`, `Slotted Ceramic`, `Carbon-Ceramic`) with live glowing rotor preview & 4-corner rotor temperatures.
- Fine-tune **Brake Bias (% Front)**, **Pedal Force Sensitivity (%)**, and **Brake Dive**.

#### 4. Steering FFB (`Отдача руля`)
- Check live status (Native DI8 Hardware Damper/Friction vs Pure Force) and the **Output Force + CLIP! meter**.
- Tune **Overall Gain** (hardware strength — **never overwritten when switching cars without a profile**), **Steering Weight (SAT)**, **Understeer Lightening**, **Oversteer Countersteer**, **Kerb & Bump Impacts**, **Road Surface Effects**, **Tire Scrub & Lockup**, **Min Force**, **Steering Damper & Friction**, and **Engine & Column Resonance**.
- Toggle **Invert FFB** if your wheel base hardware polarity is reversed, or press **Reset Defaults** for the stock FFB mix.

#### 5. Suspension (`Подвеска`)
- Pick coilover preset (`Comfort / Sport / Track`), toggle **Curb & Bump Stabilization**, and tune **Anti-Roll**, **Anti-Pitch**, **Weight Transfer**, **Anti-Bounce**, **Chassis Bump Feedback**, and **Static Front Weight (%)**.

#### 6. System & Diff (`Система и Дифф`)
- Independent **ABS** (`OFF`, `1–10`) and **TC / ESP** (`OFF`, `1–10`) toggles and strictness sliders.
- Pick **Open Diff**, **1.5–2 Way LSD** (`LSD Lock %`), or **Welded Diff** + **Steering Stabilizer**.
- Switch **Drivetrain (`Auto / FWD / RWD / AWD`)**, **Gearbox Mode (`Normal / Shift-Lock / Rev-Match`)**, **Launch Control + Launch RPM**, and **Drift Mode + Hydro Handbrake Strength**.

#### 7. Settings (`Настройки`)
- Switch **Language (`EN / RU`)** and **4 UI Color Themes** (`Hydrogen Dark`, `Carbon Slate`, `Cobalt Steel`, `Ember Dark`).
- Configure **Mini-HUD** (`Compact` / `Full HUD` with gear, speed limit, RPM shift-light, and throttle/brake/clutch bars), reset Mini-HUD position, scale size (`0.70x–1.80x`), and tune **Speed Motion Blur** (`Alt+F9`).
- **Bind Wheel Button** (`1–128`, safe even while an H-shifter gear is engaged), toggle **Auto Class Presets**, **Internet Access**, and expand **Advanced Modules & Diagnostics** (`FFB Hook`, `Diff Hook`, `Gas Hook`, `Slipstream`, `Surfaces`, `Ticks / Wheel Sync / Traffic Radar`).

#### 8. Car Spec Lookup & Updates (`База авто и обновы`)
- Check current version vs latest GitHub release and open Releases directly.
- **Car Spec Search (Built-in Database + Wikipedia):** Enter **Brand / Model / Generation** (auto-populated from ETS2 vehicle name; typing cleanly passes key-releases so throttle/brake never stick!) and click **Find (DB + Wiki)** to automatically detect body shape, `Cd`, drivetrain, and curb weight, or fine-tune values manually and hit **Save Car Profile**.

---

### Recommended In-Game ETS2 Sliders
Set inside ETS2 Options so baseline suspension & braking match our physics calibration:
- **Braking Intensity:** `50%`
- **Truck Stability:** `35–50%`
- **Trailer Stability:** `50%`
- **Suspension Stiffness:** `50%`
- **Driveshaft Torque:** `30–50%`

---

### Installation, Hotkeys & Building

#### Installation
1. Download the **[v3.0.0 release](https://github.com/Fel1neee/ets2-car-enhance/releases/tag/v3.0.0)** (`ETS2_Car_Enhance_v3.0.0_by_Fel1neee.zip`, or individual `ets2_car_enhance.dll` and `ets2_car_enhance.ini`) and copy both files into `<ETS2_DIR>\bin\win_x64\plugins\`.
2. *(Optional Reference Mod)* Download `Porsche_Cayman_GT4_Fel1neee.scs` from the same release assets into `<Documents>\Euro Truck Simulator 2\mod\`.
3. Launch ETS2 (`64-bit`, **DirectX 11**).
4. *(Optional)* Recommended camera companion: **MotionCab** plugin for head/G-force camera movement.

#### Hotkeys
- **`Insert`** / **`Alt+F6`** / **Bound Wheel Button** — Toggle menu (auto-saves settings on close)
- **`Alt+F9`** — Toggle Speed Motion Blur
- **`Alt+F10`** — Hot-reload `ets2_car_enhance.ini` and the active car profile (`profiles/<slug>.ini`)

#### Building from Source
Requires **llvm-mingw** (`g++` for Windows x64). All dependencies (`SCS SDK`, `MinHook`, `ImGui`, `stb_image`) are bundled under `third_party/`.
```powershell
.\build.ps1
```

---

## 🇷🇺 Русский

Нативный C++17 / DirectX 11 плагин (`Win64`) для **Euro Truck Simulator 2**, который переносит поведение легковых модов на уровень автосимулятора: добавляет **чистый DirectInput8 FFB 500 Hz**, термомодель 4 колёс и тормозов, физику покрытий и погоды, дифференциал и смену привода, слипстрим за трафиком, автопоиск ТТХ и встроенное меню настройки + **Mini-HUD** на **RU / EN**.

> **Важно — под руль и педали:**  
> Плагин разрабатывался **строго под руль с обратной связью (FFB) и педали**. В нём **нет аркадных подруливаний и костылей под стики или кнопки** — если ты играешь на геймпаде или клавиатуре с мышкой, придётся мириться с честным реализмом.

> **Грузовики и TruckersMP в безопасности:**  
> На тягачах (`> 4` колёс, дизельный лимит RPM или марки грузовиков) физика и FFB автоматически уходят в полный байпас. При запуске **TruckersMP** хуки физики в память безопасно пропускаются.

---

### Рекомендации по модам и совместимости

#### Эталонный мод — Porsche Cayman GT4 (`Porsche_Cayman_GT4_Fel1neee.scs`)
Вся базовая физика, развесовка, аэродинамика и кривые DirectInput8 FFB в v3.0.0 калибровались в первую очередь под **`Porsche_Cayman_GT4_Fel1neee.scs`** (прикреплён прямо в ассетах **[релиза v3.0.0 на GitHub](https://github.com/Fel1neee/ets2-car-enhance/releases/tag/v3.0.0)**). Именно на этом авто игрок получит **самый точный и лучший опыт**.

> **ВНИМАНИЕ — мега-тестовый билд с багами:**  
> **`Porsche_Cayman_GT4_Fel1neee.scs`** — это очень ранний **мега-тестовый мод**, и в нём сейчас **много багов** (особенности модели/шасси/мода в процессе доработки). Учитывайте это при тестах и воспринимайте мод как эталонный стенд под физику.

#### Другие моды и совместимость
- Подойдёт любой обычный легковой или спорткар-мод на 4 колёсах (авто-пресеты `Гражданский / Спорт / Суперкар` + встроенный реестр на 63 авто и парсер Wikipedia сами подтянут массу, `Cd`, привод и ширину резины).
- **Отключите сторонние моды на физику (`physics.sii`)**, иначе они наложатся поверх настроек плагина и сломают калибровку подвески и тормозов.
- Проверенные моды без лишних `physics.sii` правок в нашей связке: `Porsche Cayman GT4`, `BMW M3 G80 Touring`, `Aston Martin DB12`, `Lamborghini Huracan LP580`, `Porsche 991 Turbo S AWD` и аналогичные легковые моды.

---

### Ключевые фишки v3.0.0

- **Чистый DirectInput8 FFB-микшер (500 Hz):**
  - Точный опрос `500 Hz` по QPC-таймеру, нативные аппаратные эффекты **Damper** и **Friction** внутри драйвера руля (с плавным программным фоллбэком, если база их не поддерживает), раздельный лимит на устройство и изоляция руля (`DI8DEVTYPE_DRIVING`) от активных педалей / FFB-джойстиков.
  - **SAT (Self-Aligning Torque)** с реалистичным **провалом усилия в пустоту при сносе/блокировке передка**, загрузкой рейки `Fz`, **контррульным самовозвратом** в заносе, асимметрией кочек **FL/FR**, текстурой покрытия из SDK (`wheel_substance`), **скрабом шин и пульсацией ABS/блокировки**, **резонансом двигателя и рулевой колонки**, **гироскопом**, бустом **Min Force** для шестерёнчатых рулей (G29/G920) и мягким лимитером от клиппинга выше `86%`.
  - Автоматическое восстановление после **`Alt+Tab` (`DIERR_INPUTLOST`)** с плавным `0.5 s` нарастанием усилия.
- **Шины, покрытия, погода и термомодель 4 колёс:**
  - 4 состава (`Слик`, `Полуслик`, `Дорожная`, `Дрифт шины`), авто/ручная ширина переда (`195–325 мм`), **разноширокость задней оси (`+0..80 мм`)** и авто-радиус из SDK.
  - Разное сцепление и сопротивление под каждым колесом (`Асфальт`, `Брусчатка`, `Гравий`, `Грунт`, `Трава`) с уводом в руль на обочине + режимы погоды (`Авто` по дворникам, `Сухо`, `Дождь`, `Зима`) и аквапланирование на широких шинах быстрее `95 км/ч`.
  - Живой прогрев и остывание всех 4 углов (`FL / FR / RL / RR`) с окнами оптимальных температур под каждый состав.
- **4 класса тормозов, клевок и честный Brake Fade:**
  - `Чугун`, `Перфорация`, `Керамика`, `Карбон-керамика` (слабый холодный прихват `<130°C`, потолок перегрева до `850°C`) с независимыми **ABS** (`OFF`, `1–10`), **TC / ESP** (`OFF`, `1–10`) и детектом блокировки передка без ABS.
- **Дифференциал, привод и КПП (`GasHook`):**
  - `Открытый`, `1.5–2 Way LSD` (`10–95%`), `Заварка` (с мягким разжимом на парковке `<15 км/ч`), переключение привода **`Авто / FWD / RWD / AWD`** прямо в меню, динамический скан **Wheel Sync**, **Launch Control** (`2800–6200 RPM`), **Rev-Match** на механике, **Shift-Lock** (безопасно заблокирован на АКПП/аркаде) и **Режим дрифта + Гидроручник** (`0.30–1.30`).
- **Аэродинамика кузова, слипстрим и подвеска:**
  - 4 силуэта (`Седан`, `Хэтч/Купе`, `Суперкар`, `Классика/SUV`) с визуальной продувкой в аэротрубе, потолком прижима, сопротивлением `Cd` и динамическим **слипстримом** за попутным трафиком.
  - Пресеты подвески (`Комфорт`, `Спорт`, `Трек`), стабилизаторы крена, анти-клевок, перенос веса, анти-подскок, `Стабилизация на стыках и бордюрах` и статичная развесовка П/З.
- **Автоопределение ТТХ (встроенная база + Wikipedia API) и индивидуальные профили авто:**
  - Встроенный локальный реестр (**63 модели**) + асинхронный парсер `en.wikipedia.org` API (подтягивает тип кузова, `Cd`, тип привода и массу) с полями ручного уточнения (`Марка / Модель / Поколение`).
  - Раздельное сохранение профилей под каждую машину в `plugins/profiles/<car_slug>.ini` и фоновая проверка обновлений на GitHub.

---

### Подробный тутор по меню (`3×3` хаб и Mini-HUD)

Открыть или закрыть меню в любой момент можно через **`Insert`**, **`Alt+F6`** или назначенную **кнопку на руле** (поддерживается до `128` кнопок). При закрытии меню настройки сохраняются автоматически.

#### Верхняя панель и строка машины
- **Шапка:** кнопка назад (`<`), мгновенный переключатель **`EN / RU`**, кнопка закрытия (`×`).
- **Панель активного авто:** показывает название мода, определённый класс, текущий привод, статус профиля (`Профиль: База` / `Профиль: ЕСТЬ`) и быструю кнопку **`Сохранить профиль`** (`plugins/profiles/<slug>.ini`).

#### 1. Шины (`Tires`)
- Выбор состава: **Слик** (`78–105°C` опт.), **Полуслик** (`68–100°C`), **Дорожная** (`52–95°C`) или **Дрифт шины** (`45–90°C`).
- Карточка с рисунком протектора и живыми температурами 4 колёс (`FL / FR / RL / RR`): синий = холодные, зелёный = рабочая зона, оранжевый/красный = перегрев.
- Настройка ширины переда (`Авто` или `195–325 мм`), **Зад шире переда (`+0..80 мм`)**, радиуса колеса и погоды (`Авто по дворникам / Сухо / Дождь / Зима`).

#### 2. Аэродинамика (`Aerodynamics`)
- Выбор кузова (`Седан`, `Хэтч/Купе`, `Суперкар`, `Классика/SUV`) с окном аэротрубы, плюсами/минусами кузова и живыми значениями прижима/драга в G.
- Галочка **Авто Cd от кузова / Вики** или ручной слайдер **`Cd` (`0.22–0.55`)**, баланс прижима П/З и тумблер **Слипстрим**.

#### 3. Тормоза (`Brakes`)
- Выбор дисков (`Чугун`, `Перфорация`, `Керамика`, `Карбон-керамика`) с визуальным превью раскаления ротора и температурами 4 углов.
- Регулировка **Баланса тормозов (Перёд %)**, **Усилия педали (%)** и **Клевка (Brake Dive)**.

#### 4. Отдача руля (`Steering FFB`)
- Статус активного режима (`HW Демпфер/Трение` или `Pure Force`) и живая шкала **Сила на руле + индикатор `CLIP!`**.
- Ползунки: **Общая сила (`Overall Gain`)** *(не сбрасывается при смене авто без профиля!)*, **Усилие и тяжесть (SAT)**, **Ослабление при сносе передка**, **Самовозврат при заносе**, **Поребрики и удары**, **Покрытие и обочина**, **Вибрация скольжения и блокировки**, **Мин. усилие** (для G29/G920), **Демпфер руля и трение шин**, **Резонанс двигателя и рулевой**.
- Чекбокс **Инверсия FFB** (если база крутит в обратную сторону) и кнопка **Сброс настроек**.

#### 5. Подвеска (`Suspension`)
- Выбор жёсткости (`Комфорт`, `Спорт`, `Трек`), галочка **Стабилизация на стыках и бордюрах**.
- Тонкая настройка стабилизаторов крена, анти-клевка, переноса веса, анти-подскока, отклика стыков и статичной развесовки осей (`Авто` или `40–62%`).

#### 6. Система и Дифф (`System & Diff`)
- Независимые кнопки и уровни **`ABS`** (`OFF`, `1–10`) и **`TC / ESP`** (`OFF`, `1–10`).
- Выбор дифференциала (`Открытый`, `Блокировка LSD` с преднатягом `10–95%`, `Заварка`) + **Стабилизация руля**.
- Принудительный выбор привода (**`Авто / FWD / RWD / AWD`**), режима КПП (**`Обычный / Shift-Lock / Rev-Match`**), **Launch Control** с настройкой оборотов старта (`2800–6200 RPM`) и **Режим Дрифта + усилие Гидроручника**.

#### 7. Настройки (`Settings`)
- Язык (**`English / Русский`**) и **4 темы оформления** (`Hydrogen Dark`, `Carbon Slate`, `Cobalt Steel`, `Ember Dark`).
- Настройка **Mini-HUD** (`Компакт / Полный HUD` со скоростью, передачей, шифт-лайтом, лимитом скорости и полосами газа/тормоза/сцепления), сброс позиции и масштаб (`0.70x–1.80x`).
- Вкл/выкл и ползунки **Размытия скорости (`Alt+F9`)**, кнопка **Назначить кнопку меню на руль** (работает даже при зажатой передаче H-shifter), тумблеры сети/уведомлений и блок **Дополнительные модули и диагностика** (раздельные рубильники модулей + счётчики `Тики / Синхр. колёс / Радар трафика`).

#### 8. База авто и обновы (`Car Lookup & Updates`)
- Проверка актуальной версии с GitHub и кнопка перехода на последний релиз.
- **Поиск авто (Встроенная база + Wikipedia):** поля **Марка / Модель / Поколение** (заполняются из названия текущего авто; при вводе текста игра не теряет отпускание газа/тормоза!). Кнопка **Найти (База + Wiki)** подтягивает кузов, привод, `Cd` и массу, а ниже можно докрутить параметры вручную и сохранить в **Сохранить профиль авто**.

---

### Эталонные ползунки внутри самой ETS2
Для корректной работы физики и тормозов выставь в настройках ETS2:
- **Интенсивность торможения:** `50%`
- **Устойчивость тягача:** `35–50%`
- **Устойчивость прицепа:** `50%`
- **Жёсткость подвески:** `50%`
- **Момент кардана:** `30–50%`

---

### Установка, клавиши и сборка

#### Установка
1. Скачай **[релиз v3.0.0](https://github.com/Fel1neee/ets2-car-enhance/releases/tag/v3.0.0)** (`ETS2_Car_Enhance_v3.0.0_by_Fel1neee.zip` или отдельно `ets2_car_enhance.dll` и `ets2_car_enhance.ini`) и скопируй оба файла в `<Папка_ETS2>\bin\win_x64\plugins\`.
2. *(По желанию, эталонный тестовый мод)* Скачай `Porsche_Cayman_GT4_Fel1neee.scs` из того же релиза в `<Документы>\Euro Truck Simulator 2\mod\`.
3. Запусти ETS2 (`64-bit`, **DirectX 11**).
4. *(По желанию)* Хорошо сочетается с плагином камеры **MotionCab**.

#### Горячие клавиши
- **`Insert`** / **`Alt+F6`** / **Кнопка на руле** — открыть/закрыть меню (автосохранение при закрытии)
- **`Alt+F9`** — вкл/выкл размытие скорости
- **`Alt+F10`** — перезагрузить `ets2_car_enhance.ini` и профиль активной машины

#### Сборка из исходников
Нужен **llvm-mingw** (`g++` под Windows x64). Все библиотеки (`SCS SDK`, `MinHook`, `ImGui`, `stb_image`) уже лежат в `third_party/`.
```powershell
.\build.ps1
```
