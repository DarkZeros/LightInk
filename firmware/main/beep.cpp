#include "beep.h"
#include "notes.h"
#include "peripherals.h"
#include "settings.h"

#include <string_view>
#include <vector>

#include "Arduino.h"

namespace Beep {

namespace {
using Pattern = std::vector<Note>;

// The piezo is loudest around 4 kHz, so the coded chimes use 4096 Hz
constexpr uint16_t kHigh = 4096;

// Adds the note, with a silence before it if it is not the first one
void addNote(Pattern& p, uint16_t freq, uint16_t ms, uint16_t gap) {
  if (!p.empty())
    p.emplace_back(0, gap);
  p.emplace_back(freq, ms);
}

// The two symbols of the coded chimes: short and low, or long and high. The low one is
// not an octave down, the piezo is too quiet there
constexpr uint16_t kLow = 3520, kShort = 70, kLong = 300, kSymbolGap = 110;

void addSymbol(Pattern& p, bool high) {
  addNote(p, high ? kHigh : kLow, high ? kLong : kShort, kSymbolGap);
}

// Roman numeral of the hour (1-12): I is a short low beep and V a long high one, 10 is
// two of them (VV) since a third symbol was hard to tell from V. 4 is "bip beeep" (IV),
// 9 "bip beeep beeep" (IVV), 12 "beeep beeep bip bip"
Pattern romanPattern(int hour12) {
  static constexpr std::string_view kRoman[] = {"", "I", "II", "III", "IV", "V", "VI",
                                                "VII", "VIII", "IVV", "VV", "VVI", "VVII"};
  Pattern p;
  for (const char c : kRoman[hour12])
    addSymbol(p, c == 'V');
  return p;
}

// The hour (1-12) in 4 bits, first the highest: a 1 is a long high beep, a 0 a short
// low one. Always 4 beeps, 3 is "bip bip beeep beeep" (0011)
Pattern binaryPattern(int hour12) {
  Pattern p;
  for (auto bit = 3; bit >= 0; bit--)
    addSymbol(p, (hour12 >> bit) & 1);
  return p;
}

// Ship's bells: one pair of strokes per hour of the 4 hour watch, so 2, 4, 6 and 8
// bells, 8 at 12, 4 and 8 o'clock
Pattern bellsPattern(int hour) {
  const int pairs = (hour + 3) % 4 + 1;
  Pattern p;
  for (auto i = 0; i < pairs; i++) {
    addNote(p, NOTE_G7, 50, 320);
    addNote(p, NOTE_G7, 50, 90);
  }
  return p;
}

// Hourly chime of the old Casio watches: two equal short beeps at 4096 Hz (32768 / 8)
constexpr Note kCasio[] = {{kHigh, 62}, {0, 62}, {kHigh, 62}};
// Their alarm, four beeps at a time
constexpr Note kCasioAlarm[] = {{kHigh, 62}, {0, 62}, {kHigh, 62}, {0, 62},
                                {kHigh, 62}, {0, 62}, {kHigh, 62}};
// Short arpeggio rising fast
constexpr Note kChirp[] = {{NOTE_C7, 35}, {NOTE_E7, 35}, {NOTE_G7, 35}, {NOTE_C8, 60}};
// Falling third of the cuckoo clock
constexpr Note kCuckoo[] = {{NOTE_G6, 140}, {0, 70}, {NOTE_E6, 260}};
// First quarter of the Westminster chimes
constexpr Note kChime[] = {{NOTE_GS6, 220}, {0, 30}, {NOTE_FS6, 220}, {0, 30},
                           {NOTE_E6, 220}, {0, 30}, {NOTE_B5, 450}};
constexpr Note kSiren[] = {{3520, 200}, {kHigh, 200}, {3520, 200}, {kHigh, 200}};
constexpr Note kTick[] = {{kHigh, 20}};
} // namespace

void hourlyBeep(int hour) {
  const int hour12 = (hour + 11) % 12 + 1;
  switch (kSettings.mHourly.mSound) {
  case Sound::Chirp: return Peripherals::speaker(kChirp);
  case Sound::Cuckoo: return Peripherals::speaker(kCuckoo);
  case Sound::Chime: return Peripherals::speaker(kChime);
  case Sound::Roman: return Peripherals::speaker(romanPattern(hour12));
  case Sound::Binary: return Peripherals::speaker(binaryPattern(hour12));
  case Sound::Bells: return Peripherals::speaker(bellsPattern(hour));
  case Sound::Casio:
  default: return Peripherals::speaker(kCasio);
  }
}

void preview(int hour) {
  if (kSettings.mTouch.mBeep)
    delay(300);
  hourlyBeep(hour);
}

void alarm(AlarmSound sound, const Cancel& cancel) {
  switch (sound) {
  case AlarmSound::Casio: return Peripherals::speaker(kCasioAlarm);
  case AlarmSound::Chirp: return Peripherals::speaker(kChirp);
  case AlarmSound::Cuckoo: return Peripherals::speaker(kCuckoo);
  case AlarmSound::Chime: return Peripherals::speaker(kChime);
  case AlarmSound::Siren: return Peripherals::speaker(kSiren);
  case AlarmSound::Tetris: return Peripherals::tetris(cancel);
  case AlarmSound::Off: return;
  }
}

void previewAlarm(AlarmSound sound) {
  if (kSettings.mTouch.mBeep)
    delay(300);
  const uint32_t start = millis();
  alarm(sound, Cancel{[=]{ return millis() - start > 2000; }});
}

void beep() {
  Peripherals::speaker(kTick);
}

} // namespace Beep

