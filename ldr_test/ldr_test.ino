/*
  LDR test / alignment helper
  Prints the LDR reading so you can align the LED and LDR and pick
  THRESHOLD_MARGIN. Open Serial Plotter (9600 baud) to see it live.
  The difference between "LED off" and "LED on" should be well above 60.
*/

const uint8_t LDR_PIN = A0;

void setup() {
  Serial.begin(9600);
}

void loop() {
  Serial.println(analogRead(LDR_PIN));
  delay(20);
}
