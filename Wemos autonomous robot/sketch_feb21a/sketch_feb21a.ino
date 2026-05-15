#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>
#include <Servo.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <SPI.h>

/* --- WIFI CONFIG --- */
const char* ssid     = "Airtel_India_5G";
const char* password = "password123";

// Speed Multipliers to fix the RHS drift seen in video
const float LHS_MULT = 0.50; 
const float RHS_MULT = 0.10; 
const int MIN_POWER  = 450; // Minimum to keep motors from humming

/* --- PINOUT --- */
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
bool wifiEnabled = false;
int dist = 100, angle = 90, activePWM = 0;
String logData = "Timestamp,Angle,Distance\n";
bool hasNewLog = false;
unsigned long lastServoTime = 0, lastPingTime = 0;
int servoStep = 4; // Faster sweep to prevent crashes

/* --- WEB DASHBOARD --- */
const char PAGE_MAIN[] PROGMEM = R"=====(
<!DOCTYPE html><html><head><title>AI Explorer</title>
<meta name="viewport" content="width=device-width, initial-scale=1, maximum-scale=1, user-scalable=no">
<style>
    body { font-family: sans-serif; background: #f4f4f4; text-align: center; padding: 10px; margin: 0; }
    .card { background: white; padding: 15px; border-radius: 12px; box-shadow: 0 4px 10px rgba(0,0,0,0.1); max-width: 400px; margin: auto; }
    canvas { background: #fff; border-bottom: 2px solid #333; width: 100%; height: auto; }
    .btn { padding: 12px 20px; border: none; background: #333; color: white; border-radius: 6px; cursor: pointer; margin: 5px; font-weight: bold; }
    .joy-grid { display: grid; grid-template-columns: repeat(3, 1fr); gap: 10px; width: 150px; margin: 15px auto; }
    .j-btn { background: #ddd; padding: 15px; border-radius: 8px; font-size: 20px; user-select: none; touch-action: none; }
    .j-btn:active { background: #333; color: white; }
</style></head><body>
    <div class="card">
        <h2>AI RADAR COMMAND</h2>
        <canvas id="radar" width="280" height="140"></canvas>
        <div id="info">Ready</div>
        <button class="btn" onclick="fetch('/mode?v=A')">AUTO</button>
        <button class="btn" onclick="fetch('/mode?v=M')">MANUAL</button>
        <div class="joy-grid">
            <div></div><div class="j-btn" ontouchstart="s('F')" ontouchend="s('S')">▲</div><div></div>
            <div class="j-btn" ontouchstart="s('L')" ontouchend="s('S')">◀</div>
            <div class="j-btn" ontouchstart="s('B')" ontouchend="s('S')">▼</div>
            <div class="j-btn" ontouchstart="s('R')" ontouchend="s('S')">▶</div>
        </div>
        <button class="btn" style="width:100%" onclick="window.location.href='/download'">DOWNLOAD CSV</button>
    </div>
<script>
    const ctx = document.getElementById('radar').getContext('2d');
    function s(d) { fetch('/move?d=' + d); }
    setInterval(() => {
        fetch('/status').then(r => r.json()).then(d => {
            document.getElementById('info').innerHTML = d.dist + "cm | " + d.angle + " deg";
            drawRadar(d.angle, d.dist);
        });
    }, 150);
    function drawRadar(a, d) {
        ctx.clearRect(0,0,280,140); ctx.strokeStyle = '#333';
        ctx.beginPath(); ctx.arc(140, 140, 130, Math.PI, 0); ctx.stroke();
        let r = Math.PI - (a * Math.PI / 180);
        ctx.beginPath(); ctx.moveTo(140,140); ctx.lineTo(140+130*Math.cos(r), 140-130*Math.sin(r)); ctx.stroke();
    }
</script></body></html>
)=====";

/* --- FUNCTION PROTOTYPES --- */
void stopMotors();
void goForward(int sL, int sR);
void goBackward(int s);
void goLeft(int s);
void goRight(int s);
void handleManual(char d);
void refreshOLED();
int ping();
void scanAndDecide();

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
  display.display();

  WiFi.begin(ssid, password);
  unsigned long startT = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - startT < 10000) { delay(500); display.print("."); display.display(); }

  display.clearDisplay();
  display.setCursor(0,0);
  if (WiFi.status() == WL_CONNECTED) {
    display.println("CONNECTED!"); display.println(WiFi.localIP());
    wifiEnabled = true;
    server.on("/", []() { server.send(200, "text/html", PAGE_MAIN); });
    server.on("/mode", []() { autoMode = (server.arg("v") == "A"); stopMotors(); server.send(200); });
    server.on("/status", []() {
      String json = "{\"dist\":" + String(dist) + ",\"angle\":" + String(angle) + ",\"newLog\":\"" + (hasNewLog?"YES":"NO") + "\"}";
      server.send(200, "application/json", json);
      hasNewLog = false;
    });
    server.on("/move", []() { if(!autoMode) handleManual(server.arg("d")[0]); server.send(200); });
    server.on("/download", []() { server.send(200, "text/csv", logData); });
    server.begin();
  } else {
    display.println("WIFI FAILED"); display.println("OFFLINE MODE");
    wifiEnabled = false;
  }
  display.display();
  delay(2000);
  autoMode = true; 
}

void loop() {
  if (wifiEnabled) server.handleClient();
  unsigned long now = millis();

  // 1. Servo Sweep
  if (now - lastServoTime > 20) { 
    angle += servoStep;
    if (angle >= 170 || angle <= 10) servoStep *= -1;
    myServo.write(angle);
    lastServoTime = now;
  }

  // 2. High Speed Ping
  if (now - lastPingTime > 60) {
    dist = ping();
    refreshOLED();
    lastPingTime = now;
  }

  // 3. AUTONOMOUS LOGIC
  if (autoMode) {
    // IMPACT/EMERGENCY: Too close (The "Freeze" fix)
    if (dist > 0 && dist <= 10) {
      stopMotors();
      myServo.write(90); 
      delay(300);
      // Reverse straight back until 50cm is clear
      while (ping() < 50 && ping() > 0) {
        goBackward(1023); 
        delay(50);
        yield();
      }
      stopMotors();
      scanAndDecide();
    }
    // DECISION ZONE: 10cm - 25cm
    else if (dist > 10 && dist < 25) {
      scanAndDecide();
    }
    // VECTORING ZONE: 25cm - 40cm (Swerve while driving)
    else if (dist >= 25 && dist <= 40) {
      int dynamicPWM = map(dist, 25, 40, MIN_POWER, 850);
      if (angle > 110) goRight(dynamicPWM); // Object on left, nudge right
      else if (angle < 70) goLeft(dynamicPWM); // Object on right, nudge left
      else goForward(dynamicPWM, dynamicPWM);
    }
    // CLEAR PATH
    else {
      activePWM = 1023;
      goForward(activePWM, activePWM);
    }
  }
}

void scanAndDecide() {
  stopMotors();
  angle = 175; myServo.write(angle); delay(600);
  int leftD = ping();
  angle = 5; myServo.write(angle); delay(600);
  int rightD = ping();
  angle = 90; myServo.write(angle); delay(200);

  logData += String(millis()/1000) + ",SCAN," + String(leftD) + "|" + String(rightD) + "\n";
  hasNewLog = true;

  if (leftD < 35 && rightD < 35) {
    goBackward(1023); delay(800); // Dead end
    goRight(1023); delay(1000); 
  } else if (leftD > rightD) {
    goLeft(1023); delay(600);
  } else {
    goRight(1023); delay(600);
  }
  stopMotors();
}

/* --- MOTOR LOGIC --- */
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
}

void handleManual(char d) {
  if (d == 'F') goForward(1023, 1023);
  else if (d == 'B') goBackward(1023);
  else if (d == 'L') goLeft(1023);
  else if (d == 'R') goRight(1023);
  else stopMotors();
}

void refreshOLED() {
  display.clearDisplay();
  display.setTextSize(1);
  display.setCursor(0,0);
  display.print(autoMode ? "AUTO" : "MANUAL");
  display.setCursor(85,0); display.print("P:"); display.print(map(activePWM, 0, 1023, 0, 100));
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
  long dur = pulseIn(echoPin, HIGH, 25000);
  int d = dur * 0.034 / 2;
  // Video Fix: Treat 0 as "Collision imminent"
  return (d <= 0) ? 1 : d; 
}
