/*
  Li-Fi Text Communication (two-way, underwater)
  ----------------------------------------------
  Sends text from one Arduino to another by switching an LED on and off
  (intensity modulation / On-Off Keying). The other side reads the light
  with an LDR and shows the message on an OLED display.

  Upload this same sketch to BOTH Arduinos. Each node has:
    - an LED (transmitter)
    - an LDR in a voltage divider (receiver)
    - a 128x64 SSD1306 OLED (I2C) to show messages

  How to use:
    Open the Serial Monitor (9600 baud, "Newline" line ending),
    type a message and press Enter. It is sent over light and
    appears on the other node's OLED.

  Each message starts with a preamble: the LED stays ON for PREAMBLE_MS.
  The receiver measures how bright that is and sets its threshold halfway
  between dark and bright, so it works with weak light (water, distance)
  and with slow LDRs.

  Then each character is sent as a frame (UART-style):
    [start bit = LED ON] [8 data bits, LSB first] [stop bits = LED OFF]
  The message ends with a newline character.
*/

#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

// ---------- Pins ----------
const uint8_t LED_PIN = 8;    // LED (through a 220 ohm resistor or a transistor)
const uint8_t LDR_PIN = A0;   // LDR + 10k divider

// ---------- Tuning ----------
const unsigned int BIT_MS = 40;      // time per bit. LDRs are slow: raise this if you get wrong letters
const unsigned int PREAMBLE_MS = 200; // LED ON at the start of each message (for calibration)
const int THRESHOLD_MARGIN = 60;     // how much brighter than ambient counts as "light detected"
const uint8_t MAX_MSG = 63;          // longest message (characters)

// ---------- OLED ----------
const uint8_t SCREEN_W = 128;
const uint8_t SCREEN_H = 64;
Adafruit_SSD1306 display(SCREEN_W, SCREEN_H, &Wire, -1);

// ---------- State ----------
int ambient = 0;
int threshold = 0;

bool inMessage = false;            // true between a preamble and the end of the message
unsigned long lastByteTime = 0;

char rxBuf[MAX_MSG + 1];   // message being received
uint8_t rxLen = 0;
char lastRx[MAX_MSG + 1] = "";

char txBuf[MAX_MSG + 1];   // message typed in Serial Monitor
uint8_t txLen = 0;
char lastTx[MAX_MSG + 1] = "";

unsigned long lastAmbientUpdate = 0;

void showScreen();   // defined further down

// ---------------------------------------------------------------
// Receiver helpers
// ---------------------------------------------------------------
bool lightOn() {
  return analogRead(LDR_PIN) > threshold;
}

// Threshold used while waiting for a new message
void setIdleThreshold() {
  threshold = ambient + THRESHOLD_MARGIN;
}

// Measure room/water light with our own LED off and set the threshold
void calibrate() {
  digitalWrite(LED_PIN, LOW);
  long sum = 0;
  for (int i = 0; i < 50; i++) {
    sum += analogRead(LDR_PIN);
    delay(5);
  }
  ambient = sum / 50;
  setIdleThreshold();
  Serial.print(F("Calibrated. Ambient = "));
  Serial.print(ambient);
  Serial.print(F(", threshold = "));
  Serial.println(threshold);
}

// Slowly follow changes in ambient light while the link is idle
void trackAmbient() {
  if (millis() - lastAmbientUpdate < 50) return;
  lastAmbientUpdate = millis();
  int reading = analogRead(LDR_PIN);
  if (reading < threshold) {
    ambient = (ambient * 15 + reading + 8) / 16;
    setIdleThreshold();
  }
}

// Called when light first appears while idle: this should be a preamble.
// Measures the "LED ON" brightness and puts the threshold in the middle.
bool readPreamble() {
  delay(PREAMBLE_MS / 2);
  long sum = 0;
  for (int i = 0; i < 10; i++) {
    sum += analogRead(LDR_PIN);
    delay(2);
  }
  int onLevel = sum / 10;
  if (onLevel < ambient + THRESHOLD_MARGIN) return false;   // too weak / just a flicker

  threshold = (ambient + onLevel) / 2;

  // wait for the preamble to end
  unsigned long start = millis();
  while (lightOn()) {
    if (millis() - start > PREAMBLE_MS * 2) return false;   // light stuck on
  }
  delay(BIT_MS);   // skip the fading tail so it is not mistaken for a start bit
  return true;
}

// Called right after a start bit (light turned on) is seen.
// Samples each bit in its middle. Returns false on a framing error.
bool readByte(uint8_t &b) {
  delay(BIT_MS / 2);            // move to the middle of the start bit
  if (!lightOn()) return false; // it was just a flicker

  b = 0;
  for (uint8_t i = 0; i < 8; i++) {
    delay(BIT_MS);
    if (lightOn()) b |= (1 << i);
  }

  delay(BIT_MS);                // middle of the stop bit
  return !lightOn();            // stop bit must be OFF
}

// After an error, wait for the light to go off. If it stays on
// (for example a torch or sunlight), give up and recalibrate.
void recoverFromError() {
  unsigned long start = millis();
  while (lightOn()) {
    if (millis() - start > 500) {
      inMessage = false;
      calibrate();
      return;
    }
  }
}

// Show whatever was received (complete or cut off)
void finishMessage() {
  rxBuf[rxLen] = '\0';
  strcpy(lastRx, rxBuf);
  rxLen = 0;
  inMessage = false;
  setIdleThreshold();
  Serial.print(F("Received: "));
  Serial.println(lastRx);
  showScreen();
}

// ---------------------------------------------------------------
// Transmitter helpers
// ---------------------------------------------------------------
void sendByte(uint8_t b) {
  digitalWrite(LED_PIN, HIGH);          // start bit
  delay(BIT_MS);
  for (uint8_t i = 0; i < 8; i++) {     // data bits, LSB first
    digitalWrite(LED_PIN, (b >> i) & 1);
    delay(BIT_MS);
  }
  digitalWrite(LED_PIN, LOW);           // stop bits + small gap
  delay(BIT_MS * 2);
}

void sendMessage(const char *msg) {
  digitalWrite(LED_PIN, HIGH);          // preamble: receiver calibrates on this
  delay(PREAMBLE_MS);
  digitalWrite(LED_PIN, LOW);
  delay(BIT_MS * 3);                    // let the LDR settle back to dark
  for (uint8_t i = 0; msg[i] != '\0'; i++) {
    sendByte((uint8_t)msg[i]);
  }
  sendByte('\n');                       // end of message
}

// ---------------------------------------------------------------
// Display
// ---------------------------------------------------------------
void showScreen() {
  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);

  display.setCursor(0, 0);
  display.println(F("Li-Fi Link"));
  display.drawLine(0, 9, SCREEN_W - 1, 9, SSD1306_WHITE);

  display.setCursor(0, 12);
  display.print(F("RX: "));
  display.println(lastRx);

  display.setCursor(0, 40);
  display.print(F("TX: "));
  display.println(lastTx);

  display.display();
}

// ---------------------------------------------------------------
void setup() {
  pinMode(LED_PIN, OUTPUT);
  digitalWrite(LED_PIN, LOW);
  Serial.begin(9600);

  if (!display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
    Serial.println(F("OLED not found. Check wiring / I2C address."));
  }

  calibrate();
  showScreen();
  Serial.println(F("Type a message and press Enter to send it."));
}

void loop() {
  // 1) Receive
  if (lightOn()) {
    if (!inMessage) {
      // first light of a new message = preamble
      if (readPreamble()) {
        inMessage = true;
        rxLen = 0;
        lastByteTime = millis();
      } else {
        setIdleThreshold();
        recoverFromError();
      }
    } else {
      // inside a message: light = start bit of the next character
      uint8_t c;
      bool ok = readByte(c);
      lastByteTime = millis();
      if (ok && c == '\n') {
        finishMessage();
      } else if (rxLen < MAX_MSG) {
        rxBuf[rxLen++] = ok ? (char)c : '?';   // '?' marks a corrupted character
        if (!ok) recoverFromError();
      }
    }
  } else if (inMessage && millis() - lastByteTime > 20UL * BIT_MS) {
    finishMessage();            // signal lost: show the cut-off message
  } else if (!inMessage) {
    trackAmbient();
  }

  // 2) Transmit: collect a line from the Serial Monitor, then send it
  while (Serial.available()) {
    char ch = Serial.read();
    if (ch == '\r') continue;
    if (ch == '\n') {
      if (txLen > 0) {
        txBuf[txLen] = '\0';
        Serial.print(F("Sending: "));
        Serial.println(txBuf);
        sendMessage(txBuf);
        strcpy(lastTx, txBuf);
        txLen = 0;
        showScreen();
      }
    } else if (txLen < MAX_MSG) {
      txBuf[txLen++] = ch;
    }
  }
}
