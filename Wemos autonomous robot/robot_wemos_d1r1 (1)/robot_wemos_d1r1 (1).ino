/*  =====================================================================
    AI EXPLORER  –  Wemos D1 R1 (Uno-form-factor ESP8266)
    Fixes applied:
      1. Correct Wemos D1 R1 pin mapping (GPIO numbers, not Arduino Uno)
      2. Fully non-blocking autonomous state machine (no while-loops / long delays)
      3. Manual mode works on both mouse AND touch via Pointer Events API
      4. Proximity zones: <10 cm reverse | 10-25 scan | 25-50 regulate | >50 cruise
      5. WDT-safe: yield() called every iteration, server always serviced
    ===================================================================== */

#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>
#include <Servo.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <SPI.h>

/* -----------------------------------------------------------------------
   WIFI
   --------------------------------------------------------------------- */
const char* ssid     = "YOUR_WIFI_NAME";
const char* password = "YOUR_WIFI_PASSWORD";

/* -----------------------------------------------------------------------
   WEMOS D1 R1  –  PIN MAP
   The D1 R1 silkscreen uses Arduino-style labels but the actual GPIO
   numbers differ.  Use the Dx aliases defined by the ESP8266 Arduino core:

   Silkscreen | ESP8266 GPIO | Notes
   -----------|--------------|---------------------------
   D0         | GPIO16       | No PWM, no interrupt
   D1         | GPIO5        | I2C SCL
   D2         | GPIO4        | I2C SDA
   D3         | GPIO0        | 10k pull-up, boot select
   D4         | GPIO2        | 10k pull-up, onboard LED
   D5         | GPIO14       | SPI SCK
   D6         | GPIO12       | SPI MISO
   D7         | GPIO13       | SPI MOSI
   D8         | GPIO15       | 10k pull-down, boot select
   D9 / RX    | GPIO3        | Serial RX – avoid if using Serial
   D10/ TX    | GPIO1        | Serial TX – avoid if using Serial
   D11        | GPIO9        | Flash memory – DO NOT USE
   D12        | GPIO10       | Flash memory – DO NOT USE
   A0         | ADC0         | Analog input only

   FINAL PIN ASSIGNMENT — no conflicts:
   ┌─────────────┬──────────┬────────────────────────────────────────────┐
   │ Silkscreen  │ GPIO     │ Function                                   │
   ├─────────────┼──────────┼────────────────────────────────────────────┤
   │ D0          │ GPIO16   │ Motor IN1  (left dir A)                    │
   │ D1          │ GPIO5    │ Motor IN2  (left dir B)                    │
   │ D2          │ GPIO4    │ Motor IN3  (right dir A)                   │
   │ D3          │ GPIO0    │ Motor ENA  (left PWM)  ← boot pullup, ok  │
   │ D4          │ GPIO2    │ Motor ENB  (right PWM) ← boot pullup, ok  │
   │ D5          │ GPIO14   │ OLED SCK   (hardware SPI clock)            │
   │ D6          │ GPIO12   │ HC-SR04 ECHO                               │
   │ D7          │ GPIO13   │ OLED MOSI  (hardware SPI data)             │
   │ D8          │ GPIO15   │ OLED DC    (data/command)                  │
   │ D9 / RX     │ GPIO3    │ HC-SR04 TRIG  ← Serial must be OFF        │
   │ D10 / TX    │ GPIO1    │ Servo signal  ← Serial must be OFF        │
   │ A0          │ ADC0     │ Motor IN4  (right dir B, digitalWrite ok)  │
   │ OLED CS     │ GND      │ Tie to GND — only SPI device, always sel   │
   │ OLED RES    │ 3.3V     │ Tie to 3.3V — no reset pin needed          │
   └─────────────┴──────────┴────────────────────────────────────────────┘

   OLED needs: SCK=D5, MOSI=D7, CS=?, DC=D8, RES=3.3V (tied, no pin needed)
   CS is the last pin needed. All D-pins taken. A0 is IN4.
   → Wire OLED CS directly to GND. With only one SPI device, CS can be
     permanently pulled LOW (always selected). This is safe and common practice
     when there is only one SPI peripheral on the bus.

   FINAL: OLED CS → GND (permanent select, single SPI device)
          OLED RES → 3.3V (no reset pin needed)

   *** DO NOT use D11 (GPIO9) or D12 (GPIO10) — flash memory pins ***
   *** Serial.begin() must NOT be called — D9 and D10 are in use  ***
   --------------------------------------------------------------------- */

#define TRIG_PIN   D9    // GPIO3  (RX pin — Serial must be off)
#define ECHO_PIN   D6    // GPIO12
#define SERVO_PIN  D10   // GPIO1  (TX pin — Serial must be off)

#define ENA        D3    // GPIO0  – left motor PWM enable
#define ENB        D4    // GPIO2  – right motor PWM enable
#define IN1        D0    // GPIO16 – left  motor dir A
#define IN2        D1    // GPIO5  – left  motor dir B
#define IN3        D2    // GPIO4  – right motor dir A
#define IN4        A0    // ADC0   – right motor dir B (digitalWrite works on ESP8266 A0)

/* SSD1306 hardware SPI OLED  (0.96", 128x64)
   SCK  → D5 (GPIO14)   MOSI → D7 (GPIO13)
   DC   → D8 (GPIO15)   CS   → GND (permanent select — only SPI device on bus)
   RES  → 3.3V          (no reset pin needed)
   VCC  → 3.3V          GND  → GND                                        */
#define OLED_DC    D8    // GPIO15
#define OLED_RES   -1    // tied to 3.3V, no pin
#define OLED_CS    -1    // tied to GND,  no pin
Adafruit_SSD1306 display(128, 64, &SPI, OLED_DC, OLED_RES, OLED_CS);

/* -----------------------------------------------------------------------
   SPEED CALIBRATION
   Tune LHS_MULT / RHS_MULT so the car drives straight.
   --------------------------------------------------------------------- */
const float LHS_MULT = 0.70f;
const float RHS_MULT = 0.50f;
const int   MIN_PWM  = 480;
const int   MAX_PWM  = 1023;

/* -----------------------------------------------------------------------
   PROXIMITY ZONES
   --------------------------------------------------------------------- */
#define ZONE_EMERGENCY  10   // cm  – hard reverse
#define ZONE_SCAN       25   // cm  – stop & scan left/right
#define ZONE_REGULATE   50   // cm  – slow down & vector-steer
//  > ZONE_REGULATE     → full-speed cruise

/* -----------------------------------------------------------------------
   GLOBALS
   --------------------------------------------------------------------- */
Servo            myServo;
ESP8266WebServer server(80);

bool   autoMode      = true;
bool   wifiConnected = false;
int    dist          = 100;
int    angle         = 90;
int    activePWM     = 0;
String logData       = "Timestamp_s,Event,Detail\n";
bool   hasNewLog     = false;

unsigned long lastServoTime = 0;
unsigned long lastPingTime  = 0;
unsigned long lastOledTime  = 0;

int servoStep = 3;   // degrees per tick

/* Non-blocking autonomous state machine */
enum AutoState { CRUISING, REGULATING, SCANNING_L, SCANNING_R, SCANNING_CTR,
                 REVERSING, TURNING_L, TURNING_R };
AutoState     autoState  = CRUISING;
unsigned long stateTimer = 0;
int           scanLeft   = 0, scanRight = 0;

/* -----------------------------------------------------------------------
   FUNCTION PROTOTYPES
   --------------------------------------------------------------------- */
void stopMotors();
void goForward(int sL, int sR);
void goBackward(int s);
void pivotLeft(int s);
void pivotRight(int s);
void handleManual(char d);
void refreshOLED();
int  ping();
void runAutoFSM();

/* =====================================================================
   WEB PAGE
   – Pointer Events work on both desktop mouse AND mobile touch
   – Auto/Manual buttons update the OLED mode label too
   ===================================================================== */
const char PAGE_MAIN[] PROGMEM = R"=====(
<!DOCTYPE html>
<html>
<head>
  <title>AI Explorer</title>
  <meta name="viewport" content="width=device-width,initial-scale=1,maximum-scale=1,user-scalable=no">
  <style>
    *{box-sizing:border-box;-webkit-tap-highlight-color:transparent}
    body{font-family:sans-serif;background:#0d1117;color:#cdd6f4;margin:0;padding:10px;text-align:center}
    .card{max-width:420px;margin:auto;background:#1e1e2e;padding:16px;border-radius:16px;box-shadow:0 8px 24px #00000066}
    h2{margin:0 0 12px;color:#cba6f7;letter-spacing:3px;font-size:18px}
    canvas{background:#11111b;border-radius:10px;width:100%;height:auto;display:block}
    .statusbar{display:flex;justify-content:space-around;background:#181825;border-radius:8px;padding:8px 4px;margin:10px 0;font-size:13px}
    .statusbar b{color:#a6e3a1}
    .row{display:flex;gap:10px;margin-bottom:10px}
    .btn{flex:1;padding:13px 0;border:2px solid #cba6f7;background:transparent;color:#cba6f7;
         border-radius:9px;font-weight:700;font-size:14px;cursor:pointer;transition:.2s}
    .btn.active,.btn:active{background:#cba6f7;color:#1e1e2e}
    .dpad{display:grid;grid-template-columns:repeat(3,68px);grid-template-rows:repeat(3,68px);
          gap:8px;margin:10px auto;width:fit-content}
    .jb{width:68px;height:68px;background:#181825;border:2px solid #89b4fa;border-radius:11px;
        display:flex;align-items:center;justify-content:center;font-size:24px;color:#89b4fa;
        cursor:pointer;user-select:none;touch-action:none;transition:.15s}
    .jb.p,.jb:active{background:#89b4fa;color:#1e1e2e}
    .sp{width:68px;height:68px}
    .dlbtn{width:100%;padding:12px;background:#313244;border:none;color:#cdd6f4;
           border-radius:9px;font-weight:700;font-size:14px;cursor:pointer;margin-top:4px}
    .dlbtn:hover{background:#45475a}
  </style>
</head>
<body>
<div class="card">
  <h2>&#9733; AI COMMAND CENTER &#9733;</h2>
  <canvas id="rc" width="280" height="140"></canvas>

  <div class="statusbar">
    <span>DIST:&nbsp;<b id="sd">--</b>&nbsp;cm</span>
    <span>SERVO:&nbsp;<b id="sa">90</b>&deg;</span>
    <span>MODE:&nbsp;<b id="sm">AUTO</b></span>
  </div>

  <div class="row">
    <button class="btn active" id="bA" onclick="setMode('A')">AUTO</button>
    <button class="btn"        id="bM" onclick="setMode('M')">MANUAL</button>
  </div>

  <div class="dpad">
    <div class="sp"></div><div class="jb" id="bF">&#9650;</div><div class="sp"></div>
    <div class="jb" id="bL">&#9664;</div>
    <div class="jb" id="bS">&#9632;</div>
    <div class="jb" id="bR">&#9654;</div>
    <div class="sp"></div><div class="jb" id="bB">&#9660;</div><div class="sp"></div>
  </div>

  <button class="dlbtn" onclick="location.href='/download'">&#11123;&nbsp;DOWNLOAD CSV</button>
</div>

<script>
const cv=document.getElementById('rc'), ctx=cv.getContext('2d');

/* Mode */
function setMode(m){
  fetch('/mode?v='+m).then(()=>{
    ['A','M'].forEach(x=>document.getElementById('b'+x).classList.toggle('active',x===m));
    document.getElementById('sm').textContent=m==='A'?'AUTO':'MANUAL';
  });
}

/* Movement – pointer events cover mouse + touch */
function mv(d){fetch('/move?d='+d);}
function bind(id,dir){
  const el=document.getElementById(id);
  el.addEventListener('pointerdown', e=>{e.preventDefault();el.classList.add('p');mv(dir);});
  el.addEventListener('pointerup',   e=>{e.preventDefault();el.classList.remove('p');mv('S');});
  el.addEventListener('pointerleave',e=>{e.preventDefault();el.classList.remove('p');mv('S');});
}
['F','B','L','R','S'].forEach(d=>bind('b'+d,d));

/* Radar */
function drawRadar(a,d){
  const W=280,H=140,cx=W/2,cy=H,R=H-6;
  ctx.clearRect(0,0,W,H);
  // rings
  [0.33,0.66,1].forEach(f=>{
    ctx.beginPath();ctx.arc(cx,cy,R*f,Math.PI,0);
    ctx.strokeStyle='#313244';ctx.lineWidth=1;ctx.stroke();
  });
  // spokes
  [30,60,90,120,150].forEach(deg=>{
    const r=Math.PI-(deg*Math.PI/180);
    ctx.beginPath();ctx.moveTo(cx,cy);
    ctx.lineTo(cx+R*Math.cos(r),cy-R*Math.sin(r));
    ctx.strokeStyle='#313244';ctx.lineWidth=1;ctx.stroke();
  });
  // zone labels
  ctx.fillStyle='#585b70';ctx.font='9px sans-serif';ctx.textAlign='center';
  ctx.fillText('50cm',cx+R*0.66*Math.cos(Math.PI*0.15),cy-R*0.66*Math.sin(Math.PI*0.15)-3);
  ctx.fillText('25cm',cx+R*0.33*Math.cos(Math.PI*0.15),cy-R*0.33*Math.sin(Math.PI*0.15)-3);
  // sweep line
  const sw=Math.PI-(a*Math.PI/180);
  ctx.beginPath();ctx.moveTo(cx,cy);
  ctx.lineTo(cx+R*Math.cos(sw),cy-R*Math.sin(sw));
  ctx.strokeStyle='#a6e3a1';ctx.lineWidth=2;ctx.stroke();
  // dot
  const dr=Math.min(d,100)/100*R;
  const dc=d<10?'#f38ba8':d<25?'#fab387':d<50?'#f9e2af':'#a6e3a1';
  ctx.beginPath();
  ctx.arc(cx+dr*Math.cos(sw),cy-dr*Math.sin(sw),6,0,2*Math.PI);
  ctx.fillStyle=dc;ctx.fill();
}

/* Poll */
setInterval(()=>{
  fetch('/status').then(r=>r.json()).then(d=>{
    document.getElementById('sd').textContent=d.dist;
    document.getElementById('sa').textContent=d.angle;
    drawRadar(d.angle,d.dist);
  }).catch(()=>{});
},150);
</script>
</body></html>
)=====";

/* =====================================================================
   SETUP
   ===================================================================== */
void setup() {
  // Serial only needed for debug – comment out for production
  // (D9/RX and D10/TX are freed up if Serial is off)
  // Serial.begin(115200);

  analogWriteRange(1023);

  pinMode(TRIG_PIN, OUTPUT);
  pinMode(ECHO_PIN, INPUT);
  pinMode(ENA, OUTPUT); pinMode(ENB, OUTPUT);
  pinMode(IN1, OUTPUT); pinMode(IN2, OUTPUT);
  pinMode(IN3, OUTPUT); pinMode(IN4, OUTPUT);

  stopMotors();

  myServo.attach(SERVO_PIN);
  myServo.write(90);

  /* OLED */
  display.begin(SSD1306_SWITCHCAPVCC);
  display.clearDisplay();
  display.setTextColor(WHITE);
  display.setTextSize(1);
  display.setCursor(0, 0);
  display.println("Connecting WiFi...");
  display.display();

  /* WiFi */
  WiFi.begin(ssid, password);
  unsigned long t0 = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < 10000) {
    delay(400);
    display.print(".");
    display.display();
    yield();
  }

  display.clearDisplay();
  display.setCursor(0, 0);
  if (WiFi.status() == WL_CONNECTED) {
    wifiConnected = true;
    display.println("WiFi CONNECTED!");
    display.println(WiFi.localIP().toString());
    display.println("Mode: AUTO");
  } else {
    wifiConnected = false;
    display.println("WiFi FAILED");
    display.println("OFFLINE MODE");
    display.println("Manual control only");
  }
  display.display();
  delay(3000);

  if (wifiConnected) {
    /* Routes – only registered when WiFi is available */
    server.on("/", []() {
      server.send_P(200, "text/html", PAGE_MAIN);
    });

    server.on("/mode", []() {
      bool want = (server.arg("v") == "A");
      if (autoMode != want) {
        autoMode  = want;
        autoState = CRUISING;
        stopMotors();
      }
      server.send(200, "text/plain", "OK");
    });

    server.on("/status", []() {
      String j = "{\"dist\":" + String(dist) +
                 ",\"angle\":" + String(angle) +
                 ",\"newLog\":\"" + (hasNewLog ? "YES" : "NO") + "\"}";
      server.send(200, "application/json", j);
      hasNewLog = false;
    });

    server.on("/move", []() {
      if (!autoMode) {
        String arg = server.arg("d");
        if (arg.length() > 0) handleManual(arg[0]);
      }
      server.send(200, "text/plain", "OK");
    });

    server.on("/download", []() {
      server.send(200, "text/csv", logData);
    });

    server.begin();
    autoMode  = true;   // WiFi connected → start in AUTO
    autoState = CRUISING;
  } else {
    autoMode  = false;  // No WiFi → MANUAL only, motors stopped until commanded
    stopMotors();
  }
}

/* =====================================================================
   MAIN LOOP  –  fully non-blocking, WDT-safe
   ===================================================================== */
void loop() {
  if (wifiConnected) server.handleClient();
  yield();

  unsigned long now = millis();

  /* Servo sweep – paused during reverse/turn/scan states */
  if (autoState == CRUISING || autoState == REGULATING) {
    if (now - lastServoTime > 20) {
      angle += servoStep;
      if (angle >= 165 || angle <= 15) servoStep = -servoStep;
      angle = constrain(angle, 5, 175);
      myServo.write(angle);
      lastServoTime = now;
    }
  }

  /* Ultrasonic ping */
  if (now - lastPingTime > 60) {
    dist = ping();
    lastPingTime = now;
  }

  /* OLED at 5 Hz */
  if (now - lastOledTime > 200) {
    refreshOLED();
    lastOledTime = now;
  }

  /* Navigation */
  if (autoMode) runAutoFSM();

  yield();
}

/* =====================================================================
   AUTONOMOUS FINITE STATE MACHINE  –  zero blocking delays
   =====================================================================
   States:
     CRUISING     – >50 cm, full speed ahead, servo sweeping
     REGULATING   – 25–50 cm, reduce speed, vector-steer away from wall
     SCANNING_L   – servo swinging to 170° to sample left distance
     SCANNING_R   – servo swinging to 10°  to sample right distance
     SCANNING_CTR – servo returning to 90°  after scan
     REVERSING    – straight reverse for 600 ms
     TURNING_L    – pivot left  for 500 ms
     TURNING_R    – pivot right for 500 ms
   ===================================================================== */
void runAutoFSM() {
  unsigned long now = millis();

  switch (autoState) {

    /* ------ CRUISING ---------------------------------------------- */
    case CRUISING:
      goForward(MAX_PWM, MAX_PWM);
      activePWM = MAX_PWM;

      if (dist > 0 && dist < ZONE_EMERGENCY) {
        stopMotors();
        myServo.write(90);
        autoState  = REVERSING;
        stateTimer = now;
        logData += String(now / 1000) + ",EMERGENCY_REVERSE," + String(dist) + "\n";
        hasNewLog = true;
      } else if (dist < ZONE_SCAN) {
        stopMotors();
        // begin scan: swing servo left first
        autoState  = SCANNING_L;
        stateTimer = now;
        myServo.write(170);
      } else if (dist < ZONE_REGULATE) {
        autoState = REGULATING;
      }
      break;

    /* ------ REGULATING (25–50 cm) --------------------------------- */
    case REGULATING: {
      activePWM = map(dist, ZONE_SCAN, ZONE_REGULATE, MIN_PWM, MAX_PWM);
      activePWM = constrain(activePWM, MIN_PWM, MAX_PWM);

      // Vector-steer: bias away from whichever side the obstacle is on
      if (angle > 115)      goForward(activePWM * 0.5, activePWM);  // obstacle left  → steer right
      else if (angle < 65)  goForward(activePWM, activePWM * 0.5);  // obstacle right → steer left
      else                  goForward(activePWM, activePWM);

      if (dist > ZONE_REGULATE)     autoState = CRUISING;
      else if (dist < ZONE_EMERGENCY) { stopMotors(); autoState = REVERSING; stateTimer = now; }
      else if (dist < ZONE_SCAN)    { stopMotors(); autoState = SCANNING_L; stateTimer = now; myServo.write(170); }
      break;
    }

    /* ------ SCANNING_L – wait for servo to reach 170° ------------ */
    case SCANNING_L:
      if (now - stateTimer > 600) {          // 600 ms travel time
        scanLeft   = ping();
        autoState  = SCANNING_R;
        stateTimer = now;
        myServo.write(10);
      }
      break;

    /* ------ SCANNING_R – wait for servo to reach 10° ------------- */
    case SCANNING_R:
      if (now - stateTimer > 600) {
        scanRight  = ping();
        autoState  = SCANNING_CTR;
        stateTimer = now;
        myServo.write(90);
        logData += String(now / 1000) + ",SCAN,L=" + String(scanLeft) + "|R=" + String(scanRight) + "\n";
        hasNewLog = true;
      }
      break;

    /* ------ SCANNING_CTR – centre servo, decide turn -------------- */
    case SCANNING_CTR:
      if (now - stateTimer > 300) {
        if (scanLeft < 20 && scanRight < 20) {
          // Dead-end: reverse then turn 180°
          autoState  = REVERSING;
          stateTimer = now;
        } else if (scanLeft >= scanRight) {
          autoState  = TURNING_L;
          stateTimer = now;
        } else {
          autoState  = TURNING_R;
          stateTimer = now;
        }
      }
      break;

    /* ------ REVERSING --------------------------------------------- */
    case REVERSING:
      goBackward(MAX_PWM);
      activePWM = MAX_PWM;
      if (now - stateTimer > 700) {
        stopMotors();
        // After reverse, decide turn based on last scan
        // (if no scan data yet, default to right)
        if (scanLeft >= scanRight) {
          autoState  = TURNING_L;
        } else {
          autoState  = TURNING_R;
        }
        stateTimer = now;
      }
      break;

    /* ------ TURNING_L --------------------------------------------- */
    case TURNING_L:
      pivotLeft(MAX_PWM);
      if (now - stateTimer > 600) {
        stopMotors();
        scanLeft = scanRight = 0;   // reset scan data
        autoState = CRUISING;
      }
      break;

    /* ------ TURNING_R --------------------------------------------- */
    case TURNING_R:
      pivotRight(MAX_PWM);
      if (now - stateTimer > 600) {
        stopMotors();
        scanLeft = scanRight = 0;
        autoState = CRUISING;
      }
      break;
  }
}

/* =====================================================================
   MOTOR FUNCTIONS
   4-wheel chassis, L298N dual H-bridge (or similar)
   ENA controls left side,  ENB controls right side
   ===================================================================== */
void goForward(int sL, int sR) {
  analogWrite(ENA, (int)(sL * LHS_MULT));
  analogWrite(ENB, (int)(sR * RHS_MULT));
  digitalWrite(IN1, LOW);  digitalWrite(IN2, HIGH);   // left  forward
  digitalWrite(IN3, LOW);  digitalWrite(IN4, HIGH);   // right forward
}

void goBackward(int s) {
  analogWrite(ENA, (int)(s * LHS_MULT));
  analogWrite(ENB, (int)(s * RHS_MULT));
  digitalWrite(IN1, HIGH); digitalWrite(IN2, LOW);    // left  backward
  digitalWrite(IN3, HIGH); digitalWrite(IN4, LOW);    // right backward
}

// Tank-pivot: left wheels backward, right forward
void pivotLeft(int s) {
  analogWrite(ENA, (int)(s * LHS_MULT));
  analogWrite(ENB, (int)(s * RHS_MULT));
  digitalWrite(IN1, HIGH); digitalWrite(IN2, LOW);    // left  backward
  digitalWrite(IN3, LOW);  digitalWrite(IN4, HIGH);   // right forward
}

// Tank-pivot: left wheels forward, right backward
void pivotRight(int s) {
  analogWrite(ENA, (int)(s * LHS_MULT));
  analogWrite(ENB, (int)(s * RHS_MULT));
  digitalWrite(IN1, LOW);  digitalWrite(IN2, HIGH);   // left  forward
  digitalWrite(IN3, HIGH); digitalWrite(IN4, LOW);    // right backward
}

void stopMotors() {
  analogWrite(ENA, 0); analogWrite(ENB, 0);
  digitalWrite(IN1, LOW); digitalWrite(IN2, LOW);
  digitalWrite(IN3, LOW); digitalWrite(IN4, LOW);
  activePWM = 0;
}

/* =====================================================================
   MANUAL CONTROL
   ===================================================================== */
void handleManual(char d) {
  switch (d) {
    case 'F': goForward(MAX_PWM, MAX_PWM); break;
    case 'B': goBackward(MAX_PWM);         break;
    case 'L': pivotLeft(MAX_PWM);          break;
    case 'R': pivotRight(MAX_PWM);         break;
    default:  stopMotors();                break;  // 'S' or anything else
  }
}

/* =====================================================================
   OLED  DISPLAY  –  128x64 layout
   ┌─────────────────────────────┐
   │ AUTO          PWM: 75%      │  row 0  (y=0,  size 1)
   ├─────────────────────────────┤
   │       42 cm                 │  row 1  (y=13, size 2)
   │ ████████░░░░░░░░░░░░░░░░░░ │  row 2  (y=33, bar)
   ├─────────────────────────────┤
   │ SV:90°  CRUISE              │  row 3  (y=42, size 1)
   ├─────────────────────────────┤
   │ 192.168.1.42  [OFFLINE]     │  row 4  (y=54, size 1)
   └─────────────────────────────┘
   ===================================================================== */
void refreshOLED() {
  display.clearDisplay();

  /* --- Row 0: Mode + PWM % --- */
  display.setTextSize(1);
  display.setCursor(0, 0);
  if (autoMode) {
    display.print("AUTO");
  } else {
    display.print("MANUAL");
  }
  display.setCursor(72, 0);
  display.print("PWM:");
  display.print(map(activePWM, 0, 1023, 0, 100));
  display.print("%");

  display.drawLine(0, 10, 128, 10, WHITE);

  /* --- Row 1: Distance (large) --- */
  display.setTextSize(2);
  display.setCursor(14, 13);
  display.print(dist);
  display.print(" cm");

  /* --- Row 2: Distance bar --- */
  int bar = map(constrain(dist, 0, 100), 0, 100, 0, 128);
  display.fillRect(0, 33, bar, 5, WHITE);
  display.drawRect(0, 33, 128, 5, WHITE);   // outline

  display.drawLine(0, 40, 128, 40, WHITE);

  /* --- Row 3: Servo angle + Auto state --- */
  display.setTextSize(1);
  display.setCursor(0, 42);
  display.print("SV:");
  display.print(angle);
  display.print((char)247);   // degree symbol

  const char* stateStr = "";
  if (!wifiConnected) {
    stateStr = "OFFLINE";
  } else {
    switch (autoState) {
      case CRUISING:     stateStr = "CRUISE"; break;
      case REGULATING:   stateStr = "SLOW";   break;
      case SCANNING_L:
      case SCANNING_R:
      case SCANNING_CTR: stateStr = "SCAN";   break;
      case REVERSING:    stateStr = "REV";    break;
      case TURNING_L:    stateStr = "TURN-L"; break;
      case TURNING_R:    stateStr = "TURN-R"; break;
    }
  }
  display.setCursor(72, 42);
  display.print(stateStr);

  display.drawLine(0, 52, 128, 52, WHITE);

  /* --- Row 4: IP address or OFFLINE label --- */
  display.setCursor(0, 55);
  if (wifiConnected) {
    display.print(WiFi.localIP().toString());
  } else {
    display.print("No WiFi - Manual Only");
  }

  display.display();
}

/* =====================================================================
   ULTRASONIC
   25 ms timeout → max measurable range ~425 cm (plenty)
   ===================================================================== */
int ping() {
  digitalWrite(TRIG_PIN, LOW);
  delayMicroseconds(2);
  digitalWrite(TRIG_PIN, HIGH);
  delayMicroseconds(10);
  digitalWrite(TRIG_PIN, LOW);
  long us = pulseIn(ECHO_PIN, HIGH, 25000);
  int cm = (int)(us * 0.034f / 2.0f);
  return (cm <= 0 || cm > 400) ? 100 : cm;  // return 100 if no echo
}
