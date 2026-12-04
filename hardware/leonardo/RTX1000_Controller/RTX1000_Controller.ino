/*
 * RTX-1000 hardware controller for Arduino Leonardo
 * -------------------------------------------------
 * Turns knobs and buttons into USB MIDI for the RTX-1000 app. The Leonardo
 * appears in Windows as a MIDI device named "Arduino Leonardo"; no drivers.
 * The RTX-1000 standalone app enables it automatically when it is plugged in.
 *
 * Wiring (see docs/CONTROLLER.md for the full guide):
 *   Knobs  : 10k linear pots. Outer legs to 5V and GND, middle leg (wiper) to A0..A5.
 *   Buttons: momentary push buttons between the pin and GND. No resistors needed
 *            (the internal pull-ups are used).
 *
 * MIDI map (must match src/control/MidiMap.h in the app), channel 1:
 *   A0 -> CC 20  Isolate LOW        D2  -> note 36  FX ON
 *   A1 -> CC 21  Isolate MID        D3  -> note 37  TAP
 *   A2 -> CC 22  Isolate HI         D4  -> note 38  Isolate ON
 *   A3 -> CC 23  Isolate FX amount  D5  -> note 39  LOW band FX
 *   A4 -> CC 24  Scene FX knob      D6  -> note 40  MID band FX
 *   A5 -> CC 25  Master wet/dry     D7  -> note 41  HI band FX
 *                                   D8  -> note 42  Scene ON
 *                                   D9  -> note 43  AUTO BUILD
 *                                   D10 -> note 44  AUTO BREAK
 *                                   D11 -> note 45  Isolate effect: next
 *                                   D12 -> note 46  Build Up effect: next
 *                                   D13 -> note 47  Break Down effect: next
 *                                   D0  -> note 48  RELEASE
 *
 * Requires the "MIDIUSB" library (Arduino IDE: Tools > Manage Libraries > MIDIUSB).
 */

#include <MIDIUSB.h>

// ---------------------------------------------------------------- settings

const uint8_t MIDI_CHANNEL = 0;          // 0 = MIDI channel 1
const uint8_t POT_HYSTERESIS = 6;        // raw ADC steps (of 1023) needed before a new value is sent
const uint16_t DEBOUNCE_MS = 5;
const uint16_t RESYNC_DELAY_MS = 1500;   // after power-up, send every knob once so the app matches the hardware

// ---------------------------------------------------------------- controls

struct Pot
{
  uint8_t pin;
  uint8_t cc;
  float smoothed;
  int lastValue;    // last 7-bit value sent, -1 = never
  int lastRaw;      // raw reading at the last send (for hysteresis)
};

struct Button
{
  uint8_t pin;
  uint8_t note;
  bool pressed;     // debounced state
  bool lastReading;
  unsigned long changedAt;
};

Pot pots[] = {
  { A0, 20, 0, -1, -10000 },   // Isolate LOW
  { A1, 21, 0, -1, -10000 },   // Isolate MID
  { A2, 22, 0, -1, -10000 },   // Isolate HI
  { A3, 23, 0, -1, -10000 },   // Isolate FX amount
  { A4, 24, 0, -1, -10000 },   // Scene FX
  { A5, 25, 0, -1, -10000 },   // Master wet/dry
};

Button buttons[] = {
  {  2, 36, false, false, 0 },   // FX ON
  {  3, 37, false, false, 0 },   // TAP
  {  4, 38, false, false, 0 },   // Isolate ON
  {  5, 39, false, false, 0 },   // LOW band FX
  {  6, 40, false, false, 0 },   // MID band FX
  {  7, 41, false, false, 0 },   // HI band FX
  {  8, 42, false, false, 0 },   // Scene ON
  {  9, 43, false, false, 0 },   // AUTO BUILD
  { 10, 44, false, false, 0 },   // AUTO BREAK
  { 11, 45, false, false, 0 },   // Isolate effect: next
  { 12, 46, false, false, 0 },   // Build Up effect: next
  { 13, 47, false, false, 0 },   // Break Down effect: next
  {  0, 48, false, false, 0 },   // RELEASE (D0 is free: the Leonardo's USB doesn't use it)
};

const uint8_t NUM_POTS = sizeof (pots) / sizeof (pots[0]);
const uint8_t NUM_BUTTONS = sizeof (buttons) / sizeof (buttons[0]);

// ---------------------------------------------------------------- MIDI helpers

void sendControlChange (uint8_t cc, uint8_t value)
{
  midiEventPacket_t packet = { 0x0B, (uint8_t) (0xB0 | MIDI_CHANNEL), cc, value };
  MidiUSB.sendMIDI (packet);
}

void sendNote (uint8_t note, bool on)
{
  midiEventPacket_t packet = on ? midiEventPacket_t { 0x09, (uint8_t) (0x90 | MIDI_CHANNEL), note, 127 }
                                : midiEventPacket_t { 0x08, (uint8_t) (0x80 | MIDI_CHANNEL), note, 0 };
  MidiUSB.sendMIDI (packet);
}

// ---------------------------------------------------------------- controls

/** Returns true if a message was queued. */
bool updatePot (Pot& pot, bool force)
{
  const int raw = analogRead (pot.pin);
  pot.smoothed += 0.3f * (raw - pot.smoothed);       // light low-pass against ADC noise
  const int filtered = (int) (pot.smoothed + 0.5f);

  // Hysteresis: ignore tiny wobbles around the last sent position.
  if (! force && abs (filtered - pot.lastRaw) < POT_HYSTERESIS)
    return false;

  const int value = constrain ((filtered * 128L) / 1024, 0, 127);

  // Make the ends reachable even if the pot doesn't quite hit 0 V / 5 V.
  const int clamped = filtered <= 4 ? 0 : (filtered >= 1019 ? 127 : value);

  if (! force && clamped == pot.lastValue)
    return false;

  pot.lastValue = clamped;
  pot.lastRaw = filtered;
  sendControlChange (pot.cc, (uint8_t) clamped);
  return true;
}

bool updateButton (Button& b)
{
  const bool reading = digitalRead (b.pin) == LOW;   // pressed pulls the pin to GND
  const unsigned long now = millis();

  if (reading != b.lastReading)
  {
    b.lastReading = reading;
    b.changedAt = now;
  }

  if (reading != b.pressed && now - b.changedAt >= DEBOUNCE_MS)
  {
    b.pressed = reading;
    sendNote (b.note, b.pressed);
    return true;
  }
  return false;
}

// ---------------------------------------------------------------- main

bool resynced = false;

void setup()
{
  for (uint8_t i = 0; i < NUM_BUTTONS; ++i)
  {
    pinMode (buttons[i].pin, INPUT_PULLUP);
    buttons[i].pressed = false;
    buttons[i].lastReading = false;
    buttons[i].changedAt = 0;
  }

  for (uint8_t i = 0; i < NUM_POTS; ++i)
    pots[i].smoothed = analogRead (pots[i].pin);
}

void loop()
{
  bool sent = false;

  // Once USB is up, send every knob position so the app matches the hardware.
  const bool force = ! resynced && millis() > RESYNC_DELAY_MS;
  if (force)
    resynced = true;

  for (uint8_t i = 0; i < NUM_POTS; ++i)
    sent |= updatePot (pots[i], force);

  for (uint8_t i = 0; i < NUM_BUTTONS; ++i)
    sent |= updateButton (buttons[i]);

  if (sent)
    MidiUSB.flush();

  delay (1); // ~1 kHz scan
}
