// 5x7 bitmap font (printable ASCII) for the on-screen display.
#pragma once
#include <string>

#include "framebuffer.hpp"

namespace hg {

constexpr int kGlyphW = 5, kGlyphH = 8;  // 8 rows: row 7 holds descenders
// One column per byte, least significant bit = top row.  Unknown characters give '?'.
const unsigned char* glyph_columns(char c);
int text_width(const std::string& text, int scale);  // pixels
int text_height(int scale);
// Draws text with its top-left corner at (x, y).  Returns the x just after the last glyph.
int draw_text(Framebuffer& fb, int x, int y, const std::string& text, const Color& color, int scale);

}  // namespace hg
