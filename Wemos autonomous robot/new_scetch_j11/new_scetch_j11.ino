#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>
#include <Servo.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <SPI.h>

/* --- WIFI CONFIG --- */
const char* ssid     = "Airtel_INDIA_5G";
const char* password = "444455555";

/* --- FUNCTION PROTOTYPES --- */
void stopMotors();
void goForward(int s);
void goBackward(int s);
void goLeft(int s);
void goRight(int s);
void handleManual(char d);
void refreshOLED();
int ping();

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
int dist = 100, angle = 90, maxSpeedSetting = 850, activePWM = 0;
String logData = "Timestamp,Angle,Distance\n";
bool hasNewLog = false;
unsigned long lastServoTime = 0, lastPingTime = 0;
int servoStep = 1;
int logCount = 0;
const int MAX_LOG_ENTRIES = 50; // Prevent memory overflow

// Non-blocking autonomous mode variables
unsigned long obstacleDetectedTime = 0;
enum AutoState { AUTO_FORWARD, AUTO_BACKING, AUTO_TURNING, AUTO_RESUMING };
AutoState autoState = AUTO_FORWARD;

/* --- ENHANCED WEBSITE WITH SPEED CONTROL --- */
const char PAGE_MAIN[] PROGMEM = R"=====(
<!DOCTYPE html><html><head><title>AI Explorer</title>
<meta name="viewport" content="width=device-width, initial-scale=1, maximum-scale=1, user-scalable=no">
<style>
    body { font-family: sans-serif; background: #f4f4f4; color: #333; margin: 0; padding: 10px; text-align: center; }
    .container { max-width: 400px; margin: auto; background: white; padding: 15px; border-radius: 12px; box-shadow: 0 4px 10px rgba(0,0,0,0.1); }
    canvas { background: #fff; border-bottom: 2px solid #333; width: 100%; height: auto; }
    .btn { padding: 12px 20px; border: none; background: #333; color: white; border-radius: 6px; font-weight: bold; cursor: pointer; margin: 5px; }
    .btn.active { background: #28a745; }
    
    /* Speed Control */
    .speed-control { margin: 15px 0; padding: 10px; background: #f9f9f9; border-radius: 8px; }
    .slider { width: 100%; height: 8px; border-radius: 5px; background: #ddd; outline: none; -webkit-appearance: none; }
    .slider::-webkit-slider-thumb { -webkit-appearance: none; appearance: none; width: 20px; height: 20px; border-radius: 50%; background: #333; cursor: pointer; }
    .slider::-moz-range-thumb { width: 20px; height: 20px; border-radius: 50%; background: #333; cursor: pointer; }
    
    /* Manual Controller */
    .d-pad { display: grid; grid-template-columns: repeat(3, 1fr); gap: 10px; width: 180px; margin: 20px auto; }
    .joy-btn { width: 50px; height: 50px; background: #ddd; border-radius: 8px; display: flex; align-items: center; justify-content: center; font-size: 20px; user-select: none; touch-action: none; }
    .joy-btn:active { background: #333; color: white; }
    table { width: 100%; border-collapse: collapse; font-size: 12px; margin-top: 15px; }
    th, td { border: 1px solid #ddd; padding: 6px; }
    #stat { font-weight: bold; color: #555; margin: 10px 0; }
</style></head><body>
    <div class="container">
        <h2>AI COMMAND CENTER</h2>
        <canvas id="radar" width="280" height="140"></canvas>
        <div id="stat">Connecting to Robot...</div>
        
        <div style="margin: 10px 0;">
            <button class="btn" id="autoBtn" onclick="setMode('A')">AUTO</button>
            <button class="btn" id="manualBtn" onclick="setMode('M')">MANUAL</button>
        </div>

        <div class="speed-control">
            <label for="speed"><strong>SPEED: <span id="speedVal">850</span></strong></label>
            <input type="range" min="400" max="1023" value="850" class="slider" id="speed" oninput="updateSpeed(this.value)">
            <div style="display: flex; justify-content: space-between; font-size: 11px; color: #666;">
                <span>Slow</span><span>Medium</span><span>Fast</span>
            </div>
        </div>

        <div class="d-pad">
            <div></div><div class="joy-btn" onmousedown="s('F')" ontouchstart="s('F')" onmouseup="s('S')" ontouchend="s('S')">▲</div><div></div>
            <div class="joy-btn" onmousedown="s('L')" ontouchstart="s('L')" onmouseup="s('S')" ontouchend="s('S')">◄</div>
            <div class="joy-btn" onmousedown="s('B')" ontouchstart="s('B')" onmouseup="s('S')" ontouchend="s('S')">▼</div>
            <div class="joy-btn" onmousedown="s('R')" ontouchstart="s('R')" onmouseup="s('S')" ontouchend="s('S')">►</div>
        </div>

        <h3>RECENT DETECTIONS</h3>
        <div style="height: 120px; overflow-y: scroll; border: 1px solid #ddd; border-radius: 6px;">
            <table id="lT"><thead><tr><th>Time</th><th>Deg</th><th>Dist</th></tr></thead><tbody></tbody></table>
        </div>
        <button class="btn" style="width:100%; margin-top:10px;" onclick="window.location.href='/download'">DOWNLOAD CSV</button>
    </div>

<script>
    const ctx = document.getElementById('radar').getContext('2d');
    let currentMode = 'A';
    
    function s(d) { fetch('/move?d=' + d); }
    
    function setMode(m) {
        fetch('/mode?v=' + m).then(() => {
            currentMode = m;
            document.getElementById('autoBtn').classList.toggle('active', m === 'A');
            document.getElementById('manualBtn').classList.toggle('active', m === 'M');
        });
    }
    
    function updateSpeed(val) {
        document.getElementById('speedVal').textContent = val;
        fetch('/speed?v=' + val);
    }

    setInterval(() => {
        fetch('/status').then(r => r.json()).then(d => {
            document.getElementById('stat').innerHTML = `DISTANCE: ${d.dist}cm | ANGLE: ${d.angle}° | PWM: ${d.pwm}`;
            drawRadar(d.angle, d.dist);
            if(d.newLog == "YES") {
                let row = document.getElementById('lT').getElementsByTagName('tbody')[0].insertRow(0);
                row.innerHTML = `<tr><td>${new Date().toLocaleTimeString([], {hour: '2-digit', minute:'2-digit', second:'2-digit'})}</td><td>${d.angle}°</td><td>${d.dist}cm</td></tr>`;
            }
        }).catch(err => { document.getElementById('stat').innerHTML = "ROBOT OFFLINE"; });
    }, 150);

    function drawRadar(a, d) {
        ctx.clearRect(0,0,280,140);
        ctx.strokeStyle = '#333'; ctx.lineWidth = 2;
        ctx.beginPath(); ctx.arc(140, 140, 130, Math.PI, 0); ctx.stroke();
        
        // Draw angle lines
        for(let i = 0; i <= 180; i += 45) {
            let rad = Math.PI - (i * Math.PI / 180);
            ctx.strokeStyle = '#ddd'; ctx.lineWidth = 1;
            ctx.beginPath(); ctx.moveTo(140,140); 
            ctx.lineTo(140 + 130 * Math.cos(rad), 140 - 130 * Math.sin(rad)); ctx.stroke();
        }
        
        // Draw current angle
        let rad = Math.PI - (a * Math.PI / 180);
        ctx.strokeStyle = '#333'; ctx.lineWidth = 2;
        ctx.beginPath(); ctx.moveTo(140,140); 
        ctx.lineTo(140 + 130 * Math.cos(rad), 140 - 130 * Math.sin(rad)); ctx.stroke();
        
        // Draw obstacle
        if(d < 50) {
            ctx.fillStyle = d < 15 ? 'red' : (d < 30 ? 'orange' : 'yellow');
            ctx.beginPath();
            ctx.arc(140 + (d*2.5) * Math.cos(rad), 140 - (d*2.5) * Math.sin(rad), 6, 0, 7); ctx.fill();
        }
    }
    
    // Initialize mode buttons
    setMode('A');
</script></body></html>
)=====";

void setup() {
  Serial.begin(115200); // ADDED: Serial debugging
  delay(100);
  Serial.println("\n\n=== AI EXPLORER ROBOT ===");
  
  analogWriteRange(1023); 
  pinMode(trigPin, OUTPUT); pinMode(echoPin, INPUT);
  pinMode(ena, OUTPUT); pinMode(enb, OUTPUT);
  pinMode(in1, OUTPUT); pinMode(in2, OUTPUT);
  pinMode(in3, OUTPUT); pinMode(in4, OUTPUT);
  
  myServo.attach(servoPin);
  myServo.write(90);

  // --- OLED HUD STARTUP ---
  if(!display.begin(SSD1306_SWITCHCAPVCC)) {
    Serial.println("OLED initialization failed!");
    while(1);
  }
  
  display.clearDisplay();
  display.setTextColor(WHITE);
  display.setTextSize(1);
  display.setCursor(0,0);
  display.println("Connecting to:");
  display.println(ssid);
  display.display();

  WiFi.begin(ssid, password);
  int attempts = 0;
  while (WiFi.status() != WL_CONNECTED && attempts < 30) {
    delay(500);
    display.print(".");
    display.display();
    Serial.print(".");
    attempts++;
  }

  if(WiFi.status() != WL_CONNECTED) {
    display.clearDisplay();
    display.setCursor(0,0);
    display.println("WiFi Failed!");
    display.display();
    Serial.println("\nWiFi connection failed!");
    while(1);
  }

  display.clearDisplay();
  display.setCursor(0,0);
  display.println("Connected!");
  display.println("");
  display.println("IP Address:");
  display.setTextSize(2);
  display.println(WiFi.localIP()); 
  display.display();
  
  Serial.println("\nConnected!");
  Serial.print("IP: ");
  Serial.println(WiFi.localIP());
  
  delay(3000);

  // Web server routes
  server.on("/", []() { server.send(200, "text/html", PAGE_MAIN); });
  
  server.on("/mode", []() { 
    autoMode = (server.arg("v") == "A"); 
    stopMotors(); 
    autoState = AUTO_FORWARD; // Reset autonomous state
    Serial.println(autoMode ? "Mode: AUTO" : "Mode: MANUAL");
    server.send(200); 
  });
  
  server.on("/status", []() {
    String json = "{\"dist\":" + String(dist) + 
                  ",\"angle\":" + String(angle) + 
                  ",\"pwm\":" + String(activePWM) +
                  ",\"newLog\":\"" + (hasNewLog?"YES":"NO") + "\"}";
    server.send(200, "application/json", json);
    hasNewLog = false;
  });
  
  server.on("/move", []() { 
    if(!autoMode) handleManual(server.arg("d")[0]); 
    server.send(200); 
  });
  
  server.on("/speed", []() {
    int newSpeed = server.arg("v").toInt();
    // ADDED: Bounds checking
    if(newSpeed >= 400 && newSpeed <= 1023) {
      maxSpeedSetting = newSpeed;
      Serial.print("Speed updated to: ");
      Serial.println(maxSpeedSetting);
    }
    server.send(200);
  });
  
  server.on("/download", []() { 
    server.send(200, "text/csv", logData); 
  });
  
  server.begin();
  Serial.println("Web server started!");
}

void loop() {
  server.handleClient();
  unsigned long now = millis();

  // Servo sweep logic
  if (now - lastServoTime > 25) { 
    angle += servoStep;
    if (angle >= 170 || angle <= 10) servoStep *= -1;
    myServo.write(angle);
    lastServoTime = now;
  }

  // Ping logic
  if (now - lastPingTime > 85) {
    dist = ping();
    refreshOLED();
    lastPingTime = now;
  }

  // IMPROVED: Non-blocking autonomous logic
  if (autoMode) {
    switch(autoState) {
      case AUTO_FORWARD:
        if (dist > 30 || dist == 0) {
          // Clear path - full speed ahead
          activePWM = maxSpeedSetting;
          goForward(activePWM);
        } 
        else if (dist <= 30 && dist > 10) {
          // Slowing down zone (30cm to 10cm)
          activePWM = map(dist, 10, 30, 450, maxSpeedSetting);
          goForward(activePWM);
          Serial.print("Slowing down: ");
          Serial.print(dist);
          Serial.print("cm @ PWM:");
          Serial.println(activePWM);
        } 
        else {
          // Too close (< 10cm) - initiate avoidance
          activePWM = 0;
          stopMotors();
          
          Serial.println("OBSTACLE! Starting avoidance...");
          
          // Log the obstacle detection
          if(logCount < MAX_LOG_ENTRIES) {
            logData += String(millis()/1000) + "," + String(angle) + "," + String(dist) + "\n";
            logCount++;
            hasNewLog = true;
          }
          
          // Start backing sequence
          obstacleDetectedTime = now;
          autoState = AUTO_BACKING;
        }
        break;
        
      case AUTO_BACKING:
        // Keep backing for 400ms
        goBackward(550);
        if(now - obstacleDetectedTime >= 400) {
          Serial.println("Backed up, now turning...");
          autoState = AUTO_TURNING;
          obstacleDetectedTime = now;
        }
        break;
        
      case AUTO_TURNING:
        // Keep turning for 600ms
        goRight(maxSpeedSetting);
        if(now - obstacleDetectedTime >= 600) {
          Serial.println("Turn complete, resuming forward...");
          autoState = AUTO_RESUMING;
        }
        break;
        
      case AUTO_RESUMING:
        stopMotors();
        delay(100); // Brief pause before resuming
        autoState = AUTO_FORWARD;
        Serial.println("Resuming exploration");
        break;
    }
  } else {
    // Manual mode - keep motors in their current state
    // (they're controlled by handleManual function via web interface)
  }
}

/* --- MOTOR LOGIC --- */
void goForward(int s) {
  analogWrite(ena, s); analogWrite(enb, s);
  digitalWrite(in1, LOW);  digitalWrite(in2, HIGH); 
  digitalWrite(in3, LOW);  digitalWrite(in4, HIGH); 
}

void goBackward(int s) {
  analogWrite(ena, s); analogWrite(enb, s);
  digitalWrite(in1, HIGH); digitalWrite(in2, LOW);
  digitalWrite(in3, HIGH); digitalWrite(in4, LOW);
}

void goLeft(int s) {
  analogWrite(ena, s); analogWrite(enb, s);
  digitalWrite(in1, HIGH); digitalWrite(in2, LOW);
  digitalWrite(in3, LOW);  digitalWrite(in4, HIGH);
}

void goRight(int s) {
  analogWrite(ena, s); analogWrite(enb, s);
  digitalWrite(in1, LOW);  digitalWrite(in2, HIGH);
  digitalWrite(in3, HIGH); digitalWrite(in4, LOW);
}

void stopMotors() {
  analogWrite(ena, 0); analogWrite(enb, 0);
  digitalWrite(in1, LOW); digitalWrite(in2, LOW);
  digitalWrite(in3, LOW); digitalWrite(in4, LOW);
}

void handleManual(char d) {
  Serial.print("Manual command: ");
  Serial.println(d);
  
  if (d == 'F') {
    Serial.println("Going FORWARD");
    goForward(maxSpeedSetting);
  }
  else if (d == 'B') {
    Serial.println("Going BACKWARD");
    goBackward(maxSpeedSetting);
  }
  else if (d == 'L') {
    Serial.println("Going LEFT");
    goLeft(maxSpeedSetting);
  }
  else if (d == 'R') {
    Serial.println("Going RIGHT");
    goRight(maxSpeedSetting);
  }
  else {
    Serial.println("STOP");
    stopMotors();
  }
}

/* --- HUD & SENSOR --- */
void refreshOLED() {
  display.clearDisplay();
  display.setTextSize(1);
  display.setCursor(0,0);
  display.print(autoMode ? "MODE: AUTO" : "MODE: MANUAL");
  display.setCursor(85,0); display.print("P:"); display.print(activePWM);
  display.drawLine(0, 10, 128, 10, WHITE);
  display.setTextSize(2);
  display.setCursor(20, 22);
  display.print(dist); display.print(" cm");
  int bar = map(constrain(dist, 0, 50), 0, 50, 0, 128);
  display.fillRect(0, 45, bar, 6, WHITE);
  display.setTextSize(1);
  display.setCursor(0, 56);
  display.print("Servo: "); display.print(angle); display.print(" deg");
  display.display();
}

int ping() {
  digitalWrite(trigPin, LOW); 
  delayMicroseconds(2);
  digitalWrite(trigPin, HIGH); 
  delayMicroseconds(10);
  digitalWrite(trigPin, LOW);
  long dur = pulseIn(echoPin, HIGH, 30000);
  int d = dur * 0.034 / 2;
  return (d == 0) ? 100 : d;
}