/*
 * Autonomous Robot with Obstacle Avoidance
 * Components: Wemos D1 Mini, OLED Display, HC-SR04, Servo, L298N Motor Driver
 * 
 * Behavior:
 * - Displays distance and servo angle on OLED
 * - Slows down at 40cm
 * - Stops at 10cm, scans left/right, turns toward clear path
 */

#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Servo.h>

// OLED Display Settings
#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
#define OLED_MOSI   D11  // SDA
#define OLED_CLK    D13  // SCK
#define OLED_DC     D8
#define OLED_CS     D10
#define OLED_RESET  D0

Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT,
  OLED_MOSI, OLED_CLK, OLED_DC, OLED_RESET, OLED_CS);

// Ultrasonic Sensor Pins
#define TRIG_PIN D9
#define ECHO_PIN D2

// Motor Driver Pins (L298N)
#define ENA D12  // Left motor speed
#define IN1 D3   // Left motor direction
#define IN2 D4   // Left motor direction
#define IN3 D5   // Right motor direction
#define IN4 D6   // Right motor direction
#define ENB D14  // Right motor speed

// Servo Pin
#define SERVO_PIN D15

// Create servo object
Servo scanServo;

// Speed settings
#define NORMAL_SPEED 200   // PWM value (0-255)
#define SLOW_SPEED 100     // Reduced speed when approaching obstacle
#define STOP_SPEED 0

// Distance thresholds (in cm)
#define SLOW_DISTANCE 40
#define STOP_DISTANCE 10

// Global variables
int currentDistance = 0;
int servoAngle = 90;  // Center position

void setup() {
  Serial.begin(115200);
  
  // Initialize OLED
  if(!display.begin(SSD1306_SWITCHCAPVCC)) {
    Serial.println(F("SSD1306 allocation failed"));
    for(;;); // Don't proceed, loop forever
  }
  
  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(0, 0);
  display.println(F("Robot Starting..."));
  display.display();
  delay(2000);
  
  // Initialize ultrasonic sensor
  pinMode(TRIG_PIN, OUTPUT);
  pinMode(ECHO_PIN, INPUT);
  
  // Initialize motor driver pins
  pinMode(ENA, OUTPUT);
  pinMode(ENB, OUTPUT);
  pinMode(IN1, OUTPUT);
  pinMode(IN2, OUTPUT);
  pinMode(IN3, OUTPUT);
  pinMode(IN4, OUTPUT);
  
  // Stop motors initially
  stopMotors();
  
  // Initialize servo
  scanServo.attach(SERVO_PIN);
  scanServo.write(90);  // Center position
  delay(500);
  
  Serial.println("Robot Initialized!");
}

void loop() {
  // Read distance from ultrasonic sensor
  currentDistance = getDistance();
  
  // Update OLED display
  updateDisplay(currentDistance, servoAngle);
  
  // Decide action based on distance
  if (currentDistance > SLOW_DISTANCE || currentDistance == 0) {
    // Path is clear - move forward at normal speed
    moveForward(NORMAL_SPEED);
  }
  else if (currentDistance > STOP_DISTANCE && currentDistance <= SLOW_DISTANCE) {
    // Getting close - slow down
    moveForward(SLOW_SPEED);
  }
  else {
    // Too close - stop and avoid
    stopMotors();
    delay(300);
    avoidObstacle();
  }
  
  delay(100);  // Small delay for stability
}

// Get distance from ultrasonic sensor
int getDistance() {
  digitalWrite(TRIG_PIN, LOW);
  delayMicroseconds(2);
  digitalWrite(TRIG_PIN, HIGH);
  delayMicroseconds(10);
  digitalWrite(TRIG_PIN, LOW);
  
  long duration = pulseIn(ECHO_PIN, HIGH, 30000);  // Timeout after 30ms
  
  if (duration == 0) {
    return 0;  // No echo received
  }
  
  int distance = duration * 0.034 / 2;  // Convert to cm
  return distance;
}

// Scan left and right to find best path
void avoidObstacle() {
  int leftDistance = 0;
  int rightDistance = 0;
  
  // Look right (0 degrees)
  scanServo.write(30);
  servoAngle = 30;
  delay(500);
  rightDistance = getDistance();
  updateDisplay(rightDistance, servoAngle);
  delay(300);
  
  // Look left (180 degrees)
  scanServo.write(150);
  servoAngle = 150;
  delay(500);
  leftDistance = getDistance();
  updateDisplay(leftDistance, servoAngle);
  delay(300);
  
  // Return to center
  scanServo.write(90);
  servoAngle = 90;
  delay(300);
  
  // Decide which way to turn
  if (leftDistance > rightDistance) {
    // Turn left
    Serial.println("Turning LEFT");
    turnLeft();
    delay(600);  // Turn duration - adjust as needed
  }
  else {
    // Turn right
    Serial.println("Turning RIGHT");
    turnRight();
    delay(600);  // Turn duration - adjust as needed
  }
  
  stopMotors();
  delay(200);
}

// Motor control functions
void moveForward(int speed) {
  analogWrite(ENA, speed);
  analogWrite(ENB, speed);
  
  digitalWrite(IN1, HIGH);
  digitalWrite(IN2, LOW);
  digitalWrite(IN3, HIGH);
  digitalWrite(IN4, LOW);
}

void moveBackward(int speed) {
  analogWrite(ENA, speed);
  analogWrite(ENB, speed);
  
  digitalWrite(IN1, LOW);
  digitalWrite(IN2, HIGH);
  digitalWrite(IN3, LOW);
  digitalWrite(IN4, HIGH);
}

void turnLeft() {
  analogWrite(ENA, NORMAL_SPEED);
  analogWrite(ENB, NORMAL_SPEED);
  
  // Left motor backward, right motor forward
  digitalWrite(IN1, LOW);
  digitalWrite(IN2, HIGH);
  digitalWrite(IN3, HIGH);
  digitalWrite(IN4, LOW);
}

void turnRight() {
  analogWrite(ENA, NORMAL_SPEED);
  analogWrite(ENB, NORMAL_SPEED);
  
  // Left motor forward, right motor backward
  digitalWrite(IN1, HIGH);
  digitalWrite(IN2, LOW);
  digitalWrite(IN3, LOW);
  digitalWrite(IN4, HIGH);
}

void stopMotors() {
  analogWrite(ENA, 0);
  analogWrite(ENB, 0);
  
  digitalWrite(IN1, LOW);
  digitalWrite(IN2, LOW);
  digitalWrite(IN3, LOW);
  digitalWrite(IN4, LOW);
}

// Update OLED display with distance and servo angle
void updateDisplay(int distance, int angle) {
  display.clearDisplay();
  
  // Title
  display.setTextSize(1);
  display.setCursor(0, 0);
  display.println(F("=== ROBOT CAR ==="));
  
  // Distance
  display.setTextSize(2);
  display.setCursor(0, 16);
  display.print(F("Dist: "));
  if (distance == 0) {
    display.println(F("--"));
  } else {
    display.print(distance);
    display.println(F("cm"));
  }
  
  // Servo angle
  display.setTextSize(2);
  display.setCursor(0, 36);
  display.print(F("Ang: "));
  display.print(angle);
  display.println((char)247);  // Degree symbol
  
  // Status
  display.setTextSize(1);
  display.setCursor(0, 56);
  if (distance == 0) {
    display.print(F("Status: SEARCHING"));
  }
  else if (distance > SLOW_DISTANCE) {
    display.print(F("Status: MOVING   "));
  }
  else if (distance > STOP_DISTANCE) {
    display.print(F("Status: SLOWING  "));
  }
  else {
    display.print(F("Status: AVOIDING "));
  }
  
  display.display();
}
