#include <Arduino.h>
#include <Wire.h>
#include <LSM6DSV16XSensor.h>
#include <bluefruit.h>
#include "char_data.h"
#include "dictionary.h"

#define USB_DETECT_ADC PIN_A4
#define BATTERY_ADC    PIN_A3
#define CHRG_ADC       PIN_A6

#define I2C_SDA        13
#define I2C_SCL        14
#define IMU_INT1       12
#define BUTTON         30
#define OLED_EN        31
#define OLED_RES       41
#define OLED_I2C_ADDR  0x3C

TwoWire uPenWire(NRF_TWIM0, NRF_TWIS0, SPIM0_SPIS0_TWIM0_TWIS0_SPI0_TWI0_IRQn, 29, 28);
LSM6DSV16XSensor imu(&uPenWire, LSM6DSV16X_I2C_ADD_L);

BLEDis bledis;
BLEHidAdafruit blehid;

bool imuOn = false, oledOn = false, writing = false, screenOn = true;
uint8_t oledBuffer[512];
uint16_t count = 0;
Pt2D points[400];

char typedText[41] = {0};
uint8_t textLen = 0;

char curWord[17] = {0};
float curWordProbs[16][26];
uint8_t curWordLen = 0;

uint32_t lastActivityMs = 0;
bool blePromptActive = false;
bool bleSentThisIdle = false;
bool autoSpacedThisIdle = false;
bool wakePressOnly = false;
uint32_t bleNoticeUntilMs = 0;
const char* bleNoticeMsg = "";

float q0 = 1.0f, q1 = 0.0f, q2 = 0.0f, q3 = 0.0f;
float bGx = 0, bGy = 0, bGz = 0;
float startX = 0.0f, startY = 0.0f;
float refCos = 1.0f, refSin = 0.0f;

void connectCallback(uint16_t conn_handle) {
  (void)conn_handle;
  screenOn = true;
}

void disconnectCallback(uint16_t conn_handle, uint8_t reason) {
  (void)conn_handle;
  (void)reason;
  screenOn = true;
}

void initBluetoothHID() {
  Bluefruit.begin();
  Bluefruit.setTxPower(4);
  Bluefruit.setName("uPen");
  Bluefruit.Periph.setConnectCallback(connectCallback);
  Bluefruit.Periph.setDisconnectCallback(disconnectCallback);

  bledis.setManufacturer("TheAbsoluteMin");
  bledis.setModel("uPen v2");
  bledis.begin();

  blehid.begin();

  Bluefruit.Advertising.addFlags(BLE_GAP_ADV_FLAGS_LE_ONLY_GENERAL_DISC_MODE);
  Bluefruit.Advertising.addTxPower();
  Bluefruit.Advertising.addAppearance(BLE_APPEARANCE_HID_KEYBOARD);
  Bluefruit.Advertising.addService(blehid);
  Bluefruit.Advertising.addName();
  Bluefruit.Advertising.restartOnDisconnect(true);
  Bluefruit.Advertising.setInterval(32, 244);
  Bluefruit.Advertising.setFastTimeout(30);
  Bluefruit.Advertising.start(0);
}

bool sendToBluetooth(const char* text) {
  if (!Bluefruit.connected()) {
    bleNoticeMsg = "PAIR BT FIRST!";
    bleNoticeUntilMs = millis() + 2000;
    return false;
  }

  for (int i = 0; text[i] != '\0'; i++) {
    blehid.keyPress(text[i]);
    delay(8);
    blehid.keyRelease();
    delay(10);
  }

  textLen = 0;
  typedText[0] = '\0';
  curWordLen = 0;
  curWord[0] = '\0';
  bleNoticeMsg = "SENT VIA BLE!";
  bleNoticeUntilMs = millis() + 2000;
  return true;
}

void appendDisplayChar(char c) {
  if (textLen < 40) {
    typedText[textLen++] = c;
    typedText[textLen] = '\0';
  } else {
    memmove(typedText, typedText + 1, 39);
    typedText[39] = c;
    typedText[40] = '\0';
  }
}

void replaceDisplayWord(const char* newWord, int len) {
  int replaceStart = max(0, (int)textLen - len);
  for (int i = 0; i < len && (replaceStart + i) < 40; i++) {
    typedText[replaceStart + i] = newWord[i];
  }
  typedText[textLen] = '\0';
}

float getCurrentStrokeSpan() {
  if (count < 2) return 0.0f;
  float minX = 1e9f, minY = 1e9f, maxX = -1e9f, maxY = -1e9f;
  for (int i = 0; i < count; i++) {
    if (points[i].x < minX) minX = points[i].x;
    if (points[i].x > maxX) maxX = points[i].x;
    if (points[i].y < minY) minY = points[i].y;
    if (points[i].y > maxY) maxY = points[i].y;
  }
  return max(maxX - minX, maxY - minY);
}

void update6DoF(float gx_dps, float gy_dps, float gz_dps, float ax, float ay, float az, float dt, float Kp) {
  const float DEG2RAD = 0.0174532925f;
  float gx = gx_dps * DEG2RAD;
  float gy = gy_dps * DEG2RAD;
  float gz = gz_dps * DEG2RAD;

  float normA = sqrtf(ax * ax + ay * ay + az * az);
  if (normA > 800.0f && normA < 1200.0f) {
    ax /= normA;
    ay /= normA;
    az /= normA;
    float vx = 2.0f * (q1 * q3 - q0 * q2);
    float vy = 2.0f * (q0 * q1 + q2 * q3);
    float vz = q0 * q0 - q1 * q1 - q2 * q2 + q3 * q3;
    float ex = (ay * vz - az * vy);
    float ey = (az * vx - ax * vz);
    float ez = (ax * vy - ay * vx);
    gx += Kp * ex;
    gy += Kp * ey;
    gz += Kp * ez;
  }

  float qa = q0, qb = q1, qc = q2, qd = q3;
  q0 += 0.5f * (-qb * gx - qc * gy - qd * gz) * dt;
  q1 += 0.5f * ( qa * gx + qc * gz - qd * gy) * dt;
  q2 += 0.5f * ( qa * gy - qb * gz + qd * gx) * dt;
  q3 += 0.5f * ( qa * gz + qb * gy - qc * gx) * dt;

  float normQ = sqrtf(q0 * q0 + q1 * q1 + q2 * q2 + q3 * q3);
  if (normQ > 0.0001f) {
    q0 /= normQ;
    q1 /= normQ;
    q2 /= normQ;
    q3 /= normQ;
  }
}

void getPenTipXY(float* outX, float* outY) {
  float bx = 2.0f * (q1 * q2 - q0 * q3);
  float by = q0 * q0 - q1 * q1 + q2 * q2 - q3 * q3;
  float localForward =  bx * refCos + by * refSin;
  float localRight   = -bx * refSin + by * refCos;
  *outX = (localRight - startX) * 100.0f;
  *outY = (localForward - startY) * 100.0f;
}

void anchorStrokeOrigin() {
  float bx = 2.0f * (q1 * q2 - q0 * q3);
  float by = q0 * q0 - q1 * q1 + q2 * q2 - q3 * q3;
  float horiz = hypotf(bx, by);
  if (horiz > 0.05f) {
    refCos = bx / horiz;
    refSin = by / horiz;
  } else {
    refCos = 1.0f;
    refSin = 0.0f;
  }
  startX = -bx * refSin + by * refCos;
  startY =  bx * refCos + by * refSin;
}

void commandScreen(uint8_t c) {
  uPenWire.beginTransmission(OLED_I2C_ADDR);
  uPenWire.write(0x00);
  uPenWire.write(c);
  uPenWire.endTransmission();
}

void cleanScreen() {
  if (!oledOn) return;
  for (uint8_t p = 0; p < 4; p++) {
    commandScreen(0xB0 + p);
    commandScreen(0x00);
    commandScreen(0x10);
    for (uint8_t col = 0; col < 128; col += 16) {
      uPenWire.beginTransmission(OLED_I2C_ADDR);
      uPenWire.write(0x40);
      uPenWire.write(&oledBuffer[p * 128 + col], 16);
      uPenWire.endTransmission();
    }
  }
}

void screenText(uint8_t x, uint8_t p, const char* s) {
  while (*s && x <= 122) {
    char c = *s++;
    if (c >= 'a' && c <= 'z') c -= 32;
    if (c < 32 || c > 95) c = ' ';
    memcpy(&oledBuffer[p * 128 + x], FONT5X7[c - 32], 5);
    oledBuffer[p * 128 + x + 5] = 0;
    x += 6;
  }
}

void updateScreen() {
  if (!oledOn) return;
  memset(oledBuffer, 0, 512);
  char line[24];

  float batV = ((analogRead(BATTERY_ADC) / 1023.0f) * 3.0f) * 2.0f;
  int batPct = constrain((int)((batV - 3.30f) / (4.20f - 3.30f) * 100.0f), 0, 100);
  bool usbPlugged = (analogRead(USB_DETECT_ADC) > 400);
  bool isCharging = (analogRead(CHRG_ADC) < 300);

  char batStr[10];
  if (usbPlugged && isCharging) snprintf(batStr, sizeof(batStr), "CHARGING");
  else if (usbPlugged)          snprintf(batStr, sizeof(batStr), " CHARGED");
  else                          snprintf(batStr, sizeof(batStr), "    %3d%%", batPct);

  snprintf(line, sizeof(line), "%s  %s  %s",
           writing ? "[*]" : "   ",
           Bluefruit.connected() ? "BT" : "  ",
           batStr);
  screenText(0, 0, line);

  if (textLen == 0 && !writing) {
    screenText(18, 2, "READY TO WRITE");
  } else {
    char row1[22] = {0};
    char row2[22] = {0};
    int l1 = min((int)textLen, 20);
    memcpy(row1, typedText, l1);
    if (textLen < 20) {
      row1[l1] = '_';
      row1[l1 + 1] = '\0';
    } else {
      int l2 = min((int)textLen - 20, 19);
      memcpy(row2, typedText + 20, l2);
      row2[l2] = '_';
      row2[l2 + 1] = '\0';
    }
    screenText(0, 1, row1);
    if (row2[0] != '\0') screenText(0, 2, row2);
  }

  if (millis() < bleNoticeUntilMs) {
    screenText(0, 3, bleNoticeMsg);
  } else if (blePromptActive) {
    screenText(0, 3, Bluefruit.connected() ? "[PRESS TO SEND BLE]" : "[PAIR UPEN IN BT]");
  }

  cleanScreen();
}

void turnOnScreen() {
  if (oledOn) return;
  nrf_gpio_pin_set(OLED_EN);
  delay(20);
  nrf_gpio_cfg_output(OLED_RES);
  nrf_gpio_pin_clear(OLED_RES);
  delay(15);
  nrf_gpio_pin_set(OLED_RES);
  delay(15);

  const uint8_t seq[] = {
    0xAE, 0xA8, 0x1F, 0xAD, 0x40, 0xD3, 0x10, 0xA0, 0xC8, 0xA6, 0x40, 0xA4,
    0x81, 0x10, 0xD9, 0x22, 0xD5, 0x80, 0xDA, 0x10, 0x20, 0x02, 0xDB, 0x30, 0x8D, 0x12
  };
  for (uint8_t b : seq) commandScreen(b);
  delay(100);
  commandScreen(0xAF);
  oledOn = true;
  lastActivityMs = millis();
  updateScreen();
}

void turnOffScreen() {
  if (!oledOn) return;
  commandScreen(0xAE);
  commandScreen(0x8D);
  commandScreen(0x10);
  delay(100);
  oledOn = false;
  blePromptActive = false;
}

void calibrateGyro() {
  memset(oledBuffer, 0, 512);
  screenText(0, 1, "KEEP PEN STILL...");
  screenText(0, 2, "CALIBRATING...");
  cleanScreen();

  double sx = 0, sy = 0, sz = 0;
  int samples = 0;
  for (int i = 0; i < 80; i++) {
    int32_t g[3], a[3];
    if (imu.Get_G_Axes(g) == LSM6DSV16X_OK && imu.Get_X_Axes(a) == LSM6DSV16X_OK) {
      sx += g[0] * 0.001f;
      sy += g[1] * 0.001f;
      sz += g[2] * 0.001f;
      update6DoF(0, 0, 0, (float)a[0], (float)a[1], (float)a[2], 0.01f, 20.0f);
      samples++;
    }
    delay(10);
  }
  if (samples > 0) {
    bGx = sx / samples;
    bGy = sy / samples;
    bGz = sz / samples;
  }
}

void setup() {
  nrf_gpio_cfg_output(OLED_EN);
  nrf_gpio_pin_clear(OLED_EN);
  nrf_gpio_cfg_input(BUTTON, NRF_GPIO_PIN_PULLUP);
  nrf_gpio_cfg_input(IMU_INT1, NRF_GPIO_PIN_NOPULL);

  analogReference(AR_INTERNAL_3_0);
  analogReadResolution(10);
  pinMode(USB_DETECT_ADC, INPUT);
  pinMode(BATTERY_ADC, INPUT);
  pinMode(CHRG_ADC, INPUT);

  uPenWire.begin();
  NRF_TWIM0->ENABLE = 0;
  NRF_TWIM0->PSEL.SDA = I2C_SDA;
  NRF_TWIM0->PSEL.SCL = I2C_SCL;
  NRF_TWIM0->ENABLE = 6;
  uPenWire.setClock(400000);

  turnOnScreen();
  initRecognizer();
  initBluetoothHID();

  uint8_t id = 0;
  if (imu.begin() == LSM6DSV16X_OK && imu.ReadID(&id) == LSM6DSV16X_OK && id == 0x70) {
    imu.Enable_X();
    imu.Enable_G();
    imu.Set_X_ODR(120.0f);
    imu.Set_G_ODR(120.0f);
    imu.Set_X_FS(4);
    imu.Set_G_FS(2000);
    calibrateGyro();
    imuOn = true;
    lastActivityMs = millis();
    updateScreen();
  }
}

void loop() {
  static uint32_t lastUs = 0, lastBatMs = 0, ignoreUntilMs = 0, lastShakeMs = 0;
  static bool wasDown = false;
  uint32_t nowMs = millis();

  bool down = wasDown;
  if (nowMs >= ignoreUntilMs) {
    bool rawDown = (nrf_gpio_pin_read(BUTTON) == 0);
    if (rawDown != wasDown) {
      down = rawDown;
      ignoreUntilMs = nowMs + 25;
    }
  }

  if (down && !wasDown) {
    lastActivityMs = nowMs;

    if (!oledOn) {
      turnOnScreen();
      wakePressOnly = true;
      writing = false;
    } else if (blePromptActive) {
      if (sendToBluetooth(typedText)) {
        bleSentThisIdle = true;
      }
      blePromptActive = false;
      wakePressOnly = true;
      writing = false;
      screenOn = true;
    } else {
      wakePressOnly = false;
      writing = true;
      blePromptActive = false;
      count = 0;
      screenOn = true;
      anchorStrokeOrigin();
    }
  }

  if (!down && wasDown) {
    lastActivityMs = nowMs;

    if (wakePressOnly) {
      wakePressOnly = false;
    } else if (writing) {
      writing = false;
      int trim = (count > 22) ? 3 : 0;
      int sn = count - (trim * 2);
      float span = getCurrentStrokeSpan();

      if (sn >= 8 && span >= 1.5f) {
        float conf = 0.0f;
        float probs[26];
        char pred = classifyStrokeProbs(points + trim, sn, &conf, probs);
        if (pred >= 'a' && pred <= 'z') {
          if (curWordLen < 16) {
            curWord[curWordLen] = pred;
            memcpy(curWordProbs[curWordLen], probs, sizeof(probs));
            curWordLen++;
            curWord[curWordLen] = '\0';
          }
          appendDisplayChar(pred);
          autoSpacedThisIdle = false;
          bleSentThisIdle = false;
        }
      }
      count = 0;
      screenOn = true;
    }
  }
  wasDown = down;

  if (oledOn && !down) {
    uint32_t idleMs = nowMs - lastActivityMs;

    if (idleMs >= 3000 && !autoSpacedThisIdle && textLen > 0) {
      autoSpacedThisIdle = true;
      if (curWordLen > 0) {
        autocorrectWord(curWord, curWordLen, curWordProbs);
        replaceDisplayWord(curWord, curWordLen);
        curWordLen = 0;
        curWord[0] = '\0';
      }
      if (typedText[textLen - 1] != ' ') {
        appendDisplayChar(' ');
      }
      screenOn = true;
    }

    if (idleMs >= 15000 && !blePromptActive && !bleSentThisIdle && textLen > 0) {
      blePromptActive = true;
      screenOn = true;
    }

    if (idleMs >= 30000) {
      turnOffScreen();
    }
  }

  uint32_t nowUs = micros();
  if (imuOn && (nowUs - lastUs >= 10000)) {
    float dt = (nowUs - lastUs) * 1e-6f;
    if (dt > 0.05f) dt = 0.01f;
    lastUs = nowUs;

    int32_t g[3], a[3];
    imu.Get_G_Axes(g);
    imu.Get_X_Axes(a);
    float gx = (g[0] * 0.001f) - bGx;
    float gy = (g[1] * 0.001f) - bGy;
    float gz = (g[2] * 0.001f) - bGz;
    update6DoF(gx, gy, gz, (float)a[0], (float)a[1], (float)a[2], dt, writing ? 0.15f : 2.0f);

    if (writing && count < 400) {
      float wx = 0.0f, wy = 0.0f;
      getPenTipXY(&wx, &wy);
      points[count++] = {wx, wy};
    }

    float normA = sqrtf((float)a[0] * a[0] + (float)a[1] * a[1] + (float)a[2] * a[2]);
    if (!down && !writing && oledOn && (normA > 1850.0f || normA < 350.0f) && (nowMs - lastShakeMs > 650)) {
      lastShakeMs = nowMs;
      lastActivityMs = nowMs;
      blePromptActive = false;
      if (textLen > 0) typedText[--textLen] = '\0';
      if (curWordLen > 0) curWord[--curWordLen] = '\0';
      autoSpacedThisIdle = (textLen == 0 || typedText[textLen - 1] == ' ');
      bleSentThisIdle = false;
      screenOn = true;
    }
  }

  if (oledOn && (screenOn || nowMs - lastBatMs >= 2000)) {
    screenOn = false;
    lastBatMs = nowMs;
    updateScreen();
  }
}
