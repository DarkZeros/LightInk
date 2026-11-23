#include "beep.h"
#include "notes.h"
#include "peripherals.h"
#include "settings.h"

#include "Arduino.h"

namespace Beep {

namespace {
using Pattern = std::vector<std::pair<int, int>>;

// The piezo is loudest around 4 kHz, so the coded chimes use 4096 Hz
constexpr int kHigh = 4096;

// Adds the note, with a silence before it if it is not the first one
void addNote(Pattern& p, int freq, int ms, int gap) {
  if (!p.empty())
    p.emplace_back(0, gap);
  p.emplace_back(freq, ms);
}

// The two symbols of the coded chimes, told apart by their length at the same pitch
constexpr int kShort = 70, kLong = 300, kSymbolGap = 110;

// Roman numeral of the hour (1-12): I is a short beep and V a long one, 10 is two of
// them (VV) since a third symbol was hard to tell from V. 4 is "bip beeep" (IV),
// 9 "bip beeep beeep" (IVV), 12 "beeep beeep bip bip"
Pattern romanPattern(int hour12) {
  constexpr const char* kRoman[] = {"", "I", "II", "III", "IV", "V", "VI",
                                    "VII", "VIII", "IVV", "VV", "VVI", "VVII"};
  Pattern p;
  for (auto c = kRoman[hour12]; *c; c++)
    addNote(p, kHigh, *c == 'I' ? kShort : kLong, kSymbolGap);
  return p;
}

// The hour (1-12) in 4 bits, first the highest: a long beep is a 1, a short one a 0.
// Always 4 beeps, 3 is "bip bip beeep beeep" (0011). Not by pitch: the piezo is much
// quieter an octave below 4 kHz, the zeros were barely heard and 12 (1100) sounded
// like the Casio chime
Pattern binaryPattern(int hour12) {
  Pattern p;
  for (auto bit = 3; bit >= 0; bit--)
    addNote(p, kHigh, (hour12 >> bit) & 1 ? kLong : kShort, kSymbolGap);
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

Pattern hourPattern(Sound sound, int hour) {
  const int hour12 = (hour + 11) % 12 + 1;
  switch (sound) {
  // Short arpeggio rising fast
  case Sound::Chirp:
    return {{NOTE_C7, 35}, {NOTE_E7, 35}, {NOTE_G7, 35}, {NOTE_C8, 60}};
  // Falling third of the cuckoo clock
  case Sound::Cuckoo:
    return {{NOTE_G6, 140}, {0, 70}, {NOTE_E6, 260}};
  // First quarter of the Westminster chimes
  case Sound::Chime:
    return {{NOTE_GS6, 220}, {0, 30}, {NOTE_FS6, 220}, {0, 30},
            {NOTE_E6, 220}, {0, 30}, {NOTE_B5, 450}};
  case Sound::Roman:
    return romanPattern(hour12);
  case Sound::Binary:
    return binaryPattern(hour12);
  case Sound::Bells:
    return bellsPattern(hour);
  // Hourly chime of the old Casio watches: two equal short beeps at 4096 Hz (32768 / 8)
  case Sound::Casio:
  default:
    return {{kHigh, 62}, {0, 62}, {kHigh, 62}};
  }
}
} // namespace

void hourlyBeep(int hour) {
  Peripherals::speaker(hourPattern(kSettings.mHourly.mSound, hour));
}

void preview(int hour) {
  if (kSettings.mTouch.mBeep)
    delay(300);
  hourlyBeep(hour);
}

void alarm(AlarmSound sound, const Cancel& cancel) {
  switch (sound) {
  // Alarm of the old Casio watches, four beeps at a time
  case AlarmSound::Casio:
    return Peripherals::speaker({{kHigh, 62}, {0, 62}, {kHigh, 62}, {0, 62},
                                 {kHigh, 62}, {0, 62}, {kHigh, 62}});
  case AlarmSound::Chirp:
    return Peripherals::speaker(hourPattern(Sound::Chirp, 0));
  case AlarmSound::Cuckoo:
    return Peripherals::speaker(hourPattern(Sound::Cuckoo, 0));
  case AlarmSound::Chime:
    return Peripherals::speaker(hourPattern(Sound::Chime, 0));
  case AlarmSound::Siren:
    return Peripherals::speaker({{3520, 200}, {kHigh, 200}, {3520, 200}, {kHigh, 200}});
  case AlarmSound::Tetris:
    return Peripherals::tetris(cancel);
  case AlarmSound::Off:
    return;
  }
}

void previewAlarm(AlarmSound sound) {
  if (kSettings.mTouch.mBeep)
    delay(300);
  const uint32_t start = millis();
  alarm(sound, Cancel{[=]{ return millis() - start > 2000; }});
}

void beep() {
  Peripherals::speaker({{kHigh, 20}});
}

} // namespace Beep

