#include <Arduino.h>
#include <Wire.h>
#include <SPI.h>
#include <DHT.h>
#include <ESP32Servo.h>
#include <Adafruit_GFX.h>
#include <LiquidCrystal_I2C.h>
#include <Adafruit_ILI9341.h>
#define BLYNK_TEMPLATE_ID "TMPL6H-C-8oW9"
#define BLYNK_TEMPLATE_NAME "Smart Classroom"
#define BLYNK_AUTH_TOKEN "YOUR_BLYNK_AUTH_TOKEN"
#define BLYNK_PRINT Serial

#include <WiFi.h>
#include <BlynkSimpleEsp32.h>

char ssid[] = "Wokwi-GUEST";
char pass[] = "";


BlynkTimer timer;

// ESP32-WROOM-32; no WiFi or Blynk
constexpr int DHT_PIN=4, LDR_PIN=34, PIR_PIN=27, BUTTON_PIN=32, POT_PIN=35;
constexpr int LIGHT_PIN=25, AC_PIN=26, SERVO_PIN=33, BUZZER_PIN=13;
constexpr int TFT_CS=5, TFT_DC=16, TFT_RST=17;
float AC_TARGET=26.0, ALARM_TEMP=50.0,DOOR_THRESHOLD=50.0;
int LIGHT_TARGET=70;
unsigned long LIGHT_TIMEOUT=20000UL;
// Wokwi photoresistor module AO decreases as light increases.
constexpr bool LDR_HIGH_IS_BRIGHT=false;
DHT dht(DHT_PIN,DHT22);
Servo curtain;
LiquidCrystal_I2C lcd(0x27, 20, 4);
Adafruit_ILI9341 tft(TFT_CS,TFT_DC,TFT_RST);
float temperature=NAN, humidity=NAN;
int brightness=0;
bool motion=false, ac=false, light=false, curtainOpen=false, alarmState=false,doorOpen = false,classroomOccupied = false;
bool valid=false;
bool lastRaw=HIGH, stableButton=HIGH;
unsigned long buttonChanged=0, lastMotion=0, lastDht=0, lastFast=0,doorPercent = 0;
const uint16_t INK=0x1925, MUTED=0x632C, PANEL=0xF79E, GREEN=0x2388, RED=0xB2A4;
String classroomName = "BK 1",currentSubject = "MICROCONTROLLER";
bool acManualMode = false;
bool lightManualMode = false;
bool acManualState = false;
bool lightManualState = false;

void textAt(int x,int y,const String &s,uint8_t size,uint16_t color){
  tft.setTextSize(size); tft.setTextColor(color); tft.setCursor(x,y); tft.print(s);
}
// Cache the rendered string AND color. Only erase the changed field.
struct Field {
  int x, y, w, h;
  uint8_t size;
  String previous;
  uint16_t previousColor;
  bool drawn;
};

Field fields[] = {
  // 0: Temperature
  {10, 73, 145, 20, 2, "", 0, false},
  // 1: Humidity
  {170, 73, 140, 20, 2, "", 0, false},
  // 2: Brightness
  {10, 112, 145, 20, 2, "", 0, false},
  // 3: Motion
  {170, 112, 140, 20, 2, "", 0, false},
  // 4: Aircond
  {14, 191, 88, 16, 2, "", 0, false},
  // 5: Light
  {116, 191, 88, 16, 2, "", 0, false},
  // 6: Curtain
  {218, 191, 88, 16, 2, "", 0, false},
  // 7: Classroom Availability
  {216, 9, 94, 22, 1, "", 0, false},
  // 8: System Recommendation
  {10, 226, 300, 12, 1, "", 0, false},
  // 9: Classroom Name
  {10, 9, 200, 24, 3, "", 0, false},
  // 10: Current Subject
  {10, 36, 300, 12, 1, "", 0, false},
  // 11: Door Percentage
  {10, 151, 145, 20, 2, "", 0, false},
  // 12: Door Status
  {170, 151, 140, 20, 2, "", 0, false}
};


void updateField(int i, const String &value,uint16_t color = INK) {
  Field &f = fields[i];
  // Do not refresh unchanged values
  if (f.drawn &&f.previous == value &&f.previousColor == color) {
    return;
  }
  uint16_t background = ILI9341_WHITE;
  // Aircond, Light and Curtain panels
  if (i >= 4 && i <= 6) {background = PANEL;
  }
  // Classroom availability background
  if (i == 7) {background = classroomOccupied? 0xF6FB: 0xE7F0;
  }
  // Clear only the changed field
  tft.fillRect(f.x, f.y, f.w, f.h, background);

  // Prevent text from exceeding field width
  String displayValue = value;
  int maxChars = f.w / (6 * f.size);
  if (displayValue.length() > maxChars) {
    displayValue =displayValue.substring(0, maxChars);
  }
  int textX = f.x;
  int textY = f.y;
  // Centre classroom availability text
  if (i == 7) {
    textX = f.x +(f.w - displayValue.length() * 6) / 2;
    textY = f.y + 7;
  }
  textAt(textX, textY,displayValue, f.size, color);
  f.previous = value;
  f.previousColor = color;
  f.drawn = true;
}

void drawDashboard() {
  // Full screen refresh only at startup
  tft.fillScreen(ILI9341_WHITE);
  tft.setTextWrap(false);
  // Classroom name and subject divider
  tft.drawFastHLine(10, 53, 300, 0xDEFB);
  // ===== Environmental Sensors =====
  textAt(10, 59,"Temperature", 1, MUTED);
  textAt(170, 59,"Humidity", 1, MUTED);
  textAt(10, 98,"Brightness", 1, MUTED);
  textAt(170, 98, "Motion", 1, MUTED);
  // ===== Door Monitoring =====
  textAt(10, 137,"Door Position", 1, MUTED);
  textAt(170, 137,"Door Status", 1, MUTED);
  // ===== Device Status Panels =====
  for (int i = 0; i < 3; i++) {
    tft.fillRoundRect( 8 + i * 102,175,100,35,5,PANEL);
  }
  textAt(14, 179,"Aircond", 1, MUTED);
  textAt(116, 179,"Light", 1, MUTED);
  textAt(218, 179,"Curtain", 1, MUTED);
  // ===== Recommendation =====
  textAt(10, 215,"System Recommendation",1, INK);
}

void updateTFT() {
// ===== Classroom Information =====
updateField(9, classroomName, INK);
updateField(10, currentSubject, MUTED);
// ===== Temperature =====
updateField(0,valid ? String(temperature, 1) + " C": "ERROR",!valid || alarmState ? RED : INK);
// ===== Humidity =====
updateField(1,valid ? String(humidity, 1) + " %": "ERROR",valid ? INK : RED);
// ===== Brightness =====
updateField(2,String(brightness) + " %");
// ===== Motion =====
updateField(3,motion ? "Detected" : "None",motion ? GREEN : MUTED);
// ===== Aircond =====
updateField(4,ac ? "ON" : "OFF",ac ? GREEN : MUTED);
// ===== Room Light =====
updateField(5,light ? "ON" : "OFF",light ? GREEN : MUTED);
// ===== Curtain =====
updateField(6,curtainOpen ? "OPEN" : "CLOSED",curtainOpen ? GREEN : MUTED);
// ===== Classroom Availability =====
updateField(7,classroomOccupied? "OCCUPIED": "AVAILABLE",classroomOccupied ? RED : GREEN);
// ===== Door Percentage =====
updateField(11,String(doorPercent) + " %");
// ===== Door Status =====
updateField(12,doorOpen ? "OPEN" : "CLOSED",doorOpen ? GREEN : MUTED);
// ===== System Recommendation =====
String advice;
if (!valid) {advice = "Check DHT22 connection.";}
else if (alarmState) {advice = "Warning: High temperature!";}
else if (!classroomOccupied) {advice = "Classroom is available for use.";}
else if (ac) {advice = "Classroom occupied. Cooling active.";}
else if (light) {advice = "Classroom occupied. Lighting active.";}
else {advice = "Classroom is currently in use.";}
updateField(8,advice,(!valid || alarmState) ? RED : MUTED);}

void updateLCD() {
  static String previousStatus = "";
  String status = classroomOccupied? "OCCUPIED": "AVAILABLE";
  // Only update when status changes
  if (status == previousStatus) {
    return;
  }
  previousStatus = status;
  lcd.clear();
  lcd.setCursor(2, 0);
  lcd.print("CLASSROOM STATUS");
  int startX = (20 - status.length()) / 2;
  lcd.setCursor(startX, 2);
  lcd.print(status);
}

void checkButton(unsigned long now) {

  bool raw = digitalRead(BUTTON_PIN);

  if (raw != lastRaw) {
    lastRaw = raw;
    buttonChanged = now;
  }

  if (now - buttonChanged >= 40 &&
      raw != stableButton) {

    stableButton = raw;

    if (raw == LOW) {

      curtainOpen = !curtainOpen;

      curtain.write(curtainOpen ? 90 : 0);

      if (Blynk.connected()) {
        Blynk.virtualWrite(V21, curtainOpen ? 1 : 0);
      }
    }
  }
}

void readDHT(){
  float t=dht.readTemperature(), h=dht.readHumidity();
  valid=!isnan(t)&&!isnan(h);
  if(valid){temperature=t;humidity=h;}
}
void detectClassroom() {
  int potRaw = analogRead(POT_PIN);
  doorPercent = map(potRaw, 0, 4095, 0, 100);
  doorOpen = doorPercent > DOOR_THRESHOLD;
  if (motion) {
    // Motion detected inside classroom
    classroomOccupied = true;
  } else if (doorOpen && !motion) {
    // Door open and no motion
    classroomOccupied = false;
  }
}

void control(unsigned long now) {

  // ===== Motion Detection =====
  motion = digitalRead(PIR_PIN) == HIGH;

  detectClassroom();

  if (motion) {
    lastMotion = now;
  }

  // ===== Brightness Detection =====
  int raw = analogRead(LDR_PIN);

  brightness = constrain(
    (raw * 100 + 2047) / 4095,
    0,
    100
  );

  if (!LDR_HIGH_IS_BRIGHT) {
    brightness = 100 - brightness;
  }

  // ===== Aircond Control =====

  if (acManualMode) {

    // Remote Manual Control
    ac = acManualState;

  } else {

    // Automatic Control
    ac = valid &&
         classroomOccupied &&
         temperature >= AC_TARGET;
  }

  digitalWrite(
    AC_PIN,
    ac ? HIGH : LOW
  );

  // ===== Light Control =====

  if (lightManualMode) {

    // Remote Manual Control
    light = lightManualState;

  } else {

    // Automatic Control
    if (brightness >= LIGHT_TARGET) {

      light = false;

    } else if (motion) {

      light = true;

    } else if (now - lastMotion >= LIGHT_TIMEOUT) {

      light = false;
    }
  }

  digitalWrite(
    LIGHT_PIN,
    light ? HIGH : LOW
  );

  // ===== High Temperature Alarm =====

  bool nextAlarm =
    valid && temperature >= ALARM_TEMP;

  if (nextAlarm != alarmState){

    alarmState = nextAlarm;

    if (alarmState) {

      tone(BUZZER_PIN, 2000);

    }else{
      noTone(BUZZER_PIN);
    }
  }
}

BLYNK_CONNECTED() {
   Serial.println("BLYNK CONNECTED SUCCESSFULLY");
  
  // Synchronise settings
  Blynk.syncVirtual(
    V11, V12, V13,
    V14, V15, V16
  );

  // Synchronise control states
  Blynk.virtualWrite(V17, acManualMode);
  Blynk.virtualWrite(V18, ac);

  Blynk.virtualWrite(V19, lightManualMode);
  Blynk.virtualWrite(V20, light);

  Blynk.virtualWrite(V21, curtainOpen);

  sendToBlynk();
}


void sendToBlynk() {

  if (!Blynk.connected()) {
    return;
  }

  // Environmental data
  if (valid) {

    Blynk.virtualWrite(V0, temperature);
    Blynk.virtualWrite(V1, humidity);
  }

  Blynk.virtualWrite(V2, brightness);

  // Motion
  Blynk.virtualWrite(V3, motion);

  // Door
  Blynk.virtualWrite(V4, doorOpen);

  // Classroom Availability
  Blynk.virtualWrite(
    V5,
    classroomOccupied
      ? "OCCUPIED"
      : "AVAILABLE"
  );

  // Equipment Status
  Blynk.virtualWrite(V6, ac);
  Blynk.virtualWrite(V7, light);
  Blynk.virtualWrite(V8, curtainOpen);

  // Alarm
  Blynk.virtualWrite(V9, alarmState);

  // DHT22 Status
  Blynk.virtualWrite(V10, valid);
}
// ================= SETTINGS =================

// AC Temperature Threshold
BLYNK_WRITE(V11) {
  AC_TARGET = constrain(
    param.asFloat(), 18.0f, 35.0f
  );
}

// Brightness Threshold
BLYNK_WRITE(V12) {
  LIGHT_TARGET = constrain(
    param.asInt(), 0, 100
  );
}

// Alarm Temperature
BLYNK_WRITE(V13) {
  ALARM_TEMP = constrain(
    param.asFloat(), 40.0f, 80.0f
  );
}

// Light Timeout
BLYNK_WRITE(V14) {
  LIGHT_TIMEOUT =
    constrain(param.asInt(), 10, 300) * 1000UL;
}

// Classroom Name
BLYNK_WRITE(V15) {
  String value = param.asStr();
  value.trim();

  if (value.length() > 0) {
    classroomName = value.substring(0, 11);
  }
}

// Current Subject
BLYNK_WRITE(V16) {
  String value = param.asStr();
  value.trim();

  currentSubject = value.substring(0, 50);
}


// ================= REMOTE CONTROL =================

// Aircond Manual Mode
BLYNK_WRITE(V17) {

  acManualMode = param.asInt() == 1;

  if (acManualMode) {
    acManualState = ac;
    Blynk.virtualWrite(V18, acManualState);
  }
}

// Aircond Switch
BLYNK_WRITE(V18) {

  if (acManualMode) {
    acManualState = param.asInt() == 1;
  } else {
    Blynk.virtualWrite(V18, ac);
  }
}

// Light Manual Mode
BLYNK_WRITE(V19) {

  lightManualMode = param.asInt() == 1;

  if (lightManualMode) {
    lightManualState = light;
    Blynk.virtualWrite(V20, lightManualState);
  }
}

// Light Switch
BLYNK_WRITE(V20) {

  if (lightManualMode) {
    lightManualState = param.asInt() == 1;
  } else {
    Blynk.virtualWrite(V20, light);
  }
}

// Curtain Switch
BLYNK_WRITE(V21) {

  curtainOpen = param.asInt() == 1;

  curtain.write(curtainOpen ? 90 : 0);
}

void setup() {

  Serial.begin(115200);
  pinMode(PIR_PIN, INPUT);  pinMode(BUTTON_PIN, INPUT_PULLUP);  pinMode(POT_PIN, INPUT);  pinMode(AC_PIN, OUTPUT);
  pinMode(LIGHT_PIN, OUTPUT);  pinMode(BUZZER_PIN, OUTPUT);
  digitalWrite(AC_PIN, LOW);  digitalWrite(LIGHT_PIN, LOW);  digitalWrite(BUZZER_PIN, LOW);
  analogReadResolution(12);  dht.begin();

  Wire.begin(21, 22);
  lcd.init();
  lcd.backlight();
  lcd.clear();
  SPI.begin(18, 19, 23, 5);
  tft.begin(); tft.setRotation(1);

  drawDashboard();
  curtain.setPeriodHertz(50);
  curtain.attach(SERVO_PIN,500,2400);
  curtain.write(0);  control(millis());
  updateTFT();  updateLCD();
  Blynk.begin(  BLYNK_AUTH_TOKEN,  "Wokwi-GUEST",  "",  "sgp1.blynk.cloud",  80);

  timer.setInterval(2000L,sendToBlynk);
}

void loop() {
  Blynk.run();
  timer.run();
  unsigned long now = millis();
  checkButton(now);
  if (now - lastDht >= 2000UL) {
    lastDht = now;
    readDHT();
  }
  if (now - lastFast >= 100UL) {
    lastFast = now;
    control(now);
    updateTFT();
    updateLCD();
  }
}

