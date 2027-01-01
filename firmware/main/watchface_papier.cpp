#include "core.h"
#include "settings.h"
#include "watchface_papier.h"

#include "fonts/Papier_Headline.h"

#include <algorithm>
#include <string_view>

namespace {
// Cursors of the time. The original scales the whole line at once, so its digits round
// differently in each place. Here each glyph is scaled alone: the minute tens and units
// must be the same pixels to share the cache. It moves some columns by one pixel
constexpr int kHourX[] = {15, 53}, kColonX = 92, kMinuteX[] = {111, 149};
constexpr int kTimeY = 77;
constexpr uint8_t kColon = 10;

// Compact 5x7 lettering, bit 4 is the left pixel
struct Letter { char key; uint8_t rows[7]; };
constexpr Letter kLetters[] = {
  {'A',{14,17,17,31,17,17,17}}, {'D',{30,17,17,17,17,17,30}},
  {'E',{31,16,16,30,16,16,31}}, {'F',{31,16,16,30,16,16,16}},
  {'H',{17,17,17,31,17,17,17}}, {'I',{14,4,4,4,4,4,14}},
  {'M',{17,27,21,21,17,17,17}}, {'N',{17,25,25,21,19,19,17}},
  {'O',{14,17,17,17,17,17,14}}, {'P',{30,17,17,30,16,16,16}},
  {'R',{30,17,17,30,20,18,17}}, {'S',{15,16,16,14,1,1,30}},
  {'T',{31,4,4,4,4,4,4}}, {'U',{17,17,17,17,17,17,14}},
  {'W',{17,17,17,21,21,27,17}}, {'0',{14,17,19,21,25,17,14}},
  {'1',{4,12,4,4,4,4,14}}, {'2',{14,17,1,2,4,8,31}},
  {'3',{30,1,1,14,1,1,30}}, {'4',{2,6,10,18,31,2,2}},
  {'5',{31,16,16,30,1,1,30}}, {'6',{14,16,16,30,17,17,14}},
  {'7',{31,1,2,4,8,8,8}}, {'8',{14,17,17,14,17,17,14}},
  {'9',{14,17,17,15,1,1,14}}, {'/',{1,1,2,4,8,16,16}}
};

// Battery icon, centered under the date: outline, tip, and a fill of up to kBatteryFill
constexpr int kBatteryLeft = 89, kBatteryTop = 168, kBatteryFill = 16;
} // namespace

std::vector<UI::Any> PapierWatchface::menu(WatchfaceSettings& settings) {
  return {UI::Bool{"Battery Icon", settings.mPapier.mBattery}};
}

// Draws a digit or the colon, 4/3 of its size in the table
void PapierWatchface::drawGlyph(uint8_t glyph, int x) {
  for (int row = 0; row < 33; row++) {
    const int y = row * 4 / 3, h = (row + 1) * 4 / 3 - y;
    for (int col = 0; col < 27; col++) {
      const int left = col * 4 / 3;
      if (kPapierDigits[glyph][row] >> col & 1)
        mDisplay.fillRect(x + left, kTimeY + y, (col + 1) * 4 / 3 - left, h, 1);
    }
  }
}

// Centered text, characters without a letter are spaces
void PapierWatchface::drawSmall(const char* text, int y, int spacing) {
  const std::string_view str{text};
  const int step = 5 + spacing;
  int x = (Display::WIDTH - (int(str.size()) * step - spacing)) / 2;
  for (const char c : str) {
    for (const auto& letter : kLetters) {
      if (letter.key != c)
        continue;
      for (int row = 0; row < 7; row++)
        for (int col = 0; col < 5; col++)
          if (letter.rows[row] & (16 >> col))
            mDisplay.drawPixel(x + col, y + row, 1);
      break;
    }
    x += step;
  }
}

std::vector<Rect> PapierWatchface::render() {
  std::vector<Rect> rects;

  const auto& mNow = mCore.mNow;
  auto& last = mSettings.mWatchface.mLastDraw;
  const bool redraw = !last.mValid;
  struct Store {
    uint8_t mHour{}, mMonth{}, mDay{}, mBattery{};
  };
  Store& store = *reinterpret_cast<Store*>(last.mStore);
  static_assert(sizeof(Store) < sizeof(last.mStore));

  // Never changes, and a full frame ignores the rects
  if (redraw) {
    drawSmall("PAPIER", 48, 4);
    drawGlyph(kColon, kColonX);
    mDisplay.fillRect(43, 134, 114, 2, 1);
  }

  if (redraw || store.mHour != mNow.Hour) {
    store.mHour = mNow.Hour;
    drawGlyph(mNow.Hour / 10, kHourX[0]);
    drawGlyph(mNow.Hour % 10, kHourX[1]);
    rects.emplace_back(16, 77, 69, 44);
  }

  if (redraw || store.mDay != mNow.Day || store.mMonth != mNow.Month) {
    store.mDay = mNow.Day;
    store.mMonth = mNow.Month;
    static constexpr const char* kDays[] = {"   ", "SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT"};
    char date[16];
    snprintf(date, sizeof(date), "%s %02u/%02u", kDays[mNow.Wday % 8], mNow.Day % 100u, mNow.Month % 100u);
    drawSmall(date, 148, 2);
    rects.emplace_back(69, 148, 61, 7);
  }

  // Updated by the full wakes, hourly at least. mLastDraw.mBattery stays at kNoBattery:
  // the wake stub only knows the % text of DefaultWatchface
  if (mSettings.mWatchface.mPapier.mBattery) {
    const uint8_t fill = std::min((mCore.mBattery.mCurPercent * kBatteryFill + 500) / 1000, kBatteryFill);
    if (redraw || store.mBattery != fill) {
      store.mBattery = fill;
      mDisplay.drawRect(kBatteryLeft, kBatteryTop, kBatteryFill + 4, 9, 1);
      mDisplay.fillRect(kBatteryLeft + kBatteryFill + 4, kBatteryTop + 3, 2, 3, 1);
      mDisplay.fillRect(kBatteryLeft + 2, kBatteryTop + 2, fill, 5, 1);
      rects.emplace_back(kBatteryLeft, kBatteryTop, kBatteryFill + 6, 9);
    }
  }

  return rects;
}

void PapierWatchface::drawU(uint8_t d) { drawGlyph(d, kMinuteX[1]); }
void PapierWatchface::drawD(uint8_t d) { drawGlyph(d, kMinuteX[0]); }
