#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>
#include <Servo.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <SPI.h>

/* --- WIFI CONFIG --- */
const char* ssid     = "Airtel_INDIA";
const char* password = "444455555";

// LHS 0.7 / RHS 0.5 Balance
const float LHS_MULT = 0.70;
const float RHS_MULT = 0.50;

/* --- FUNCTION PROTOTYPES --- */
void stopMotors();
void goForward(int sL, int sR);
void goBackward(int s);
void goLeft(int s);
void goRight(int s);
void handleManual(char d);
void refreshOLED();
int ping();

/* --- PINOUT (UNCHANGED) --- */
#define OLED_DC     D8
#define OLED_CS     D10
#define OLED_RES    D0
Adafruit_SSD1306 display(128, 64, &SPI, OLED_DC, OLED_RES, OLED_CS);

const int trigPin = D9, echoPin = D2, servoPin = D15;
const int ena = D12, enb = D14, in1 = D3, in2 = D4, in3 = D5, in4 = D6;

/* --- GLOBALS --- */
Servo myServo;
ESP8266WebServer server(80);

bool autoMode = true;
bool wifiConnected = false;
int dist = 100, angle = 90, activePWM = 0;
String logData = "Timestamp,Angle,Distance\n";
bool hasNewLog = false;
unsigned long lastServoTime = 0, lastPingTime = 0, lastOledTime = 0;
int servoStep = 3;

/* --- NON-BLOCKING FSM --- */
enum AutoState { CRUISING, SWERVING, SCANNING_L, SCANNING_R, SCANNING_CTR,
                 REVERSING, TURNING_L, TURNING_R };
AutoState autoState = CRUISING;
unsigned long stateTimer = 0;
int scanLeft = 0, scanRight = 0;

/* --- WEBSITE (FIXED: pointer events work on mouse + touch) --- */
const char PAGE_MAIN[] PROGMEM = R"=====(
<!DOCTYPE html><html><head><title>ROBOT HUD</title>
<meta name="viewport" content="width=device-width, initial-scale=1, maximum-scale=1, user-scalable=no">
<style>
    body { font-family: sans-serif; background: #f4f4f4; text-align: center; margin: 0; padding: 10px; }
    .card { background: white; padding: 15px; border-radius: 12px; box-shadow: 0 4px 10px rgba(0,0,0,0.1); max-width: 400px; margin: auto; }
    canvas { background: #fff; border-bottom: 2px solid #333; width: 100%; height: auto; }
    .btn { padding: 12px 20px; border: none; background: #333; color: white; border-radius: 6px; cursor: pointer; margin: 5px; font-weight: bold; }
    .d-pad { display: grid; grid-template-columns: repeat(3, 1fr); gap: 10px; width: 180px; margin: 20px auto; }
    .j-btn { width: 55px; height: 55px; background: #ddd; border-radius: 8px; display: flex; align-items: center; justify-content: center; font-size: 24px; user-select: none; touch-action: none; cursor: pointer; }
    .j-btn.active { background: #333; color: white; }
</style></head><body>
    <div class="card">
        <h3>AI COMMAND CENTER</h3>
        <canvas id="radar" width="280" height="140"></canvas>
        <button class="btn" onclick="fetch('/mode?v=A')">AUTO</button>
        <button class="btn" onclick="fetch('/mode?v=M')">MANUAL</button>
        <div class="d-pad">
            <div></div>
            <div class="j-btn" id="bF">▲</div>
            <div></div>
            <div class="j-btn" id="bL">◀</div>
            <div class="j-btn" id="bS">■</div>
            <div class="j-btn" id="bR">▶</div>
            <div></div>
            <div class="j-btn" id="bB">▼</div>
            <div></div>
        </div>
        <button class="btn" style="width:100%" onclick="window.location.href='/download'">DOWNLOAD LOGS</button>
    </div>
<script>
    const ctx = document.getElementById('radar').getContext('2d');
    function mv(d) { fetch('/move?d=' + d); }
    function bind(id, dir) {
        const el = document.getElementById(id);
        el.addEventListener('pointerdown', e => { e.preventDefault(); el.classList.add('active'); mv(dir); });
        el.addEventListener('pointerup',   e => { e.preventDefault(); el.classList.remove('active'); mv('S'); });
        el.addEventListener('pointerleave',e => { e.preventDefault(); el.classList.remove('active'); mv('S'); });
    }
    bind('bF','F'); bind('bB','B'); bind('bL','L'); bind('bR','R'); bind('bS','S');
    setInterval(() => {
        fetch('/status').then(r => r.json()).then(d => { drawRadar(d.angle, d.dist); });
    }, 200);
    function drawRadar(a, d) {
        ctx.clearRect(0,0,280,140); ctx.strokeStyle = '#333';
        ctx.beginPath(); ctx.arc(140, 140, 130, Math.PI, 0); ctx.stroke();
        let rad = Math.PI - (a * Math.PI / 180);
        ctx.beginPath(); ctx.moveTo(140,140); ctx.lineTo(140+130*Math.cos(rad), 140-130*Math.sin(rad)); ctx.stroke();
        if(d < 50) { ctx.fillStyle = 'red'; ctx.beginPath(); ctx.arc(140+(d*2.5)*Math.cos(rad), 140-(d*2.5)*Math.sin(rad), 6, 0, 7); ctx.fill(); }
    }
</script></body></html>
)=====";

void setup() {
  analogWriteRange(1023);
  pinMode(trigPin, OUTPUT); pinMode(echoPin, INPUT);
  pinMode(ena, OUTPUT); pinMode(enb, OUTPUT);
  pinMode(in1, OUTPUT); pinMode(in2, OUTPUT);
  pinMode(in3, OUTPUT); pinMode(in4, OUTPUT);

  myServo.attach(servoPin);
  myServo.write(90);

  display.begin(SSD1306_SWITCHCAPVCC);
  display.clearDisplay();
  display.setTextColor(WHITE);
  display.setCursor(0,0);
  display.println("Connecting WiFi...");
  display.println(ssid);
  display.display();

  WiFi.begin(ssid, password);
  unsigned long startAttemptTime = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - startAttemptTime < 10000) {
    delay(500); display.print("."); display.display(); yield();
  }

  display.clearDisplay();
  if (WiFi.status() == WL_CONNECTED) {
    display.println("CONNECTED!");
    display.println(WiFi.localIP());
    wifiConnected = true;
    server.on("/", []() { server.send_P(200, "text/html", PAGE_MAIN); });
    server.on("/mode", []() {
      autoMode = (server.arg("v") == "A");
      autoState = CRUISING;
      stopMotors();
      server.send(200, "text/plain", "OK");
    });
    server.on("/status", []() {
      String json = "{\"dist\":" + String(dist) + ",\"angle\":" + String(angle) + ",\"newLog\":\"" + (hasNewLog?"YES":"NO") + "\"}";
      server.send(200, "application/json", json);
      hasNewLog = false;
    });
    server.on("/move", []() {
      // FIX: safe arg parsing — no crash on empty arg
      if (!autoMode) {
        String arg = server.arg("d");
        if (arg.length() > 0) handleManual(arg[0]);
      }
      server.send(200, "text/plain", "OK");
    });
    server.on("/download", []() { server.send(200, "text/csv", logData); });
    server.begin();
  } else {
    display.println("WIFI FAILED");
    display.println("AUTO MODE");
    wifiConnected = false;
  }
  display.display();
  delay(2000);
  autoMode = true;
  autoState = CRUISING;
}

void loop() {
  if (wifiConnected) server.handleClient();
  yield();

  unsigned long now = millis();

  // 1. Servo sweep — only while moving forward
  if (autoState == CRUISING || autoState == SWERVING) {
    if (now - lastServoTime > 20) {
      angle += servoStep;
      if (angle >= 170 || angle <= 10) servoStep *= -1;
      myServo.write(angle);
      lastServoTime = now;
    }
  }

  // 2. Ping
  if (now - lastPingTime > 60) {
    dist = ping();
    lastPingTime = now;
  }

  // 3. OLED at 5Hz
  if (now - lastOledTime > 200) {
    refreshOLED();
    lastOledTime = now;
  }

  // 4. Autonomous FSM — no blocking delays, no while loops
  if (autoMode) {
    switch (autoState) {

      case CRUISING:
        goForward(823, 823);
        activePWM = 1023;
        if (dist > 0 && dist <= 10) {
          stopMotors(); myServo.write(90);
          autoState = REVERSING; stateTimer = now;
        } else if (dist > 10 && dist <= 25) {
          stopMotors(); myServo.write(175);
          autoState = SCANNING_L; stateTimer = now;
        } else if (dist > 15 && dist <= 40) {
          autoState = SWERVING;
        }
        break;

      case SWERVING: {
        int speed = map(dist, 10, 40, 600, 1000);
        if (angle > 115)     goForward(speed * 0.6, speed);
        else if (angle < 65) goForward(speed, speed * 0.6);
        else                 goForward(speed, speed);
        activePWM = speed;
        if (dist > 40)       { autoState = CRUISING; }
        else if (dist <= 10) { stopMotors(); myServo.write(90); autoState = REVERSING; stateTimer = now; }
        else if (dist <= 25) { stopMotors(); myServo.write(175); autoState = SCANNING_L; stateTimer = now; }
        break;
      }

      case SCANNING_L:
        if (now - stateTimer > 600) {
          scanLeft = ping();
          myServo.write(5);
          autoState = SCANNING_R; stateTimer = now;
        }
        break;

      case SCANNING_R:
        if (now - stateTimer > 600) {
          scanRight = ping();
          myServo.write(90);
          autoState = SCANNING_CTR; stateTimer = now;
          logData += String(now/1000) + "," + String(angle) + "," + String(dist) + "\n";
          hasNewLog = true;
        }
        break;

      case SCANNING_CTR:
        if (now - stateTimer > 200) {
          if (scanLeft < 35 && scanRight < 35) {
            autoState = REVERSING; stateTimer = now;
          } else if (scanLeft > scanRight) {
            autoState = TURNING_L; stateTimer = now;
          } else {
            autoState = TURNING_R; stateTimer = now;
          }
        }
        break;

      case REVERSING:
        goBackward(1023); activePWM = 1023;
        if (now - stateTimer > 800) {
          stopMotors();
          autoState = (scanLeft > scanRight) ? TURNING_L : TURNING_R;
          stateTimer = now;
        }
        break;

      case TURNING_L:
        goLeft(1023);
        if (now - stateTimer > 600) {
          stopMotors(); scanLeft = scanRight = 0;
          autoState = CRUISING;
        }
        break;

      case TURNING_R:
        goRight(1023);
        if (now - stateTimer > 600) {
          stopMotors(); scanLeft = scanRight = 0;
          autoState = CRUISING;
        }
        break;
    }
  }

  yield();
}

/* --- MOTOR LOGIC (UNCHANGED) --- */
void goForward(int sL, int sR) {
  analogWrite(ena, sL * LHS_MULT); analogWrite(enb, sR * RHS_MULT);
  digitalWrite(in1, LOW);  digitalWrite(in2, HIGH);
  digitalWrite(in3, LOW);  digitalWrite(in4, HIGH);
}
void goBackward(int s) {
  analogWrite(ena, s * LHS_MULT); analogWrite(enb, s * RHS_MULT);
  digitalWrite(in1, HIGH); digitalWrite(in2, LOW);
  digitalWrite(in3, HIGH); digitalWrite(in4, LOW);
}
void goLeft(int s) {
  analogWrite(ena, s * LHS_MULT); analogWrite(enb, s * RHS_MULT);
  digitalWrite(in1, HIGH); digitalWrite(in2, LOW);
  digitalWrite(in3, LOW);  digitalWrite(in4, HIGH);
}
void goRight(int s) {
  analogWrite(ena, s * LHS_MULT); analogWrite(enb, s * RHS_MULT);
  digitalWrite(in1, LOW);  digitalWrite(in2, HIGH);
  digitalWrite(in3, HIGH); digitalWrite(in4, LOW);
}
void stopMotors() {
  analogWrite(ena, 0); analogWrite(enb, 0);
  digitalWrite(in1, LOW); digitalWrite(in2, LOW);
  digitalWrite(in3, LOW); digitalWrite(in4, LOW);
  activePWM = 0;
}

void handleManual(char d) {
  if      (d == 'F') goForward(1023, 1023);
  else if (d == 'B') goBackward(1023);
  else if (d == 'L') goLeft(1023);
  else if (d == 'R') goRight(1023);
  else               stopMotors();
}

void refreshOLED() {
  display.clearDisplay();
  display.setTextSize(1);
  display.setCursor(0,0);
  display.print(autoMode ? "MODE: AUTO" : "MODE: MANUAL");
  display.setCursor(85,0); display.print(dist); display.print("cm");
  display.drawLine(0, 10, 128, 10, WHITE);
  display.setTextSize(2);
  display.setCursor(20, 22);
  display.print(dist); display.print(" cm");
  int bar = map(constrain(dist, 0, 50), 0, 50, 0, 128);
  display.fillRect(0, 45, bar, 6, WHITE);
  display.setTextSize(1);
  display.setCursor(0, 56);
  display.print("Servo: "); display.print(angle);
  display.display();
}

int ping() {
  digitalWrite(trigPin, LOW); delayMicroseconds(2);
  digitalWrite(trigPin, HIGH); delayMicroseconds(10);
  digitalWrite(trigPin, LOW);
  long dur = pulseIn(echoPin, HIGH, 30000);
  int d = dur * 0.034 / 2;
  return (d <= 0) ? 100 : d;
}
