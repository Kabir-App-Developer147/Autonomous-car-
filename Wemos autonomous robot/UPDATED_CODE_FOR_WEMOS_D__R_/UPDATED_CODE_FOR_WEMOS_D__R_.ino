#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>
#include <Servo.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <SPI.h>

/* --- CONFIGURATION --- */
const char* ssid     = "YOUR_WIFI_NAME";
const char* password = "YOUR_WIFI_PASSWORD";

// SPEED MULTIPLIERS (As requested)
const float LHS_MULT = 0.70; 
const float RHS_MULT = 0.50; 

/* --- FUNCTION PROTOTYPES --- */
void stopMotors();
void goForward(int s);
void goBackward(int s);
void goLeft(int s);
void goRight(int s);
void handleManual(char d);
void refreshOLED();
int ping();
void scanAndDecide();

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
bool isWiFiConnected = false;
int dist = 100, angle = 90, maxSpeedSetting = 1023, activePWM = 0;
String logData = "Timestamp,Angle,Distance\n";
bool hasNewLog = false;
unsigned long lastServoTime = 0, lastPingTime = 0;
int servoStep = 2; 

/* --- WEBSITE --- */
const char PAGE_MAIN[] PROGMEM = R"=====(
<!DOCTYPE html><html><head><title>AI Explorer</title>
<meta name="viewport" content="width=device-width, initial-scale=1, maximum-scale=1, user-scalable=no">
<style>
    body { font-family: sans-serif; background: #f4f4f4; color: #333; margin: 0; padding: 10px; text-align: center; }
    .container { max-width: 400px; margin: auto; background: white; padding: 15px; border-radius: 12px; box-shadow: 0 4px 10px rgba(0,0,0,0.1); }
    canvas { background: #fff; border-bottom: 2px solid #333; width: 100%; height: auto; }
    .btn { padding: 12px 20px; border: none; background: #333; color: white; border-radius: 6px; font-weight: bold; cursor: pointer; margin: 5px; }
    .d-pad { display: grid; grid-template-columns: repeat(3, 1fr); gap: 10px; width: 180px; margin: 20px auto; }
    .joy-btn { width: 50px; height: 50px; background: #ddd; border-radius: 8px; display: flex; align-items: center; justify-content: center; font-size: 20px; user-select: none; touch-action: none; }
    .joy-btn:active { background: #333; color: white; }
    table { width: 100%; border-collapse: collapse; font-size: 12px; margin-top: 15px; }
    th, td { border: 1px solid #ddd; padding: 6px; }
</style></head><body>
    <div class="container">
        <h2>AI COMMAND CENTER</h2>
        <canvas id="radar" width="280" height="140"></canvas>
        <button class="btn" onclick="fetch('/mode?v=A')">AUTO</button>
        <button class="btn" onclick="fetch('/mode?v=M')">MANUAL</button>
        <div class="d-pad">
            <div></div><div class="joy-btn" onmousedown="s('F')" ontouchstart="s('F')" onmouseup="s('S')" ontouchend="s('S')">▲</div><div></div>
            <div class="joy-btn" onmousedown="s('L')" ontouchstart="s('L')" onmouseup="s('S')" ontouchend="s('S')">◀</div>
            <div class="joy-btn" onmousedown="s('B')" ontouchstart="s('B')" onmouseup="s('S')" ontouchend="s('S')">▼</div>
            <div class="joy-btn" onmousedown="s('R')" ontouchstart="s('R')" onmouseup="s('S')" ontouchend="s('S')">▶</div>
        </div>
        <div style="height: 120px; overflow-y: scroll;"><table id="lT"><thead><tr><th>Time</th><th>Deg</th><th>Dist</th></tr></thead><tbody></tbody></table></div>
        <button class="btn" style="width:100%; margin-top:10px;" onclick="window.location.href='/download'">DOWNLOAD CSV</button>
    </div>
<script>
    const ctx = document.getElementById('radar').getContext('2d');
    function s(d) { fetch('/move?d=' + d); }
    setInterval(() => {
        fetch('/status').then(r => r.json()).then(d => {
            drawRadar(d.angle, d.dist);
            if(d.newLog == "YES") {
                let row = `<tr><td>${new Date().toLocaleTimeString()}</td><td>${d.angle}</td><td>${d.dist}cm</td></tr>`;
                document.getElementById('lT').getElementsByTagName('tbody')[0].insertRow(0).innerHTML = row;
            }
        });
    }, 150);
    function drawRadar(a, d) {
        ctx.clearRect(0,0,280,140); ctx.strokeStyle = '#333'; ctx.lineWidth = 2;
        ctx.beginPath(); ctx.arc(140, 140, 130, Math.PI, 0); ctx.stroke();
        let rad = Math.PI - (a * Math.PI / 180);
        ctx.beginPath(); ctx.moveTo(140,140); ctx.lineTo(140+130*Math.cos(rad), 140-130*Math.sin(rad)); ctx.stroke();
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
  display.setTextSize(1);
  display.setCursor(0,0);
  display.println("Connecting WiFi...");
  display.display();

  WiFi.begin(ssid, password);
  unsigned long startAttemptTime = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - startAttemptTime < 5000) {
    delay(500); display.print("."); display.display();
  }

  display.clearDisplay();
  display.setCursor(0,0);
  if (WiFi.status() == WL_CONNECTED) {
    display.println("CONNECTED!"); display.println(WiFi.localIP());
    isWiFiConnected = true;
  } else {
    display.println("OFFLINE MODE");
    isWiFiConnected = false;
  }
  display.display();
  delay(2000);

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
}

void loop() {
  if (isWiFiConnected) server.handleClient();
  unsigned long now = millis();

  if (now - lastServoTime > 25) { 
    angle += servoStep;
    if (angle >= 170 || angle <= 10) servoStep *= -1;
    myServo.write(angle);
    lastServoTime = now;
  }

  if (now - lastPingTime > 80) {
    dist = ping();
    refreshOLED();
    lastPingTime = now;
  }

  if (autoMode) {
    if (dist < 7 && dist > 0) {
      stopMotors();
      goBackward(1023); // Full power reverse for emergency
      delay(600);
      stopMotors();
    }
    else if (dist > 40 || dist == 0) {
      activePWM = maxSpeedSetting;
      goForward(activePWM);
    } 
    else if (dist <= 40 && dist > 15) {
      // SLOWDOWN logic: we map within the motor's functional range
      activePWM = map(dist, 15, 40, 500, 750); 
      goForward(activePWM);
    } 
    else {
      scanAndDecide();
    }
  }
}

void scanAndDecide() {
  stopMotors();
  activePWM = 0;
  refreshOLED();
  angle = 175; myServo.write(angle); delay(600);
  int leftD = ping();
  angle = 5; myServo.write(angle); delay(600);
  int rightD = ping();
  angle = 90; myServo.write(angle); delay(200);

  logData += String(millis()/1000) + ",SCAN," + String(leftD) + "|" + String(rightD) + "\n";
  hasNewLog = true;

  if (leftD < 40 && rightD < 40) {
    goRight(maxSpeedSetting); delay(1100); 
  } 
  else if (leftD > rightD) {
    goLeft(maxSpeedSetting); delay(500);
  } 
  else {
    goRight(maxSpeedSetting); delay(500);
  }
  stopMotors();
}

/* --- MOTOR LOGIC WITH MULTIPLIERS --- */
void goForward(int s) {
  analogWrite(ena, s * LHS_MULT); 
  analogWrite(enb, s * RHS_MULT);
  digitalWrite(in1, LOW);  digitalWrite(in2, HIGH); 
  digitalWrite(in3, LOW);  digitalWrite(in4, HIGH); 
}

void goBackward(int s) {
  analogWrite(ena, s * LHS_MULT); 
  analogWrite(enb, s * RHS_MULT);
  digitalWrite(in1, HIGH); digitalWrite(in2, LOW);
  digitalWrite(in3, HIGH); digitalWrite(in4, LOW);
}

void goLeft(int s) {
  analogWrite(ena, s * LHS_MULT); 
  analogWrite(enb, s * RHS_MULT);
  digitalWrite(in1, HIGH); digitalWrite(in2, LOW);
  digitalWrite(in3, LOW);  digitalWrite(in4, HIGH);
}

void goRight(int s) {
  analogWrite(ena, s * LHS_MULT); 
  analogWrite(enb, s * RHS_MULT);
  digitalWrite(in1, LOW);  digitalWrite(in2, HIGH);
  digitalWrite(in3, HIGH); digitalWrite(in4, LOW);
}

void stopMotors() {
  analogWrite(ena, 0); analogWrite(enb, 0);
  digitalWrite(in1, LOW); digitalWrite(in2, LOW);
  digitalWrite(in3, LOW); digitalWrite(in4, LOW);
}

void handleManual(char d) {
  if (d == 'F') goForward(maxSpeedSetting);
  else if (d == 'B') goBackward(maxSpeedSetting);
  else if (d == 'L') goLeft(maxSpeedSetting);
  else if (d == 'R') goRight(maxSpeedSetting);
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
  return (d == 0) ? 100 : d;
}
