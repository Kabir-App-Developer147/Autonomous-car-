/*  =====================================================================
    AI EXPLORER  –  Wemos D1 R1 (Uno-form-factor ESP8266)
    ===================================================================== */

#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>
#include <Servo.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <SPI.h>

const char* ssid     = "Airtel_INDIA";
const char* password = "444455555";

/*  PIN MAP
    D0=IN1  D1=IN2  D2=IN3  D3=ENA  D4=ENB
    D5=OLED_SCK  D6=ECHO  D7=OLED_MOSI  D8=OLED_DC
    D9=TRIG  D10=SERVO  A0=IN4
    OLED CS→GND   OLED RES→3.3V  */

#define TRIG_PIN   D9
#define ECHO_PIN   D6
#define SERVO_PIN  D10

#define ENA   D3
#define ENB   D4
#define IN1   D0
#define IN2   D1
#define IN3   D2
#define IN4   A0

#define OLED_DC   D8
#define OLED_RES  -1
#define OLED_CS   -1
Adafruit_SSD1306 display(128, 64, &SPI, OLED_DC, OLED_RES, OLED_CS);

const float LHS_MULT = 0.70f;
const float RHS_MULT = 0.50f;
const int   MIN_PWM  = 480;
const int   MAX_PWM  = 1023;

#define ZONE_EMERGENCY  10
#define ZONE_SCAN       25
#define ZONE_REGULATE   50

Servo            myServo;
ESP8266WebServer server(80);

bool   autoMode      = true;
bool   wifiConnected = false;
int    dist          = 100;
int    distRaw       = 100;
int    dist100count  = 0;
int    angle         = 90;
int    activePWM     = 0;
String logData       = "Timestamp_s,Event,Detail\n";
bool   hasNewLog     = false;

unsigned long lastServoTime = 0;
unsigned long lastPingTime  = 0;
unsigned long lastOledTime  = 0;
int servoStep = 3;

enum AutoState { CRUISING, REGULATING, SCANNING_L, SCANNING_R, SCANNING_CTR,
                 REVERSING, TURNING_L, TURNING_R };
AutoState     autoState  = CRUISING;
unsigned long stateTimer = 0;
int           scanLeft   = 0, scanRight = 0;

void stopMotors();
void goForward(int sL, int sR);
void goBackward(int s);
void pivotLeft(int s);
void pivotRight(int s);
void handleManual(char d);
void refreshOLED();
int  ping();
void runAutoFSM();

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
const cv=document.getElementById('rc'),ctx=cv.getContext('2d');
function setMode(m){
  fetch('/mode?v='+m).then(()=>{
    ['A','M'].forEach(x=>document.getElementById('b'+x).classList.toggle('active',x===m));
    document.getElementById('sm').textContent=m==='A'?'AUTO':'MANUAL';
  });
}
function mv(d){fetch('/move?d='+d);}
function bind(id,dir){
  const el=document.getElementById(id);
  el.addEventListener('pointerdown',e=>{e.preventDefault();el.classList.add('p');mv(dir);});
  el.addEventListener('pointerup',  e=>{e.preventDefault();el.classList.remove('p');mv('S');});
  el.addEventListener('pointerleave',e=>{e.preventDefault();el.classList.remove('p');mv('S');});
}
['F','B','L','R','S'].forEach(d=>bind('b'+d,d));
function drawRadar(a,d){
  const W=280,H=140,cx=W/2,cy=H,R=H-6;
  ctx.clearRect(0,0,W,H);
  [0.33,0.66,1].forEach(f=>{
    ctx.beginPath();ctx.arc(cx,cy,R*f,Math.PI,0);
    ctx.strokeStyle='#313244';ctx.lineWidth=1;ctx.stroke();
  });
  [30,60,90,120,150].forEach(deg=>{
    const r=Math.PI-(deg*Math.PI/180);
    ctx.beginPath();ctx.moveTo(cx,cy);
    ctx.lineTo(cx+R*Math.cos(r),cy-R*Math.sin(r));
    ctx.strokeStyle='#313244';ctx.lineWidth=1;ctx.stroke();
  });
  ctx.fillStyle='#585b70';ctx.font='9px sans-serif';ctx.textAlign='center';
  ctx.fillText('50cm',cx+R*0.66*Math.cos(Math.PI*0.15),cy-R*0.66*Math.sin(Math.PI*0.15)-3);
  ctx.fillText('25cm',cx+R*0.33*Math.cos(Math.PI*0.15),cy-R*0.33*Math.sin(Math.PI*0.15)-3);
  const sw=Math.PI-(a*Math.PI/180);
  ctx.beginPath();ctx.moveTo(cx,cy);
  ctx.lineTo(cx+R*Math.cos(sw),cy-R*Math.sin(sw));
  ctx.strokeStyle='#a6e3a1';ctx.lineWidth=2;ctx.stroke();
  const dr=Math.min(d,100)/100*R;
  const dc=d<10?'#f38ba8':d<25?'#fab387':d<50?'#f9e2af':'#a6e3a1';
  ctx.beginPath();
  ctx.arc(cx+dr*Math.cos(sw),cy-dr*Math.sin(sw),6,0,2*Math.PI);
  ctx.fillStyle=dc;ctx.fill();
}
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

void setup() {
  // Serial.begin(115200);  // DO NOT uncomment — D9 and D10 are in use

  analogWriteRange(1023);

  pinMode(TRIG_PIN, OUTPUT);
  pinMode(ECHO_PIN, INPUT);
  pinMode(ENA, OUTPUT); pinMode(ENB, OUTPUT);
  pinMode(IN1, OUTPUT); pinMode(IN2, OUTPUT);
  pinMode(IN3, OUTPUT); pinMode(IN4, OUTPUT);

  stopMotors();

  myServo.attach(SERVO_PIN);
  myServo.write(90);

  display.begin(SSD1306_SWITCHCAPVCC);
  display.clearDisplay();
  display.setTextColor(WHITE);
  display.setTextSize(1);
  display.setCursor(0, 0);
  display.println("Connecting WiFi...");
  display.display();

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
  } else {
    wifiConnected = false;
    display.println("NO WIFI");
    display.println("AUTO MODE");
  }
  display.display();
  delay(2000);

  // Startup motor test — brief forward pulse to confirm wiring
  goForward(600, 600);
  delay(400);
  stopMotors();

  if (wifiConnected) {
    server.on("/", []() { server.send_P(200, "text/html", PAGE_MAIN); });
    server.on("/mode", []() {
      bool want = (server.arg("v") == "A");
      if (autoMode != want) { autoMode = want; autoState = CRUISING; stopMotors(); }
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
    server.on("/download", []() { server.send(200, "text/csv", logData); });
    server.begin();
  }

  autoMode  = true;
  autoState = CRUISING;
}

void loop() {
  if (wifiConnected) server.handleClient();
  yield();

  unsigned long now = millis();

  // Servo sweep — only during CRUISING and REGULATING
  if (autoState == CRUISING || autoState == REGULATING) {
    if (now - lastServoTime > 20) {
      angle += servoStep;
      if (angle >= 165 || angle <= 15) servoStep = -servoStep;
      angle = constrain(angle, 5, 175);
      myServo.write(angle);
      lastServoTime = now;
    }
  }

  // Ultrasonic ping with filter — needs 3 consecutive 100s to trust "clear"
  if (now - lastPingTime > 80) {
    distRaw = ping();
    if (distRaw == 100) {
      dist100count++;
      if (dist100count >= 3) dist = 100;
    } else {
      dist100count = 0;
      dist = distRaw;
    }
    lastPingTime = now;
  }

  // OLED at 5 Hz
  if (now - lastOledTime > 200) {
    refreshOLED();
    lastOledTime = now;
  }

  if (autoMode) runAutoFSM();

  yield();
}

void runAutoFSM() {
  unsigned long now = millis();

  switch (autoState) {

    case CRUISING:
      goForward(MAX_PWM, MAX_PWM);
      activePWM = MAX_PWM;
      if (dist > 0 && dist < ZONE_EMERGENCY) {
        stopMotors(); myServo.write(90);
        autoState = REVERSING; stateTimer = now;
        logData += String(now/1000) + ",EMERGENCY_REVERSE," + String(dist) + "\n";
        hasNewLog = true;
      } else if (dist < ZONE_SCAN) {
        stopMotors();
        autoState = SCANNING_L; stateTimer = now;
        myServo.write(170);
      } else if (dist < ZONE_REGULATE) {
        autoState = REGULATING;
      }
      break;

    case REGULATING: {
      activePWM = map(dist, ZONE_SCAN, ZONE_REGULATE, MIN_PWM, MAX_PWM);
      activePWM = constrain(activePWM, MIN_PWM, MAX_PWM);
      if (angle > 115)     goForward(activePWM * 0.5, activePWM);
      else if (angle < 65) goForward(activePWM, activePWM * 0.5);
      else                 goForward(activePWM, activePWM);
      if (dist > ZONE_REGULATE)        autoState = CRUISING;
      else if (dist < ZONE_EMERGENCY) { stopMotors(); autoState = REVERSING; stateTimer = now; }
      else if (dist < ZONE_SCAN)      { stopMotors(); autoState = SCANNING_L; stateTimer = now; myServo.write(170); }
      break;
    }

    case SCANNING_L:
      if (now - stateTimer > 600) {
        scanLeft  = ping();
        autoState = SCANNING_R; stateTimer = now;
        myServo.write(10);
      }
      break;

    case SCANNING_R:
      if (now - stateTimer > 600) {
        scanRight = ping();
        autoState = SCANNING_CTR; stateTimer = now;
        myServo.write(90);
        logData += String(now/1000) + ",SCAN,L=" + String(scanLeft) + "|R=" + String(scanRight) + "\n";
        hasNewLog = true;
      }
      break;

    case SCANNING_CTR:
      if (now - stateTimer > 300) {
        if (scanLeft < 20 && scanRight < 20) {
          autoState = REVERSING; stateTimer = now;
        } else if (scanLeft >= scanRight) {
          autoState = TURNING_L; stateTimer = now;
        } else {
          autoState = TURNING_R; stateTimer = now;
        }
      }
      break;

    case REVERSING:
      goBackward(MAX_PWM); activePWM = MAX_PWM;
      if (now - stateTimer > 700) {
        stopMotors();
        autoState  = (scanLeft >= scanRight) ? TURNING_L : TURNING_R;
        stateTimer = now;
      }
      break;

    case TURNING_L:
      pivotLeft(MAX_PWM);
      if (now - stateTimer > 600) {
        stopMotors(); scanLeft = scanRight = 0;
        autoState = CRUISING;
      }
      break;

    case TURNING_R:
      pivotRight(MAX_PWM);
      if (now - stateTimer > 600) {
        stopMotors(); scanLeft = scanRight = 0;
        autoState = CRUISING;
      }
      break;
  }
}

void goForward(int sL, int sR) {
  analogWrite(ENA, (int)(sL * LHS_MULT));
  analogWrite(ENB, (int)(sR * RHS_MULT));
  digitalWrite(IN1, LOW);  digitalWrite(IN2, HIGH);  // left  forward
  digitalWrite(IN3, HIGH); digitalWrite(IN4, LOW);   // right forward (inverted)
}

void goBackward(int s) {
  analogWrite(ENA, (int)(s * LHS_MULT));
  analogWrite(ENB, (int)(s * RHS_MULT));
  digitalWrite(IN1, HIGH); digitalWrite(IN2, LOW);   // left  backward
  digitalWrite(IN3, LOW);  digitalWrite(IN4, HIGH);  // right backward (inverted)
}

void pivotLeft(int s) {
  analogWrite(ENA, (int)(s * LHS_MULT));
  analogWrite(ENB, (int)(s * RHS_MULT));
  digitalWrite(IN1, HIGH); digitalWrite(IN2, LOW);   // left  backward
  digitalWrite(IN3, HIGH); digitalWrite(IN4, LOW);   // right forward (inverted)
}

void pivotRight(int s) {
  analogWrite(ENA, (int)(s * LHS_MULT));
  analogWrite(ENB, (int)(s * RHS_MULT));
  digitalWrite(IN1, LOW);  digitalWrite(IN2, HIGH);  // left  forward
  digitalWrite(IN3, LOW);  digitalWrite(IN4, HIGH);  // right backward (inverted)
}

void stopMotors() {
  analogWrite(ENA, 0); analogWrite(ENB, 0);
  digitalWrite(IN1, LOW); digitalWrite(IN2, LOW);
  digitalWrite(IN3, LOW); digitalWrite(IN4, LOW);
  activePWM = 0;
}

void handleManual(char d) {
  switch (d) {
    case 'F': goForward(MAX_PWM, MAX_PWM); break;
    case 'B': goBackward(MAX_PWM);         break;
    case 'L': pivotLeft(MAX_PWM);          break;
    case 'R': pivotRight(MAX_PWM);         break;
    default:  stopMotors();                break;
  }
}

void refreshOLED() {
  display.clearDisplay();

  display.setTextSize(1);
  display.setCursor(0, 0);
  display.print(autoMode ? "AUTO" : "MANUAL");
  display.setCursor(72, 0);
  display.print("PWM:");
  display.print(map(activePWM, 0, 1023, 0, 100));
  display.print("%");
  display.drawLine(0, 10, 128, 10, WHITE);

  display.setTextSize(2);
  display.setCursor(14, 13);
  display.print(dist);
  display.print(" cm");

  int bar = map(constrain(dist, 0, 100), 0, 100, 0, 128);
  display.fillRect(0, 33, bar, 5, WHITE);
  display.drawRect(0, 33, 128, 5, WHITE);
  display.drawLine(0, 40, 128, 40, WHITE);

  display.setTextSize(1);
  display.setCursor(0, 42);
  display.print("SV:");
  display.print(angle);
  display.print((char)247);

  const char* stateStr = "";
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
  display.setCursor(72, 42);
  display.print(stateStr);
  display.drawLine(0, 52, 128, 52, WHITE);

  display.setCursor(0, 55);
  if (wifiConnected) {
    display.print(WiFi.localIP().toString());
  } else {
    display.print("NO WIFI - AUTO MODE");
  }

  display.display();
}

int ping() {
  digitalWrite(TRIG_PIN, LOW);
  delayMicroseconds(5);
  digitalWrite(TRIG_PIN, HIGH);
  delayMicroseconds(10);
  digitalWrite(TRIG_PIN, LOW);
  long us = pulseIn(ECHO_PIN, HIGH, 30000);
  if (us == 0) return 100;
  int cm = (int)(us * 0.034f / 2.0f);
  return (cm <= 2 || cm > 400) ? 100 : cm;
}
