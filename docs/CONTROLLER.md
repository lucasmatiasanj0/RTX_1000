# RTX-1000 hardware controller (Arduino Leonardo)

Real knobs and buttons for the RTX-1000 app. The Leonardo is a **USB MIDI
controller**: it reads the controls about 1,000 times a second and sends MIDI
to the app over USB. The app does all the audio. rekordbox keeps the DDJ-FLX4.

```
 knobs + buttons ──► Arduino Leonardo ──USB MIDI──► RTX-1000.exe ──► FLX4 / speakers
```

## Parts (first version, about $40–100 on top of the Leonardo)

| Qty | Part | Notes |
|---|---|---|
| 1 | Arduino Leonardo | You have it. Any ATmega32U4 board (Micro, Pro Micro) works with the same sketch, but the pin numbers may change. |
| 5 | 10 kΩ **linear (B10K)** potentiometer | Isolate LOW / MID / HI, FX amount, master wet/dry |
| 1 | 10 kΩ linear pot, ideally with a **centre detent** | Scene FX knob. A detent makes the centre (no effect) easy to find. Use a big knob cap. |
| 13 | Momentary push button (normally open) | 12 mm tactile or 24/30 mm arcade buttons. A big one for RELEASE. |
| 6 | Knob caps | To fit your pots' shafts (6 mm D-shaft or knurled) |
| — | Hook-up wire, breadboard or perfboard, USB cable | A breadboard is fine for the first test |
| 1 | Enclosure (optional) | Project box or laser-cut panel |

No resistors are needed: the buttons use the Leonardo's built-in pull-ups.

## Wiring

**Knobs:** each pot has 3 legs.
- One outer leg goes to **5V** and the other outer leg to **GND**.
- The middle leg (the wiper) goes to its analog pin.
- If a knob works backwards, swap its two outer legs.

**Buttons:** one leg goes to the digital pin, the other leg to **GND**.

| Pin | Control | Sends (MIDI channel 1) |
|---|---|---|
| A0 | Isolate LOW knob | CC 20 |
| A1 | Isolate MID knob | CC 21 |
| A2 | Isolate HI knob | CC 22 |
| A3 | Isolate FX amount knob (centre = off) | CC 23 |
| A4 | **Scene FX knob** (left = Break Down, centre = off, right = Build Up) | CC 24 |
| A5 | Master wet/dry knob | CC 25 |
| D2 | FX ON (true bypass) | note 36 |
| D3 | TAP tempo | note 37 |
| D4 | Isolate ON | note 38 |
| D5 | LOW band FX select | note 39 |
| D6 | MID band FX select | note 40 |
| D7 | HI band FX select | note 41 |
| D8 | Scene FX ON | note 42 |
| D9 | AUTO BUILD | note 43 |
| D10 | AUTO BREAK | note 44 |
| D11 | Isolate effect: next | note 45 |
| D12 | Build Up effect: next | note 46 |
| D13 | Break Down effect: next | note 47 |
| D0 | **RELEASE** (fires the Release FX; Isolate, Scene and X-Pad return to neutral) | note 48 |

The knob centres (CC 62–66) snap to exactly "no effect" or 0 dB, so a physical
knob reliably lands on the bit-identical centre. Buttons act when pressed;
releases are ignored.

The map lives in `src/control/MidiMap.h` in the app and at the top of the
sketch. Keep the two in sync if you change it. Full MIDI learn (map any control
yourself) comes in roadmap step 11.

## Flash the Leonardo

1. Install the **Arduino IDE** from arduino.cc.
2. **Tools → Manage Libraries…**, search for **MIDIUSB** (by Arduino) and install it.
3. Open `hardware/leonardo/RTX1000_Controller/RTX1000_Controller.ino`.
4. **Tools → Board → Arduino AVR Boards → Arduino Leonardo**, and select its COM port under **Tools → Port**.
5. Click **Upload**.

After uploading, Windows shows a new MIDI device called **Arduino Leonardo**.
It needs no driver.

## Use it with the app

1. Plug in the Leonardo and start `RTX-1000.exe`. The app **enables the
   controller automatically** (it looks for a MIDI device named Leonardo,
   Arduino or RTX, and checks again every 2 seconds if you plug it in later).
2. The status line at the bottom shows `Arduino Leonardo`, plus `[MIDI]` while
   messages arrive. Turn a knob: the on-screen knob should follow.
3. About 1.5 s after power-up, the Leonardo sends every knob's position once,
   so the app matches the hardware.

> **Don't enable the Leonardo in rekordbox.** On Windows, a MIDI device can
> usually be open in only one program at a time. If rekordbox grabs it, the
> RTX-1000 app can't receive from it.

## Troubleshooting

| Problem | Fix |
|---|---|
| No `Arduino Leonardo` in the status line | Check the USB cable carries data (some are charge-only). Close other programs that may hold the MIDI port, such as rekordbox or a DAW. Try **Options → Audio/MIDI Settings** and tick it manually. |
| A knob jitters or the app flickers | Raise `POT_HYSTERESIS` in the sketch (e.g. 6 → 10), keep pot wires short, and twist the 5V/GND/wiper wires together. |
| A knob goes the wrong way | Swap the pot's two outer legs. |
| A button triggers twice | Raise `DEBOUNCE_MS` (e.g. 5 → 15). |
| The Scene knob never quite reaches centre | Use a centre-detent pot. The app also treats CC 62–66 as exact centre. |
| Knob position and on-screen knob disagree after using the mouse | Turn the hardware knob: the app jumps to the hardware position. Soft takeover is planned for step 11. |

## Coming next

- X-Pad touch strip: a 100–200 mm membrane "SoftPot" on a free analog pin
  (A6–A11 are on D4, D6, D8, D9, D10, D12, so the buttons would move).
- LEDs that follow the app (e.g. AUTO BUILD blinking while it ramps). This
  needs MIDI from the app back to the Leonardo, so it comes with step 11.
