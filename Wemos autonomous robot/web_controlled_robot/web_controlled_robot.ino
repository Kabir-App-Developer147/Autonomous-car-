#include <WiFi.h>
#include <WebServer.h>

const char* ssid = "Airtel_INDIA_5G";
const char* password = "444455555";

WebServer server(80);

// L298N pins
#define IN1 25
#define IN2 26
#define IN3 27
#define IN4 14
#define ENA 33
#define ENB 32

int speedLeft = 0;
int speedRight = 0;

void drive(int left, int right) {
  left = constrain(left, -255, 255);
  right = constrain(right, -255, 255);

  // Left motor
  if (left > 0) {
    digitalWrite(IN1, HIGH);
    digitalWrite(IN2, LOW);
  } else if (left < 0) {
    digitalWrite(IN1, LOW);
    digitalWrite(IN2, HIGH);
  } else {
    digitalWrite(IN1, LOW);
    digitalWrite(IN2, LOW);
  }

  // Right motor
  if (right > 0) {
    digitalWrite(IN3, HIGH);
    digitalWrite(IN4, LOW);
  } else if (right < 0) {
    digitalWrite(IN3, LOW);
    digitalWrite(IN4, HIGH);
  } else {
    digitalWrite(IN3, LOW);
    digitalWrite(IN4, LOW);
  }

  ledcWrite(ENA, abs(left));
  ledcWrite(ENB, abs(right));
}

void handleMove() {
  int x = server.arg("x").toInt();
  int y = server.arg("y").toInt();

  Serial.print("Joystick X: ");
  Serial.print(x);
  Serial.print(" Y: ");
  Serial.println(y);

  int forward = map(y, -100, 100, -255, 255);
  int turn = map(x, -100, 100, -255, 255);

  int left = forward + turn;
  int right = forward - turn;

  drive(left, right);
  server.send(200);
}


void handleRoot() {
  String page = R"rawliteral(
<!DOCTYPE html>
<html>
<head>
<meta name="viewport" content="width=device-width, initial-scale=1.0">
<title>ESP32 Joystick Robot</title>
<style>
body {
  background:#111;
  color:white;
  font-family:Arial;
  text-align:center;
}
#joy {
  width:200px;
  height:200px;
  background:#333;
  border-radius:50%;
  margin:40px auto;
  position:relative;
  touch-action:none;
}
#stick {
  width:70px;
  height:70px;
  background:#00bfff;
  border-radius:50%;
  position:absolute;
  left:65px;
  top:65px;
}
</style>
</head>
<body>

<h2>ESP32 Robot Joystick</h2>
<div id="joy">
  <div id="stick"></div>
</div>

<script>
const joy = document.getElementById("joy");
const stick = document.getElementById("stick");
const max = 65;

function send(x, y) {
  fetch(`/move?x=${x}&y=${y}`);
}

function move(e) {
  e.preventDefault();
  let rect = joy.getBoundingClientRect();
  let x = (e.touches ? e.touches[0].clientX : e.clientX) - rect.left - 100;
  let y = (e.touches ? e.touches[0].clientY : e.clientY) - rect.top - 100;

  let dist = Math.min(Math.sqrt(x*x + y*y), max);
  let angle = Math.atan2(y, x);

  let nx = dist * Math.cos(angle);
  let ny = dist * Math.sin(angle);

  stick.style.left = (nx + 100 - 35) + "px";
  stick.style.top  = (ny + 100 - 35) + "px";

  send(Math.round(nx / max * 100), Math.round(-ny / max * 100));
}

function reset() {
  stick.style.left = "65px";
  stick.style.top = "65px";
  send(0,0);
}

joy.addEventListener("mousedown", e => {
  move(e);
  document.addEventListener("mousemove", move);
});
document.addEventListener("mouseup", () => {
  document.removeEventListener("mousemove", move);
  reset();
});

joy.addEventListener("touchstart", move);
joy.addEventListener("touchmove", move);
joy.addEventListener("touchend", reset);
</script>

</body>
</html>
)rawliteral";

  server.send(200, "text/html", page);
}

void setup() {
  pinMode(IN1, OUTPUT);
  pinMode(IN2, OUTPUT);
  pinMode(IN3, OUTPUT);
  pinMode(IN4, OUTPUT);

  ledcAttach(ENA, 1000, 8);
  ledcAttach(ENB, 1000, 8);

  Serial.begin(115200);
  WiFi.begin(ssid, password);

  while (WiFi.status() != WL_CONNECTED) {
    delay(300);
  }

  Serial.println(WiFi.localIP());

  server.on("/", handleRoot);
  server.on("/move", handleMove);

  server.begin();
}

void loop() {
  server.handleClient();
}
