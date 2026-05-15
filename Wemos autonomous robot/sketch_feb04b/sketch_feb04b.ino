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
int MAX_SPEED = 850;   
int MIN_SPEED = 480;   
int SLOW_DIST = 40;    
int STOP_DIST = 10;    

/* --- GLOBALS --- */
Servo myServo;
int distance = 100;
int servoAngle = 90;
int servoStep = 2; // Faster step for more reactive sensing
unsigned long lastServoTime = 0;
unsigned long lastPingTime = 0;

/* --- PROTOTYPES --- */
int ping();
void refreshOLED(int pwr);
void stopMotors();
void goForward(int s);
void goBackward(int s);
void turnRight(int s);

void setup() {
  analogWriteRange(1023);

  pinMode(trigPin, OUTPUT);
  pinMode(echoPin, INPUT);
  pinMode(ena, OUTPUT); pinMode(enb, OUTPUT);
  pinMode(in1, OUTPUT); pinMode(in2, OUTPUT);
  pinMode(in3, OUTPUT); pinMode(in4, OUTPUT);

  myServo.attach(servoPin);
  myServo.write(90);

  if(!display.begin(SSD1306_SWITCHCAPVCC)) { for(;;); }
  
  display.clearDisplay();
  display.setTextColor(WHITE);
  display.setTextSize(1);
  display.setCursor(25, 25);
  display.println("AI RUNNING...");
  display.display();
  delay(2000);
}

void loop() {
  unsigned long now = millis();

  // 1. Servo Sweep (updates every 30ms)
  if (now - lastServoTime > 30) {
    servoAngle += servoStep;
    if (servoAngle >= 160 || servoAngle <= 20) servoStep *= -1;
    myServo.write(servoAngle);
    lastServoTime = now;
  }

  // 2. Ultrasonic Measurement
  if (now - lastPingTime > 60) {
    distance = ping();
    lastPingTime = now;
  }

  // 3. Autonomous Decision Tree
  if (distance > SLOW_DIST || distance == 0) {
    // PATH CLEAR
    goForward(MAX_SPEED);
    refreshOLED(MAX_SPEED);
  } 
  else if (distance <= SLOW_DIST && distance > STOP_DIST) {
    // APPROACHING OBSTACLE - SLOW DOWN
    int speed = map(distance, STOP_DIST, SLOW_DIST, MIN_SPEED, MAX_SPEED);
    goForward(speed);
    refreshOLED(speed);
  } 
  else {
    // OBSTACLE DETECTED - ESCAPE SEQUENCE
    stopMotors();
    refreshOLED(0);
    delay(200); // Short pause
    
    // Step A: Back up a bit
    goBackward(650);
    delay(500);
    
    // Step B: Turn away (Hard turn for 0.8 seconds)
    turnRight(MAX_SPEED);
    delay(800); 
    
    // Step C: Stop before resuming loop to prevent "sensor ghosting"
    stopMotors();
    delay(200);
  }
}

/* --- MOTOR CONTROL (INVERTED AS PER YOUR HARDWARE) --- */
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

void turnRight(int s) {
  analogWrite(ena, s); analogWrite(enb, s);
  digitalWrite(in1, LOW);  digitalWrite(in2, HIGH); // Left moves forward
  digitalWrite(in3, HIGH); digitalWrite(in4, LOW);  // Right moves backward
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
  // 20ms timeout = approx 3.4 meters range
  long duration = pulseIn(echoPin, HIGH, 20000); 
  int d = duration * 0.034 / 2;
  return (d == 0) ? 100 : d;
}

void refreshOLED(int pwr) {
  display.clearDisplay();
  display.setTextSize(1);
  display.setCursor(0,0);
  display.print("AUTONOMOUS");
  display.setCursor(85,0);
  display.print("V:"); display.print(map(pwr, 0, 1023, 0, 100));
  display.drawLine(0, 10, 128, 10, WHITE);
  
  display.setTextSize(2);
  display.setCursor(20, 22);
  display.print(distance); display.print(" cm");
  
  int barWidth = map(constrain(distance, 0, 50), 0, 50, 0, 128);
  display.fillRect(0, 45, barWidth, 6, WHITE);
  
  display.setTextSize(1);
  display.setCursor(0, 56);
  display.print("Angle: "); display.print(servoAngle);
  display.print("   D: "); display.print(distance);
  display.display();
}
