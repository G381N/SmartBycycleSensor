#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Adafruit_MPU6050.h>
#include <Adafruit_Sensor.h>

// OLED setup - Only use one display at a time
#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64

// Display objects with explicit initialization
Adafruit_SSD1306 display1(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, -1);

// MPU6050 object
Adafruit_MPU6050 mpu;

// Display mode control
bool showSpeedMode = true;  // true = speed/distance, false = GPS/mode
unsigned long lastModeSwitch = 0;

// Buttons
#define BTN_INC 32
#define BTN_DEC 33
#define BTN_BRAKE 25
#define BTN_RESET 26

// LEDs
#define LED_MAINT 27
#define LED_BRAKE 14
#define LED_NIGHT 13   // Night indicator LED
#define LED_BLIND 15   // Blind spot warning LED

// Buzzer
#define BUZZER 12

// LDR sensor
#define LDR_PIN 34

// Ultrasonic Sensor Pins
#define TRIG_PIN 5
#define ECHO_PIN 18

// Variables
int speed_kmph = 0;
float distance_km = 0.0;
unsigned long lastUpdate = 0;

// GPS simulation
float gps_lat = 12.9716;  // Bangalore coordinates
float gps_lon = 77.5946;

// Day/Night cycle variables
bool isNight = false;
unsigned long dayNightTimer = 0;
const unsigned long DAY_NIGHT_INTERVAL = 10000; // 10 seconds

// Brake variables
bool isBraking = false;
bool brakePressed = false;

void setup() {
  Serial.begin(115200);
  Serial.println("Starting Smart Bike Tracker v2.0...");
  
  // Initialize single display
  Wire.begin();
  delay(200);
  
  // Initialize Display (Speed/GPS switchable)
  Serial.println("Initializing Display at 0x3C...");
  if (display1.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
    Serial.println("✓ Display OK");
    display1.clearDisplay();
    display1.setTextSize(2);
    display1.setTextColor(SSD1306_WHITE);
    display1.setCursor(5, 10);
    display1.println("SMART");
    display1.setCursor(15, 30);
    display1.println("BIKE");
    display1.setCursor(5, 50);
    display1.println("TRACKER");
    display1.display();
    delay(2000);
  } else {
    Serial.println("✗ Display failed");
  }

  // Clear display after splash
  display1.clearDisplay();
  display1.display();
  delay(500);
  
  // Initialize pins
  pinMode(BTN_INC, INPUT_PULLUP);
  pinMode(BTN_DEC, INPUT_PULLUP);
  pinMode(BTN_BRAKE, INPUT_PULLUP);
  pinMode(BTN_RESET, INPUT_PULLUP);
  
  pinMode(LED_MAINT, OUTPUT);
  pinMode(LED_BRAKE, OUTPUT);
  pinMode(LED_NIGHT, OUTPUT);
  pinMode(LED_BLIND, OUTPUT);
  pinMode(BUZZER, OUTPUT);
  
  // Initialize ultrasonic pins
  pinMode(TRIG_PIN, OUTPUT);
  pinMode(ECHO_PIN, INPUT);
  
  // Initialize MPU6050
  if (!mpu.begin()) {
    Serial.println("Failed to find MPU6050 chip");
  } else {
    Serial.println("MPU6050 initialized");
    mpu.setAccelerometerRange(MPU6050_RANGE_8_G);
    mpu.setGyroRange(MPU6050_RANGE_500_DEG);
    mpu.setFilterBandwidth(MPU6050_BAND_5_HZ);
  }
  
  Serial.println("=== Smart Bike Tracker Ready! ===");
  Serial.println("INC/DEC: Speed control");
  Serial.println("BRAKE: Emergency brake");
  Serial.println("RESET: Switch display mode & reset distance");
}

void loop() {
  unsigned long currentMillis = millis();
  
  // --- Handle Day/Night Cycle (every 10 seconds) ---
  if (currentMillis - dayNightTimer >= DAY_NIGHT_INTERVAL) {
    isNight = !isNight;
    dayNightTimer = currentMillis;
    Serial.println(isNight ? "Night Mode" : "Day Mode");
  }

  // --- Handle Buttons ---
  handleButtons();
  
  // --- Distance Calculation ---
  if (currentMillis - lastUpdate >= 1000) { // update every second
    float hours = 1.0 / 3600.0; // 1 second in hours
    distance_km += speed_kmph * hours;
    
    // Update GPS simulation based on speed
    updateGPS();
    
    lastUpdate = currentMillis;
  }

  // --- Maintenance Check ---
  if (distance_km >= 50.0) {
    digitalWrite(LED_MAINT, HIGH);
  }

  // --- Night Mode LED Control ---
  if (isNight) {
    digitalWrite(LED_NIGHT, millis() % 1000 < 500 ? HIGH : LOW); // Blink every 500ms
    
    // Brake light blinks slowly during night when not braking
    if (!brakePressed && !isBraking) {
      digitalWrite(LED_BRAKE, millis() % 2000 < 1000 ? HIGH : LOW); // Slow blink
    }
  } else {
    digitalWrite(LED_NIGHT, LOW);
    
    // During day, brake light only on when braking
    if (!brakePressed && !isBraking) {
      digitalWrite(LED_BRAKE, LOW);
    }
  }

  // --- Blind Spot Detection (Ultrasonic) ---
  checkBlindSpot();
  
  // --- Update Single Display with Mode Switching ---
  static unsigned long lastDisplayUpdate = 0;
  if (millis() - lastDisplayUpdate > 200) {
    
    if (showSpeedMode) {
      updateSpeedDisplay();
    } else {
      updateGPSDisplay();
    }
    
    lastDisplayUpdate = millis();
  }
  
  // --- Serial Debug Output ---
  printStatus();
  
  delay(100); // 10Hz update rate
}

void handleButtons() {
  static unsigned long lastButtonTime = 0;
  unsigned long currentTime = millis();
  
  if (currentTime - lastButtonTime < 200) return; // Debounce
  
  // Speed increase button
  if (digitalRead(BTN_INC) == LOW) {
    speed_kmph += 2;
    if (speed_kmph > 100) speed_kmph = 100; // Max speed limit
    lastButtonTime = currentTime;
    Serial.println("Speed increased to: " + String(speed_kmph) + " km/h");
    
    // Show confirmation on display
    showSpeedMode = true;  // Switch to speed mode when adjusting speed
  }
  
  // Speed decrease button
  if (digitalRead(BTN_DEC) == LOW) {
    speed_kmph -= 2;
    if (speed_kmph < 0) speed_kmph = 0;
    lastButtonTime = currentTime;
    Serial.println("Speed decreased to: " + String(speed_kmph) + " km/h");
    
    // Show confirmation on display
    showSpeedMode = true;  // Switch to speed mode when adjusting speed
  }
  
  // Brake button - stays on until speed is 0
  if (digitalRead(BTN_BRAKE) == LOW) {
    brakePressed = true;
    isBraking = true;
    digitalWrite(LED_BRAKE, HIGH);
    tone(BUZZER, 1000);
    
    // Gradual speed reduction
    if (speed_kmph > 0) {
      speed_kmph -= 3;
      if (speed_kmph < 0) speed_kmph = 0;
    }
    
    lastButtonTime = currentTime;
    Serial.println("Braking! Speed: " + String(speed_kmph) + " km/h");
    showSpeedMode = true;  // Show speed when braking
  } else {
    brakePressed = false;
    noTone(BUZZER);
    
    // Turn off brake light only if speed is 0 and not in night mode
    if (speed_kmph == 0) {
      isBraking = false;
      if (!isNight) {
        digitalWrite(LED_BRAKE, LOW);
      }
    }
  }
  
  // Reset/Mode Switch button
  if (digitalRead(BTN_RESET) == LOW) {
    // Toggle display mode
    showSpeedMode = !showSpeedMode;
    lastModeSwitch = currentTime;
    lastButtonTime = currentTime;
    
    if (showSpeedMode) {
      Serial.println("Switched to SPEED/DISTANCE mode");
    } else {
      Serial.println("Switched to GPS/MODE display");
    }
    
    // Long press (hold for 2 seconds) resets distance
    static unsigned long resetPressStart = 0;
    if (resetPressStart == 0) {
      resetPressStart = currentTime;
    } else if (currentTime - resetPressStart > 2000) {
      distance_km = 0.0;
      digitalWrite(LED_MAINT, LOW);
      Serial.println("Distance RESET!");
      
      // Confirmation beeps
      tone(BUZZER, 2000, 200);
      delay(250);
      tone(BUZZER, 2500, 200);
      
      resetPressStart = 0;
    }
  } else {
    // Reset the long press timer when button is released
    static unsigned long resetPressStart = 0;
    resetPressStart = 0;
  }
}

void updateGPS() {
  if (speed_kmph > 0) {
    // Simple GPS simulation - movement based on speed
    float distance_moved = (speed_kmph / 3600.0); // km moved per second
    
    // Simulate movement (rough calculation)
    gps_lat += (distance_moved / 111.32) * 0.7; // 70% northward
    gps_lon += (distance_moved / (111.32 * cos(gps_lat * PI / 180.0))) * 0.7; // 70% eastward
  }
}

void checkBlindSpot() {
  // Ultrasonic sensor reading
  digitalWrite(TRIG_PIN, LOW);
  delayMicroseconds(2);
  digitalWrite(TRIG_PIN, HIGH);
  delayMicroseconds(10);
  digitalWrite(TRIG_PIN, LOW);

  long duration = pulseIn(ECHO_PIN, HIGH);
  long distance = duration * 0.034 / 2; // Convert to cm

  if (distance > 0 && distance < 100) {
    digitalWrite(LED_BLIND, HIGH);
  } else {
    digitalWrite(LED_BLIND, LOW);
  }
}

void updateSpeedDisplay() {
  // Speed and Distance Display Mode
  display1.clearDisplay();
  display1.setTextColor(SSD1306_WHITE);
  
  // Header with mode indicator
  display1.setTextSize(1);
  display1.setCursor(0, 0);
  display1.println("SPEED & DISTANCE");
  
  // Large speed display
  display1.setTextSize(3);
  display1.setCursor(5, 12);
  if (speed_kmph < 10) {
    display1.setCursor(25, 12);  // Center single digits
  }
  display1.print(speed_kmph);
  
  // Units
  display1.setTextSize(1);
  display1.setCursor(95, 20);
  display1.println("KM/H");
  
  // Distance
  display1.setCursor(0, 40);
  display1.print("Distance: ");
  display1.print(distance_km, 1);
  display1.println(" km");
  
  // Chain maintenance or brake status
  display1.setCursor(0, 50);
  if (isBraking) {
    display1.println("*** BRAKING ***");
  } else if (distance_km >= 50.0) {
    display1.println("MAINTENANCE DUE!");
  } else {
    display1.print("Chain: ");
    display1.print(50.0 - distance_km, 1);
    display1.println("km");
  }
  
  // Mode indicator
  display1.setCursor(90, 55);
  display1.println("[SPEED]");
  
  display1.display();
}

void updateGPSDisplay() {
  // GPS and Environmental Display Mode
  display1.clearDisplay();
  display1.setTextColor(SSD1306_WHITE);
  
  // Header with mode indicator
  display1.setTextSize(1);
  display1.setCursor(0, 0);
  display1.println("GPS & ENVIRONMENT");
  
  // Day/Night status
  display1.setTextSize(2);
  display1.setCursor(5, 12);
  if (isNight) {
    display1.println("NIGHT");
  } else {
    display1.println("DAY");
  }
  
  // GPS coordinates
  display1.setTextSize(1);
  display1.setCursor(0, 35);
  display1.print("LAT: ");
  display1.println(gps_lat, 4);
  
  display1.setCursor(0, 45);
  display1.print("LON: ");
  display1.println(gps_lon, 4);
  
  // Environment status
  display1.setCursor(0, 55);
  int lightValue = analogRead(LDR_PIN);
  if (lightValue < 2000) {
    display1.print("DARK ");
  } else {
    display1.print("BRIGHT ");
  }
  
  // Mode indicator
  display1.setCursor(95, 55);
  display1.println("[GPS]");
  
  display1.display();
}

void printStatus() {
  static unsigned long lastPrint = 0;
  if (millis() - lastPrint > 3000) { // Print every 3 seconds
    Serial.println("=== BIKE STATUS ===");
    Serial.println("Speed: " + String(speed_kmph) + " km/h");
    Serial.println("Distance: " + String(distance_km, 2) + " km");
    Serial.println("GPS: " + String(gps_lat, 6) + ", " + String(gps_lon, 6));
    Serial.println("Mode: " + String(isNight ? "NIGHT" : "DAY"));
    Serial.println("Braking: " + String(isBraking ? "YES" : "NO"));
    Serial.println("Maintenance: " + String(distance_km >= 50.0 ? "REQUIRED" : "OK"));
    Serial.println();
    lastPrint = millis();
  }
}
