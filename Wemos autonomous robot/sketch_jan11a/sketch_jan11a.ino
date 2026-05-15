#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>
#include <Servo.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <SPI.h>

// --- FUNCTION PROTOTYPES (Required to fix your compilation error) ---
void stopMotors();
void handleManual(char d);
int ping();
void refreshOLED();
void goForward(int s);
void goLeft(int s);
void goRight(int s);
void saveToLog();
void navigate();

// OLED SPI Config based on your board
#define OLED_DC     D8
#define OLED_CS     D10
#define OLED_RES    D0
Adafruit_SSD1306 display(128, 64, &SPI, OLED_DC, OLED_RES, OLED_CS);

// Pin Assignments
const int trigPin = D9;
const int echoPin = D2;
const int servoPin = D15;
const int ena = D12; const int enb = D14;
const int in1 = D3;  const int in2 = D4;
const int in3 = D5;  const int in4 = D6;

// Variables
Servo myServo;
ESP8266WebServer server(80);
bool autoMode = true;
int dist = 0;
int angle = 90;
int maxSpeedSetting = 850; 
int activePWM = 0;
String logData = "Uptime_Sec,Angle,Distance_CM\n";

const char PAGE_MAIN[] PROGMEM = R"=====(
<!DOCTYPE html><html><head><title>AI Car</title><meta name="viewport" content="width=device-width, initial-scale=1">
<script src="https://cdnjs.cloudflare.com/ajax/libs/nipplejs/0.7.3/nipplejs.min.js"></script>
<style>
  body { font-family: sans-serif; text-align: center; background: #111; color: #0f0; margin: 0; padding: 20px; }
  #joy { height: 200px; width: 200px; margin: 20px auto; background: #222; border-radius: 50%; border: 3px solid #0f0; }
  .btn { padding: 15px; margin: 5px; width: 45%; border-radius: 10px; border: 1px solid #0f0; background: transparent; color: #0f0; font-weight: bold; cursor: pointer; }
  input[type=range] { width: 90%; margin: 20px 0; }
</style></head><body>
  <h1>AI EXPLORER</h1>
  <button class="btn" onclick="fetch('/mode?v=A')">AUTO MODE</button>
  <button class="btn" onclick="fetch('/mode?v=M')">MANUAL MODE</button>
  <br>MAX SPEED: <input type="range" min="450" max="1023" value="850" onchange="fetch('/speed?v='+this.value)">
  <div id="joy"></div>
  <button class="btn" style="width:90%" onclick="window.location.href='/download'">DOWNLOAD LOGS (.CSV)</button>
  <script>
    var manager = nipplejs.create({zone: document.getElementById('joy'), mode: 'static', position: {left: '50%', top: '50%'}, color: 'lime'});
    manager.on('move', (e, d) => { if(d.direction) fetch('/move?d=' + d.direction.angle[0].toUpperCase()); });
    manager.on('end', () => fetch('/move?d=S'));
  </script></body></html>
)=====";

// --- MOTOR FUNCTIONS ---
void stopMotors() {
  analogWrite(ena, 0); analogWrite(enb, 0);
  digitalWrite(in1, LOW); digitalWrite(in2, LOW);
  digitalWrite(in3, LOW); digitalWrite(in4, LOW);
}

void goForward(int s) {
  analogWrite(ena, s); analogWrite(enb, s);
  digitalWrite(in1, HIGH); digitalWrite(in2, LOW);
  digitalWrite(in3, HIGH); digitalWrite(in4, LOW);
}

void goLeft(int s) {
  analogWrite(ena, s); analogWrite(enb, s);
  digitalWrite(in1, LOW); digitalWrite(in2, HIGH);
  digitalWrite(in3, HIGH); digitalWrite(in4, LOW);
}

void goRight(int s) {
  analogWrite(ena, s); analogWrite(enb, s);
  digitalWrite(in1, HIGH); digitalWrite(in2, LOW);
  digitalWrite(in3, LOW); digitalWrite(in4, HIGH);
}

void handleManual(char d) {
  activePWM = maxSpeedSetting;
  if (d == 'F') goForward(activePWM);
  else if (d == 'B') { 
    analogWrite(ena, activePWM); analogWrite(enb, activePWM);
    digitalWrite(in1, LOW); digitalWrite(in2, HIGH); digitalWrite(in3, LOW); digitalWrite(in4, HIGH); 
  }
  else if (d == 'L') goLeft(activePWM);
  else if (d == 'R') goRight(activePWM);
  else { stopMotors(); activePWM = 0; }
}

// --- NAVIGATION & LOGGING ---
int ping() {
  digitalWrite(trigPin, LOW); delayMicroseconds(2);
  digitalWrite(trigPin, HIGH); delayMicroseconds(10);
  digitalWrite(trigPin, LOW);
  long dur = pulseIn(echoPin, HIGH, 25000);
  int d = dur * 0.034 / 2;
  return (d == 0) ? 50 : d; 
}

void saveToLog() {
  logData += String(millis()/1000) + "," + String(angle) + "," + String(dist) + "\n";
}

void navigate() {
  angle = 45; myServo.write(angle); delay(600);
  int r = ping();
  angle = 135; myServo.write(angle); delay(600);
  int l = ping();
  angle = 90; myServo.write(angle); delay(200);
  if (r > l) goRight(maxSpeedSetting); else goLeft(maxSpeedSetting);
  delay(500);
  stopMotors();
}

void refreshOLED() {
  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(WHITE);
  display.setCursor(0,0);
  display.print(autoMode ? "MODE: AUTO" : "MODE: MANUAL");
  display.setCursor(85,0); display.print("P:"); display.print(activePWM);
  display.drawLine(0, 10, 128, 10, WHITE);
  display.setTextSize(2);
  display.setCursor(25, 22);
  display.print(dist); display.print(" cm");
  int bar = map(constrain(dist, 0, 50), 0, 50, 0, 128);
  display.fillRect(0, 45, bar, 6, WHITE);
  display.setTextSize(1);
  display.setCursor(0, 56);
  display.print("Servo: "); display.print(angle); display.print(" deg");
  display.display();
}

// --- SETUP & LOOP ---
void setup() {
  pinMode(trigPin, OUTPUT); pinMode(echoPin, INPUT);
  pinMode(ena, OUTPUT); pinMode(enb, OUTPUT);
  pinMode(in1, OUTPUT); pinMode(in2, OUTPUT);
  pinMode(in3, OUTPUT); pinMode(in4, OUTPUT);

  myServo.attach(servoPin);
  myServo.write(90);

  if(!display.begin(SSD1306_SWITCHCAPVCC)) { for(;;); }
  display.clearDisplay();
  display.display();

  WiFi.softAP("AI_Wemos_Car", "12345678");
  
  server.on("/", []() { server.send(200, "text/html", PAGE_MAIN); });
  server.on("/mode", []() { autoMode = (server.arg("v") == "A"); stopMotors(); server.send(200); });
  server.on("/speed", []() { maxSpeedSetting = server.arg("v").toInt(); server.send(200); });
  server.on("/move", []() { if(!autoMode) handleManual(server.arg("d")[0]); server.send(200); });
  server.on("/download", []() { server.send(200, "text/csv", logData); });
  server.begin();
}

void loop() {
  server.handleClient();
  dist = ping();
  refreshOLED();

  if (autoMode) {
    if (dist > 30 || dist == 0) {
      activePWM = maxSpeedSetting;
      goForward(activePWM);
    } 
    else if (dist <= 30 && dist > 10) {
      activePWM = map(dist, 10, 30, 450, maxSpeedSetting); 
      goForward(activePWM);
    } 
    else {
      activePWM = 0;
      stopMotors();
      saveToLog();
      navigate();
    }
  }
}
