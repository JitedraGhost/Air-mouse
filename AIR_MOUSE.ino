// JT AIR MOUSE - ESP32 BLE air mouse using MPU6050, 2 buttons and a rotary encoder
// Features: sleep mode, battery percentage shown to the paired device
// Credit: HijelHID_BLEMouse library and its creator

#include <Wire.h>
#include <HijelHID_BLEMouse.h>
#include "esp_sleep.h"

#define MPU_ADDR 0x68
#define LEFT_BTN 0
#define RIGHT_BTN 1

#define MOUSE_LEFT MouseButton::Left
#define MOUSE_RIGHT MouseButton::Right

#define ENC_CLK  10
#define ENC_DT   20
#define ENC_SW   21

#define deep_sleep_wakeup_pin 5

#define MOVEMENT_THRESHOLD 350
#define IDLE_TIMEOUT 15000UL

// analog pin definition
#define battery_read 2

// ---- GLOBAL mouse object (pointer, created in setup after battery is read) ----
HijelBLEMouse* mouse = nullptr;

int lastClk = HIGH;
unsigned long lastTurnTime = 0;

unsigned long lastMoveTime = 0;
bool alreadyReportedIdle = false;

long gx_offset = 0;
long gy_offset = 0;
long gz_offset = 0;

float smoothed_dx = 0;
float smoothed_dy = 0;

unsigned long lastStatusPrint = 0;
bool lastLeftState = false;
bool lastRightState = false;

unsigned long clickFreezeTime = 0;

// forward declarations
int readEncoder();
void mpuReadGyro(int16_t &x, int16_t &y, int16_t &z);
int isMoving(int16_t gx, int16_t gy, int16_t gz);
void checkIdle(int16_t gx, int16_t gy, int16_t gz);
int readBatteryPercent();

void setup() {
  Serial.begin(115200);
  delay(300);

  esp_sleep_wakeup_cause_t cause = esp_sleep_get_wakeup_cause();
  Serial.print("Wakeup cause: ");
  Serial.println(cause);

  Wire.begin(8, 9);

  pinMode(ENC_CLK, INPUT_PULLUP);
  pinMode(ENC_DT, INPUT_PULLUP);
  pinMode(ENC_SW, INPUT_PULLUP);
  pinMode(deep_sleep_wakeup_pin, INPUT_PULLUP);

  lastClk = digitalRead(ENC_CLK);

  pinMode(LEFT_BTN, INPUT_PULLUP);
  pinMode(RIGHT_BTN, INPUT_PULLUP);

  // Wake up MPU6050
  Wire.beginTransmission(MPU_ADDR);
  Wire.write(0x6B);
  Wire.write(0);
  Wire.endTransmission();
  delay(200);

  Serial.println("CALIBRATING SENSOR... DO NOT MOVE DEVICE!");

  long sum_x = 0, sum_y = 0, sum_z = 0;
  for (int i = 0; i < 200; i++) {
    Wire.beginTransmission(MPU_ADDR);
    Wire.write(0x43);
    Wire.endTransmission(false);
    Wire.requestFrom(MPU_ADDR, 6);

    if (Wire.available() == 6) {
      sum_x += (int16_t)(Wire.read() << 8 | Wire.read());
      sum_y += (int16_t)(Wire.read() << 8 | Wire.read());
      sum_z += (int16_t)(Wire.read() << 8 | Wire.read());
    }
    delay(10);
  }

  gx_offset = sum_x / 200;
  gy_offset = sum_y / 200;
  gz_offset = sum_z / 200;

  lastMoveTime = millis();
  alreadyReportedIdle = false;

  int scale_value = readBatteryPercent();

  mouse = new HijelBLEMouse("JT AIR MOUSE", "JT ELECTRONIC", scale_value, 5, false);
  mouse->begin();

  Serial.println("INIT DONE - READY");
}

void loop() {
  unsigned long currentMillis = millis();
  int delta = readEncoder();

  // --- SENSOR READING ---
  int16_t raw_x = 0, raw_y = 0, raw_z = 0;
  mpuReadGyro(raw_x, raw_y, raw_z);

  // --- IDLE / SLEEP CHECK (runs regardless of BLE pairing state) ---
  
  checkIdle(raw_x, raw_y, raw_z);
  if (isMoving(raw_x, raw_y, raw_z)==0)
  {
    checkIdle(raw_x, raw_y, raw_z);

  }
  
  
  // --- BLE pairing gate (only affects mouse output) ---
  if (!mouse->isPaired()) {
    if (currentMillis - lastStatusPrint > 2000) {
      Serial.println("BLE NOT PAIRED");
      lastStatusPrint = currentMillis;
    }
    delay(100);
    return;
  }

  // --- BUTTON HANDLING ---
  bool leftPressed = (digitalRead(LEFT_BTN) == LOW);
  bool rightPressed = (digitalRead(RIGHT_BTN) == LOW);

  if (leftPressed != lastLeftState) {
    clickFreezeTime = currentMillis;
    lastMoveTime = currentMillis;   // activity resets idle timer
    if (leftPressed) mouse->press(MOUSE_LEFT);
    else mouse->release(MOUSE_LEFT);
    lastLeftState = leftPressed;
    delay(10);
  }


 

  if (rightPressed != lastRightState) {
    clickFreezeTime = currentMillis;
    lastMoveTime = currentMillis;
    if (rightPressed) mouse->press(MOUSE_RIGHT);
    else mouse->release(MOUSE_RIGHT);
    lastRightState = rightPressed;
    delay(10);
  }

  bool movementPaused = (digitalRead(ENC_SW) == LOW);

  if (!movementPaused) {
    int32_t diff_x = raw_x - gx_offset;
    int32_t diff_z = raw_z - gz_offset;

    int deadzone_threshold = 350;

    if (abs(diff_x) < deadzone_threshold) diff_x = 0;
    if (abs(diff_z) < deadzone_threshold) diff_z = 0;

    float sensitivity = 0.003;

    float dx = -diff_z * sensitivity;
    float dy = -diff_x * sensitivity;

    smoothed_dx = smoothed_dx * 0.4 + dx * 0.6;
    smoothed_dy = smoothed_dy * 0.4 + dy * 0.6;

    if (abs(smoothed_dx) < 1.5 && abs(smoothed_dy) < 1.5) {
      smoothed_dx = 0;
      smoothed_dy = 0;
    }

    int move_x = constrain((int)smoothed_dx, -35, 35);
    int move_y = constrain((int)smoothed_dy, -35, 35);

    if (currentMillis - clickFreezeTime < 150) {
      move_x = 0;
      move_y = 0;
      smoothed_dx = 0;
      smoothed_dy = 0;
    }


    if (move_x != 0 || move_y != 0) {
      mouse->move(move_x, move_y);
    }
  } else {
    smoothed_dx = 0;
    smoothed_dy = 0;
  }

  if (delta != 0) {
    lastMoveTime = currentMillis;   // scrolling counts as activity
    mouse->addScroll(delta);
  }

  delay(10);
}

int readBatteryPercent() {
  // Assumes a 1:1 voltage divider (two equal resistors) from battery to GPIO2.
  // Change the 2.0 multiplier if your divider is different.
  float v = analogReadMilliVolts(battery_read) * 2.0 / 1000.0;
  int pct = (int)((v - 3.3) / (4.2 - 3.3) * 100.0);
  return constrain(pct, 0, 100);
}

int readEncoder() {
  int clk = digitalRead(ENC_CLK);
  int result = 0;

  if (clk != lastClk && millis() - lastTurnTime > 5) {
    lastTurnTime = millis();

    if (clk == LOW) {
      int dt = digitalRead(ENC_DT);
      result = (dt == HIGH) ? 1 : -1;
    }
  }
  lastClk = clk;

  return result;
}

void mpuReadGyro(int16_t &x, int16_t &y, int16_t &z) {
  Wire.beginTransmission(MPU_ADDR);
  Wire.write(0x43);
  Wire.endTransmission(false);
  Wire.requestFrom(MPU_ADDR, 6);

  if (Wire.available() == 6) {
    x = (Wire.read() << 8) | Wire.read();
    y = (Wire.read() << 8) | Wire.read();
    z = (Wire.read() << 8) | Wire.read();
  }
}

int isMoving(int16_t gx, int16_t gy, int16_t gz) {
  int diffX = abs(gx - gx_offset);
  int diffY = abs(gy - gy_offset);
  int diffZ = abs(gz - gz_offset);

  if (diffX > MOVEMENT_THRESHOLD || diffY > MOVEMENT_THRESHOLD || diffZ > MOVEMENT_THRESHOLD) {
    return 1;
  }
  return 0;
}

void checkIdle(int16_t gx, int16_t gy, int16_t gz) {
  if (isMoving(gx, gy, gz)) {
    lastMoveTime = millis();
    alreadyReportedIdle = false;
  } else {
    if (!alreadyReportedIdle && (millis() - lastMoveTime > IDLE_TIMEOUT)) {
      Serial.println("Idle 15s - going to sleep");
      Serial.flush();

      // Wakeup button must be released before sleeping
      while (digitalRead(deep_sleep_wakeup_pin) == LOW) {
        delay(10);
      }
      delay(50);

      esp_deep_sleep_enable_gpio_wakeup(1ULL << deep_sleep_wakeup_pin, ESP_GPIO_WAKEUP_GPIO_LOW);
      esp_deep_sleep_start();
      // chip resets on wake
    }
  }
}