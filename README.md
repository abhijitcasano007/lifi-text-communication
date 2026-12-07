# Li-Fi Text Communication (Underwater, Two-Way)

Two Arduinos send text messages to each other using visible light. A message is sent by switching an LED on and off (changing light intensity). The other side picks up the light with an LDR, decodes it and shows the message on an OLED display. The link was tested underwater at distances under 1 metre.

> Originally built as a 3rd-semester team project at Christ University (2025). The original code was lost, so this repo is a rewrite of the same design.

## How it works

1. You type a message in the Serial Monitor of one node.
2. The LED first stays on for 200 ms (preamble). The receiver measures how bright this is and sets its threshold halfway between dark and bright, so weak light (water, distance) and slow LDRs still work.
3. Each character is then sent as a frame of light pulses (On-Off Keying):
   - start bit: LED **on**
   - 8 data bits: LED on = 1, off = 0
   - stop bits: LED **off**
4. The receiving node reads the LDR in the middle of each bit and compares it with the threshold.
5. When the end-of-message character arrives, the text is shown on the OLED. Corrupted characters show as `?`, and if the signal is lost the cut-off message is shown.

While idle, the receiver keeps tracking the ambient light, so it still works when the room or water brightness changes.

## Hardware (per node)

| Part | Qty |
|---|---|
| Arduino Uno | 1 |
| Bright white LED + 220 Ω resistor | 1 |
| LDR + 10 kΩ resistor | 1 |
| 0.96" SSD1306 OLED (128×64, I2C) | 1 |
| Breadboard, jumper wires | – |

Two nodes are needed for a two-way link.

## Wiring

| Part | Arduino pin |
|---|---|
| LED (+) → 220 Ω → | D8 |
| LED (−) | GND |
| LDR | between 5V and A0 |
| 10 kΩ | between A0 and GND |
| OLED VCC / GND | 5V / GND |
| OLED SDA / SCL | A4 / A5 |

Each LED points at the other node's LDR. For underwater use, put the LED and LDR in clear waterproof casings.

## Setup

1. Install the **Adafruit SSD1306** and **Adafruit GFX** libraries from the Arduino Library Manager.
2. Upload `lifi_transceiver/lifi_transceiver.ino` to both Arduinos.
3. Open the Serial Monitor at 9600 baud with **Newline** line ending.
4. Type a message and press Enter.

`ldr_test/ldr_test.ino` prints raw LDR readings, which helps with aligning the LED and LDR.

## Challenges

- **Signal loss:** weak or scattered light (especially in water) made messages come out cut off or as random characters.
- **Alignment:** even a small misalignment between the LED and LDR broke messages.
- **LDR speed:** LDRs react slowly (and fade out slower than they light up), so the data rate is low. Raise `BIT_MS` if letters come out wrong.

These were handled by testing and tuning the light intensity, the bit time and the threshold.

## Simulation

`simulation/sim.cpp` runs the real sketch on two virtual Arduinos on a PC. It models the LDR's slow response, sensor noise and weak light, and checks that messages arrive correctly in both directions.

```
cd simulation
g++ -O2 -std=c++17 -I mock -o sim sim.cpp
./sim 10 30 400 5      # LDR rise/fall time (ms), light swing (ADC counts), noise
```

Results with the default `BIT_MS = 40` (20 messages each):

| LDR rise / fall (ms) | Light swing | Result |
|---|---|---|
| 2 / 5 | strong (400) | 20/20 |
| 5 / 15 | strong (400) | 20/20 |
| 10 / 30 | strong (400) | 20/20 |
| 5 / 15 | weak (120) | 20/20 |
| 10 / 30 | weak (120) | 2/20 → 10/10 with `BIT_MS = 80` |
| 20 / 60 | strong (400) | 0/20 → 10/10 with `BIT_MS = 80` |

## Possible improvements

- Use a photodiode or phototransistor instead of an LDR for much higher speed
- Add a checksum to detect corrupted messages
- Use a lens to focus the light and increase range
