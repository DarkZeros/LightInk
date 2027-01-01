#pragma once

#include "watchface.h"

/* Papier, by Norulab: serif numerals over a fine rule, then the weekday and the date.
 * Ported from https://github.com/Norulab/watchy-papier (src/papier.h)
 * Copyright (C) 2026 Norulab, GNU General Public License version 3
 */
class PapierWatchface : public Watchface {
  using Watchface::Watchface; // Forward the constructor

  void drawU(uint8_t d) override;
  void drawD(uint8_t d) override;
  // Only the ink, a digit starts one pixel after its cursor: aligned to bytes they are
  // 40x44 and 32x44, and they share no byte
  Rect rectU() override {return {150, 77, 31, 44}; }
  Rect rectD() override {return {112, 77, 31, 44}; }

  std::vector<Rect> render() override;

  void drawGlyph(uint8_t glyph, int x);
  void drawSmall(const char* text, int y, int spacing);

public:
  static std::vector<UI::Any> menu(WatchfaceSettings& settings);
};
