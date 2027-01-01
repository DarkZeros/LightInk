#include "core.h"
#include "settings.h"
#include "watchface.h"
#include "watchface_default.h"
#include "watchface_papier.h"

// A watchface with options has a static menu() with their entries, in its own file
UI::Any Watchface::menu(WatchfaceSettings& settings) {
  std::vector<UI::Any> items{
    UI::Loop<uint8_t>{"Style", settings.mType, 3},
    UI::Bool{"DEBUG MODE", settings.mDebug},
  };
  const auto add = [&](uint8_t type, std::vector<UI::Any> options) {
    for (auto& option : options)
      items.push_back(UI::Optional{[&settings, type]{ return settings.mType == type; }, std::move(option)});
  };
  add(0, DefaultWatchface::menu(settings));
  add(2, PapierWatchface::menu(settings));
  return UI::Menu{"Watchface", std::move(items)};
}

void Watchface::updateCache() {
  auto& cache = mSettings.mWatchface.mCache;
  const auto& watch = mSettings.mWatchface;
  if (cache.mDone && watch.mType == cache.mType)
    return; // Cache is valid!
  
  // Copies a drawn digit's area out of the buffer and clears it
  const auto grab = [&](const Rect& r, uint8_t* out) {
    for (auto y = 0; y < r.h; y++)
      memcpy(out + y * r.w / 8, mDisplay.buffer + r.x / 8 + (y + r.y) * mDisplay.WB_BITMAP, r.w / 8);
    mDisplay.fillScreen(0);
  };

  // The tens show the units glyphs moved by the difference of the rects: tens pixel x
  // is units pixel x + move. Find where the aligned tens area starts in a units row
  auto units = rectU(), decimal = rectD();
  const int move = units.x - decimal.x;
  mDisplay.alignRect(units);
  mDisplay.alignRect(decimal);
  int bit = decimal.x + move - units.x;
  if (units.size() > kMaxWatchfaceStorage || units.h != decimal.h || bit < 0 ||
      bit / 8 + decimal.w / 8 > units.w / 8) {
    ESP_LOGE("Watchface", "digits don't fit the cache: units %d B, tens %d B at bit %d",
             units.size(), decimal.size(), bit);
    units = decimal = {};
    bit = 0;
  }
  cache.mUnits = units;
  cache.mDecimal = decimal;
  cache.mDecimalBit = bit;

  for (auto d = 0; d < 10; d++) {
    drawU(d);
    grab(units, cache.mGlyphs + units.size() * d);
  }

  // Check the face keeps the rule at drawU(): the tens bytes must be what drawD() draws
  alignas(4) uint8_t drawn[kMaxWatchfaceStorage], made[kMaxWatchfaceStorage];
  for (auto d = 0; d < 6; d++) {
    drawD(d);
    grab(decimal, drawn);
    cache.decimal(d, made);
    if (memcmp(drawn, made, decimal.size()))
      ESP_LOGE("Watchface", "tens %d is not the units glyph moved", d);
  }

  cache.mDone = true;
  cache.mType = watch.mType;
}

void Watchface::draw() {
  // The faces set their fonts but assume size 1, and an earlier frame of this wake
  // (a progress() popup) may have left another size: custom fonts scale with it too
  mDisplay.setTextSize(1);

  // Check & update the cache if needed
  updateCache();

  const auto& mNow = mCore.mNow;

  auto& last = mSettings.mWatchface.mLastDraw;
  const auto needUpdateD = !last.mValid || last.mMinuteD != mNow.Minute / 10;
  const auto needUpdateU = !last.mValid || last.mMinuteU[0] != mNow.Minute % 10;

  const auto copyCache2Display = [&](auto&& ptr, const Rect& r) {
    mDisplay.writeAlignedRectPacked(ptr, r);
  };
  const auto copyCache2Buffer = [&](auto&& ptr, const Rect& r) {
    for (auto y=0; y<r.h; y++)
      memcpy(
        mDisplay.buffer + r.x / 8 + (r.y + y) * mDisplay.WB_BITMAP,
        ptr + y * r.w / 8,
        r.w / 8 
      );
  };

  // The tens bytes are made from the units glyphs, once per draw
  const auto& cache = mSettings.mWatchface.mCache;
  alignas(4) uint8_t decimal[kMaxWatchfaceStorage];
  if (needUpdateD)
    cache.decimal(mNow.Minute / 10, decimal);

  const auto copyMinutesD = [&]() {
    if (needUpdateD)
      copyCache2Display(decimal, cache.mDecimal);
  };
  const auto copyMinutesU = [&]() {
    if (needUpdateU)
      copyCache2Display(cache.units(mNow.Minute % 10), cache.mUnits);
  };
  const auto copyMinutes2Buffer = [&]() {
    copyCache2Buffer(decimal, cache.mDecimal);
    copyCache2Buffer(cache.units(mNow.Minute % 10), cache.mUnits);
  };

  if (!last.mValid)
    last.mBattery = WatchfaceSettings::kNoBattery; // Until render() draws it

  // Common components
  auto composables = render();
  // ESP_LOGE("comp", "%d", composables.size());

  // DEBUG
  if (mSettings.mWatchface.mDebug) {
    for (const auto& c : composables)
      mDisplay.drawRect(c.x, c.y, c.w, c.h, 1);
    const auto ru = rectU();
    const auto rd = rectD();
    mDisplay.drawRect(ru.x, ru.y, ru.w, ru.h, 1);
    mDisplay.drawRect(rd.x, rd.y, rd.w, rd.h, 1);
  }

  // Align to bytes, makes easier the copy
  for (auto& c : composables) {
    mDisplay.alignRect(c);
  }

  // Full frame: only into the buffer, Core::draw() writes and refreshes it (with a
  // popup on top) and leaves it in both RAM buffers
  if (!last.mValid){
    copyMinutes2Buffer();
    last.mValid = true;
    last.mMinuteD = mNow.Minute / 10;
    last.mMinuteU[0] = last.mMinuteU[1] = mNow.Minute % 10; // Both buffers are set
    return;
  }

  // Partial update, written and refreshed here
  // Pass 1: Copy all to display
  for (const auto& c : composables)      
    mDisplay.writeAlignedRect(c);
  copyMinutesD();
  copyMinutesU();

  // Manual refresh + swap buffers
  mDisplay.refresh();

  // Pass 3, copy again the updated parts to the front framebuffer. Not after a full
  // refresh: it doesn't swap, the front buffer holds the frame already (T80)
  if (!mDisplay.lastRefreshFull()) {
    for (const auto& c : composables)
      mDisplay.writeAlignedRect(c);
    copyMinutesD();
  }
  // Do not copy the minutes to frontbuffer, since we will likely
  // change it next update, saving a few 300 * 8 * 0.05us = >106us = 200us;

  // Store the values for next round
  last.mValid = true;
  last.mMinuteD = mNow.Minute / 10;
  last.mMinuteU[0] = mNow.Minute % 10; // Update the front
  std::swap(last.mMinuteU[0], last.mMinuteU[1]);
  if (mDisplay.lastRefreshFull())
    last.mMinuteU[0] = last.mMinuteU[1]; // No swap: the front buffer shows this minute
}