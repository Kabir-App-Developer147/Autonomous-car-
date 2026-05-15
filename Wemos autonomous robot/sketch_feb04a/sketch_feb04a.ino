#include <Servo.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <SPI.h>

/* --- PINOUT --- */
#define OLED_DC     D8
#define OLED_CS     D10
#define OLED_RES    D0
Adafruit_SSD1306 display(128, 64, &SPI, OLED_DC, OLED_RES, OLED_CS);

const int trigPin = D9;
const int echoPin = D2;
const int servoPin = D15;
const int ena = D12; const int enb = D14;
const int in1 = D3;  const int in2 = D4;
const int in3 = D5;  const int in4 = D6;

/* --- SETTINGS --- */
const int MAX_SPEED = 850;   // Maximum speed (0-1023)
const int MIN_SPEED = 450;   // Minimum speed to keep motors turning
const int SLOW_DIST = 40;    // Start slowing down at 40cm
const int STOP_DIST = 10;    // Stop and turn at 10cm

/* --- GLOBALS --- */
Servo myServo;
int distance = 100;
int servoAngle = 90;
int servoStep = 1;
int activePWM = 0;
unsigned long lastServoTime = 0;
unsigned long lastPingTime = 0;

/* --- FUNCTION PROTOTYPES --- */
int ping();
void refreshOLED();
void stopMotors();
void goForward(int s);
void goBackward(int s);
void goRight(int s);

void setup() {
  // Fix for Wemos PWM Range
  analogWriteRange(1023);

  // Pin Modes
  pinMode(trigPin, OUTPUT);
  pinMode(echoPin, INPUT);
  pinMode(ena, OUTPUT);
  pinMode(enb, OUTPUT);
  pinMode(in1, OUTPUT); pinMode(in2, OUTPUT);
  pinMode(in3, OUTPUT); pinMode(in4, OUTPUT);

  myServo.attach(servoPin);
  myServo.write(90);

  // Initialize OLED
  if(!display.begin(SSD1306_SWITCHCAPVCC)) {
    for(;;); // Lock up if OLED fails
  }
  
  display.clearDisplay();
  display.setTextColor(WHITE);
  display.setTextSize(1);
  display.setCursor(20, 20);
  display.println("AI EXPLORER");
  display.setCursor(20, 40);
  display.println("INITIALIZING...");
  display.display();
  delay(2000);
}

void loop() {
  unsigned long now = millis();

  // 1. Smooth Continuous Servo Sweep (moves 1 degree every 25ms)
  if (now - lastServoTime > 25) {
    servoAngle += servoStep;
    if (servoAngle >= 170 || servoAngle <= 10) servoStep *= -1;
    myServo.write(servoAngle);
    lastServoTime = now;
  }

  // 2. Ultrasonic Sensor Logic
  if (now - lastPingTime > 80) {
    distance = ping();
    refreshOLED();
    lastPingTime = now;
  }

  // 3. Autonomous Driving Logic
  if (distance > SLOW_DIST || distance == 0) {
    // Path is clear - Full Speed
    activePWM = MAX_SPEED;
    goForward(activePWM);
  } 
  else if (distance <= SLOW_DIST && distance > STOP_DIST) {
    // Object detected - Proportional Slowdown
    // As distance goes from 40 to 10, speed goes from MAX to MIN
    activePWM = map(distance, STOP_DIST, SLOW_DIST, MIN_SPEED, MAX_SPEED);
    goForward(activePWM);
  } 
  else {
    // Object too close - STOP and TURN
    activePWM = 0;
    stopMotors();
    
    // Execution: Back up slightly, then turn away
    goBackward(600);
    delay(400);
    
    // Choose turn direction based on current servo angle
    // If sensor is looking left, turn right and vice versa
    goRight(MAX_SPEED);
    delay(600);
    
    stopMotors();
  }
}

/* --- MOTOR CONTROL (INVERTED LOGIC) --- */
// Based on previous feedback that your hardware moves backward with HIGH/LOW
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

/* --- SENSOR & OLED --- */
int ping() {
  digitalWrite(trigPin, LOW);
  delayMicroseconds(2);
  digitalWrite(trigPin, HIGH);
  delayMicroseconds(10);
  digitalWrite(trigPin, LOW);
  long duration = pulseIn(echoPin, HIGH, 30000); // 30ms timeout
  int d = duration * 0.034 / 2;
  if (d == 0) return 100; // No object in range
  return d;
}

void refreshOLED() {
  display.clearDisplay();
  
  // Header
  display.setTextSize(1);
  display.setCursor(0,0);
  display.print("AUTONOMOUS MODE");
  display.setCursor(95,0);
  display.print("P:"); display.print(map(activePWM, 0, 1023, 0, 100)); // Show Power %
  display.drawLine(0, 10, 128, 10, WHITE);
  
  // Large Distance Display
  display.setTextSize(2);
  display.setCursor(20, 20);
  display.print(distance); display.print(" cm");
  
  // Progress bar representing distance (closer object = smaller bar)
  int barWidth = map(constrain(distance, 0, 50), 0, 50, 0, 128);
  display.fillRect(0, 45, barWidth, 6, WHITE);
  
  // Footer: Servo Angle and Distance
  display.setTextSize(1);
  display.setCursor(0, 56);
  display.print("Angle: "); display.print(servoAngle);
  display.print(" deg");
  
  display.display();
}
