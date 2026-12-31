// ============================================================
// GHOSTGRID — Analog-Hybrid RC-Decay Vault Cracker
// Skills: RC Timing, Voltage Divider, Hardware Debounce,
//         NPN BJT Switching, Bitfields, Circular Buffer, FSM
// ============================================================

#include <stdint.h>

// -------- Pin Map --------
const uint8_t PIN_RC_ADC    = A0; // RC capacitor voltage
const uint8_t PIN_DIAL_ADC  = A1; // Tumbler potentiometer
const uint8_t PIN_BTN_CRACK = 2;  // RC-debounced CRACK button
const uint8_t PIN_LED_BAR[] = {4, 5, 6, 7};
const uint8_t PIN_BOLT_NPN  = 8;  // NPN BJT driver stage
const uint8_t PIN_BUZZER    = 9;  // PWM audio feedback

// -------- Packed C Bitfield (Day 4–5 Flex) --------
typedef struct {
  uint8_t stage      : 2; // 0..3 vault stages unlocked
  uint8_t strikes    : 2; // 0..3 wrong attempts
  uint8_t dialLocked : 1; // 1 = tumbler aligned
  uint8_t capInZone  : 1; // 1 = capacitor at ~1 tau (63.2%)
  uint8_t unlocked   : 1; // 1 = vault cracked!
  uint8_t alarm      : 1; // 1 = lockdown siren active
} VaultStatus_t;

VaultStatus_t vault = {0, 0, 0, 0, 0, 0};

// -------- Circular Buffer for Last 8 RC Samples --------
const uint8_t BUF_SIZE = 8;
uint16_t rcBuf[BUF_SIZE] = {0};
uint8_t  rcIdx = 0;

// -------- Secret 3-Stage Tumbler Codes (0..1023) --------
const int16_t SECRET_CODES[3] = {280, 620, 860};
const int16_t DIAL_TOLERANCE  = 45;

// -------- RC 1-Tau Sweet-Spot Window (~63.2% of 1023 = 646) --------
const uint16_t RC_MIN = 450;
const uint16_t RC_MAX = 820;

// -------- Timing & Debounce State --------
unsigned long lastTick     = 0;
unsigned long lastBtnTime  = 0;
bool          lastBtnState = LOW;
bool          alarmToggle  = false;

// Push new sample into circular buffer and return moving average
uint16_t filterRC(uint16_t raw) {
  rcBuf[rcIdx] = raw;
  rcIdx = (rcIdx + 1) % BUF_SIZE;
  uint32_t sum = 0;
  for (uint8_t i = 0; i < BUF_SIZE; i++) sum += rcBuf[i];
  return (uint16_t)(sum / BUF_SIZE);
}

// Drive 4-LED bar using bitwise mask
void writeLedMask(uint8_t mask) {
  for (uint8_t i = 0; i < 4; i++) {
    digitalWrite(PIN_LED_BAR[i], (mask & (1U << i)) ? HIGH : LOW);
  }
}

void setup() {
  Serial.begin(115200);
  pinMode(PIN_BTN_CRACK, INPUT);
  pinMode(PIN_BOLT_NPN, OUTPUT);
  pinMode(PIN_BUZZER, OUTPUT);
  for (uint8_t i = 0; i < 4; i++) pinMode(PIN_LED_BAR[i], OUTPUT);

  digitalWrite(PIN_BOLT_NPN, LOW);
  Serial.println("=== GHOSTGRID VAULT CRACKER READY ===");
  Serial.println("1. Turn dial (A1) until buzzer locks steady high pitch.");
  Serial.println("2. Hold CHARGE until RC hits ~1 tau (63% / ~3.16V).");
  Serial.println("3. Press CRACK (D2) to unlock each stage!");
}

void loop() {
  unsigned long now = millis();

  // ---- 1. Fast Hardware+Software Edge Detection on CRACK Button ----
  bool btnNow = digitalRead(PIN_BTN_CRACK);
  if (btnNow == HIGH && lastBtnState == LOW && (now - lastBtnTime) > 120) {
    lastBtnTime = now;

    if (vault.unlocked || vault.alarm) {
      // Reset game
      vault = {0, 0, 0, 0, 0, 0};
      digitalWrite(PIN_BOLT_NPN, LOW);
      noTone(PIN_BUZZER);
      Serial.println("\n[RESET] Vault re-armed. Begin Stage 1.");
    } else if (vault.dialLocked && vault.capInZone) {
      // Stage Cracked!
      vault.stage++;
      tone(PIN_BUZZER, 1800, 150);
      Serial.print("[OK] Stage ");
      Serial.print(vault.stage);
      Serial.println(" unlocked!");

      if (vault.stage >= 3) {
        vault.unlocked = 1;
        digitalWrite(PIN_BOLT_NPN, HIGH); // Fire NPN bolt actuator!
        Serial.println(">>> VAULT OPENED! NPN ACTUATOR ENGAGED <<<");
      }
    } else {
      // Wrong timing -> Strike!
      vault.strikes++;
      tone(PIN_BUZZER, 220, 250);
      Serial.print("[MISS] Strike ");
      Serial.print(vault.strikes);
      Serial.println("/3");
      if (vault.strikes >= 3) {
        vault.alarm = 1;
        Serial.println(">>> LOCKDOWN ALARM TRIGGERED! Press CRACK to reset. <<<");
      }
    }
  }
  lastBtnState = btnNow;

  // ---- 2. Non-Blocking Control Loop (Every 50 ms) ----
  if (now - lastTick >= 50) {
    lastTick = now;

    uint16_t rcSmooth = filterRC(analogRead(PIN_RC_ADC));
    uint16_t dialRaw  = analogRead(PIN_DIAL_ADC);

    // Handle Terminal States
    if (vault.unlocked) {
      writeLedMask(0b1111);
      noTone(PIN_BUZZER);
      return;
    }
    if (vault.alarm) {
      alarmToggle = !alarmToggle;
      writeLedMask(alarmToggle ? 0b1010 : 0b0101);
      digitalWrite(PIN_BOLT_NPN, alarmToggle ? HIGH : LOW);
      tone(PIN_BUZZER, alarmToggle ? 2400 : 1200);
      return;
    }

    // Check RC 1-tau sweet spot & Dial alignment
    vault.capInZone = (rcSmooth >= RC_MIN && rcSmooth <= RC_MAX) ? 1 : 0;
    int16_t diff    = abs((int16_t)dialRaw - SECRET_CODES[vault.stage]);
    vault.dialLocked = (diff <= DIAL_TOLERANCE) ? 1 : 0;

    // Bitmask LED Bar shows RC capacitor charge level (0..4 LEDs)
    uint8_t leds = 0;
    if (rcSmooth > 150) leds |= 0b0001;
    if (rcSmooth > 350) leds |= 0b0010;
    if (rcSmooth > 560) leds |= 0b0100; // Entering 1-tau sweet spot!
    if (rcSmooth > 730) leds |= 0b1000; // Overcharged!
    writeLedMask(leds);

    // Dynamic safe-cracker audio stethoscope
    if (vault.dialLocked && vault.capInZone) {
      tone(PIN_BUZZER, 1400); // Locked & ready — press CRACK!
    } else if (vault.dialLocked) {
      tone(PIN_BUZZER, 900);  // Dial right, adjust RC charge!
    } else {
      // Closer to code = higher pitch tick
      uint16_t freq = (uint16_t)max(180, 750 - diff);
      if ((now % 200) < 40) tone(PIN_BUZZER, freq);
      else noTone(PIN_BUZZER);
    }

    // Live Serial Monitor HUD (every 300 ms)
    if ((now % 300) < 50) {
      Serial.print("Stage:"); Serial.print(vault.stage + 1);
      Serial.print(" | RC:"); Serial.print(rcSmooth);
      Serial.print(vault.capInZone ? " [1TAU OK]" : " [------]");
      Serial.print(" | Dial:"); Serial.print(dialRaw);
      Serial.println(vault.dialLocked ? " [LOCKED]" : "");
    }
  }
}
