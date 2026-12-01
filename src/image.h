// Image helpers for vtview: cut a part out of a picture, shrink or enlarge it, and reduce it to at most 255 colours
// (median cut, with dithering) so it can go out as one Sixel picture.
//
//   Image img{w, h, pixels};                                    // from any decoder
//   auto part = resample(img, x, y, vw, vh, dw, dh);            // that part of it, dw x dh pixels
//   auto few  = reduce_colours(part, dw, dh);                   // at most 255 colours, dithered
//   std::string sixel = sixel_of(few, dw, dh);                  // send to the terminal
//
// No decoder is in here (tools/vtview.cpp uses stb_image). Bad numbers give an empty result, never a crash.
// Pixels are vtscreen::Pixel with a of 255 (a of 0 would mean "not drawn" to the Sixel encoder).

#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <set>
#include <vector>

#include <string>

#include "vtscreen/vtscreen.h"

namespace vtmux {

using Rgb = vtscreen::Pixel;   // r, g, b and a (always 255 here)

inline Rgb rgb(unsigned r, unsigned g, unsigned b) { return Rgb{static_cast<uint8_t>(r), static_cast<uint8_t>(g), static_cast<uint8_t>(b), 255}; }

struct Image {
  int w = 0, h = 0;
  std::vector<Rgb> pix;  // w*h, row by row
  bool valid() const { return w > 0 && h > 0 && pix.size() == static_cast<size_t>(w) * static_cast<size_t>(h); }
};

// The part of `src` that starts at (x, y) and is w x h source pixels (fractions are fine;
// the part is cut down to the image), shown as dw x dh pixels. Making it smaller averages
// every source pixel it covers (so nothing is skipped); making it bigger blends the
// four nearest pixels. Empty when the part is empty or dw/dh is not positive.
inline std::vector<Rgb> resample(const Image& src, double x, double y, double w, double h, int dw, int dh) {
  if (!src.valid() || dw <= 0 || dh <= 0) return {};
  if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(w) || !std::isfinite(h)) return {};
  if (static_cast<size_t>(dw) * static_cast<size_t>(dh) > (static_cast<size_t>(1) << 28)) return {};
  const double W = src.w, H = src.h;
  const double x0 = std::clamp(x, 0.0, W), y0 = std::clamp(y, 0.0, H);
  const double x1 = std::clamp(x + w, 0.0, W), y1 = std::clamp(y + h, 0.0, H);
  if (x1 - x0 <= 0 || y1 - y0 <= 0) return {};
  const double sx = (x1 - x0) / dw, sy = (y1 - y0) / dh;  // source pixels per output pixel
  std::vector<Rgb> out(static_cast<size_t>(dw) * static_cast<size_t>(dh));
  const size_t sw = static_cast<size_t>(src.w);
  auto px = [&](int ix, int iy) -> const Rgb& { return src.pix[static_cast<size_t>(iy) * sw + static_cast<size_t>(ix)]; };
  auto to8 = [](double v) { return static_cast<uint8_t>(std::clamp(std::lround(v), 0L, 255L)); };

  if (sx <= 1 && sy <= 1) {  // bigger: blend the four nearest
    for (int j = 0; j < dh; j++) {
      const double fy = y0 + (j + 0.5) * sy - 0.5;
      const int iy = static_cast<int>(std::floor(fy));
      const double ty = fy - iy;
      const int ya = std::clamp(iy, 0, src.h - 1), yb = std::clamp(iy + 1, 0, src.h - 1);
      for (int i = 0; i < dw; i++) {
        const double fx = x0 + (i + 0.5) * sx - 0.5;
        const int ix = static_cast<int>(std::floor(fx));
        const double tx = fx - ix;
        const int xa = std::clamp(ix, 0, src.w - 1), xb = std::clamp(ix + 1, 0, src.w - 1);
        const Rgb &p00 = px(xa, ya), &p10 = px(xb, ya), &p01 = px(xa, yb), &p11 = px(xb, yb);
        auto mixc = [&](uint8_t a, uint8_t b, uint8_t c, uint8_t d) {
          return to8((a * (1 - tx) + b * tx) * (1 - ty) + (c * (1 - tx) + d * tx) * ty);
        };
        out[static_cast<size_t>(j) * dw + i] = {mixc(p00.r, p10.r, p01.r, p11.r), mixc(p00.g, p10.g, p01.g, p11.g),
                                               mixc(p00.b, p10.b, p01.b, p11.b), 255};
      }
    }
    return out;
  }

  // Smaller: area average. The source columns each output column covers, and their weights, are the same for every row.
  struct Span { int k0, k1; size_t first; };  // columns k0..k1-1, weights from `first`
  std::vector<Span> cols(static_cast<size_t>(dw));
  std::vector<float> colw;
  for (int i = 0; i < dw; i++) {
    const double a = x0 + i * sx, b = a + sx;
    int k0 = std::clamp(static_cast<int>(std::floor(a)), 0, src.w - 1);
    int k1 = std::clamp(static_cast<int>(std::ceil(b)), k0 + 1, src.w);
    cols[static_cast<size_t>(i)] = {k0, k1, colw.size()};
    for (int k = k0; k < k1; k++) colw.push_back(static_cast<float>(std::max(1e-6, std::min(b, k + 1.0) - std::max(a, static_cast<double>(k)))));
  }
  for (int j = 0; j < dh; j++) {
    const double a = y0 + j * sy, b = a + sy;
    const int r0 = std::clamp(static_cast<int>(std::floor(a)), 0, src.h - 1);
    const int r1 = std::clamp(static_cast<int>(std::ceil(b)), r0 + 1, src.h);
    for (int i = 0; i < dw; i++) {
      const Span& c = cols[static_cast<size_t>(i)];
      float sr = 0, sg = 0, sb = 0, sum = 0;
      for (int r = r0; r < r1; r++) {
        const float wy = static_cast<float>(std::max(1e-6, std::min(b, r + 1.0) - std::max(a, static_cast<double>(r))));
        const Rgb* row = &src.pix[static_cast<size_t>(r) * sw];
        for (int k = c.k0; k < c.k1; k++) {
          const float wt = wy * colw[c.first + static_cast<size_t>(k - c.k0)];
          sr += wt * row[k].r; sg += wt * row[k].g; sb += wt * row[k].b; sum += wt;
        }
      }
      out[static_cast<size_t>(j) * dw + i] = {to8(sr / sum), to8(sg / sum), to8(sb / sum), 255};
    }
  }
  return out;
}

// The same picture with at most `max_colours` (2 to 255) colours, chosen by median cut:
// the colours are split into boxes with about equal numbers of pixels and each box is
// shown by its average. With `dither` the difference at each pixel is passed on to its
// neighbours (Floyd-Steinberg, alternating direction), which hides the banding. A picture
// that already fits is returned unchanged. Empty when pix is not w*h long.
inline std::vector<Rgb> reduce_colours(const std::vector<Rgb>& pix, int w, int h, int max_colours = 255, bool dither = true) {
  if (w <= 0 || h <= 0 || pix.size() != static_cast<size_t>(w) * static_cast<size_t>(h)) return {};
  max_colours = std::clamp(max_colours, 2, 255);

  {  // few enough already?
    std::set<uint32_t> seen;
    uint32_t last = 0xffffffffu;
    for (const Rgb& c : pix) {
      const uint32_t k = (uint32_t(c.r) << 16) | (uint32_t(c.g) << 8) | c.b;
      if (k == last) continue;
      last = k;
      seen.insert(k);
      if (seen.size() > static_cast<size_t>(max_colours)) break;
    }
    if (seen.size() <= static_cast<size_t>(max_colours)) return pix;
  }

  // Colours grouped by their top 5 bits per channel (32768 groups) keep this fast.
  struct Entry { uint32_t bin; uint64_t n, r, g, b; };
  std::vector<Entry> all(32768);
  for (uint32_t i = 0; i < all.size(); i++) all[i] = {i, 0, 0, 0, 0};
  for (const Rgb& c : pix) {
    Entry& e = all[(static_cast<uint32_t>(c.r >> 3) << 10) | (static_cast<uint32_t>(c.g >> 3) << 5) | (c.b >> 3)];
    e.n++; e.r += c.r; e.g += c.g; e.b += c.b;
  }
  std::vector<Entry> ent;
  for (const Entry& e : all) if (e.n) ent.push_back(e);

  struct Box { size_t b, e; uint64_t n; };
  std::vector<Box> boxes;
  boxes.push_back({0, ent.size(), static_cast<uint64_t>(pix.size())});
  auto chan = [](uint32_t bin, int ch) { return static_cast<int>((bin >> (10 - 5 * ch)) & 31); };
  while (boxes.size() < static_cast<size_t>(max_colours)) {
    size_t best = boxes.size();
    for (size_t i = 0; i < boxes.size(); i++)
      if (boxes[i].e - boxes[i].b > 1 && (best == boxes.size() || boxes[i].n > boxes[best].n)) best = i;
    if (best == boxes.size()) break;
    const Box bx = boxes[best];
    int lo[3] = {31, 31, 31}, hi[3] = {0, 0, 0};
    for (size_t i = bx.b; i < bx.e; i++)
      for (int ch = 0; ch < 3; ch++) {
        lo[ch] = std::min(lo[ch], chan(ent[i].bin, ch));
        hi[ch] = std::max(hi[ch], chan(ent[i].bin, ch));
      }
    int ch = 0;
    for (int k = 1; k < 3; k++) if (hi[k] - lo[k] > hi[ch] - lo[ch]) ch = k;
    std::sort(ent.begin() + static_cast<std::ptrdiff_t>(bx.b), ent.begin() + static_cast<std::ptrdiff_t>(bx.e),
              [&](const Entry& a, const Entry& b) { return chan(a.bin, ch) != chan(b.bin, ch) ? chan(a.bin, ch) < chan(b.bin, ch) : a.bin < b.bin; });
    uint64_t cum = 0;
    size_t m = bx.b + 1;
    for (size_t i = bx.b; i < bx.e; i++) {
      cum += ent[i].n;
      if (cum * 2 >= bx.n) { m = i + 1; break; }
    }
    m = std::clamp(m, bx.b + 1, bx.e - 1);
    uint64_t left = 0;
    for (size_t i = bx.b; i < m; i++) left += ent[i].n;
    boxes[best] = {bx.b, m, left};
    boxes.push_back({m, bx.e, bx.n - left});
  }

  std::vector<Rgb> palette;
  for (const Box& bx : boxes) {
    uint64_t n = 0, r = 0, g = 0, b = 0;
    for (size_t i = bx.b; i < bx.e; i++) { n += ent[i].n; r += ent[i].r; g += ent[i].g; b += ent[i].b; }
    palette.push_back({static_cast<uint8_t>(r / n), static_cast<uint8_t>(g / n), static_cast<uint8_t>(b / n), 255});
  }

  std::vector<int16_t> lut(32768, -1);  // nearest palette entry for each group, found when first needed
  auto nearest = [&](int r, int g, int b) {
    const uint32_t bin = (static_cast<uint32_t>(r >> 3) << 10) | (static_cast<uint32_t>(g >> 3) << 5) | static_cast<uint32_t>(b >> 3);
    if (lut[bin] < 0) {
      const int cr = (r & 0xf8) | 4, cg = (g & 0xf8) | 4, cb = (b & 0xf8) | 4;
      int best = 0, best_d = 1 << 30;
      for (size_t i = 0; i < palette.size(); i++) {
        const int dr = cr - palette[i].r, dg = cg - palette[i].g, db = cb - palette[i].b;
        const int d = dr * dr + dg * dg + db * db;
        if (d < best_d) { best_d = d; best = static_cast<int>(i); }
      }
      lut[bin] = static_cast<int16_t>(best);
    }
    return lut[bin];
  };

  std::vector<Rgb> out(pix.size());
  if (!dither) {
    for (size_t i = 0; i < pix.size(); i++) out[i] = palette[static_cast<size_t>(nearest(pix[i].r, pix[i].g, pix[i].b))];
    return out;
  }
  const size_t stride = static_cast<size_t>(w) + 2;  // one spare column each side
  std::vector<float> cur(stride * 3, 0.0f), nxt(stride * 3, 0.0f);
  for (int y = 0; y < h; y++) {
    const bool back = (y & 1) != 0;  // every second row goes right to left
    std::fill(nxt.begin(), nxt.end(), 0.0f);
    for (int s = 0; s < w; s++) {
      const int x = back ? w - 1 - s : s;
      const int dir = back ? -1 : 1;
      const size_t at = static_cast<size_t>(x) + 1;
      const Rgb& p = pix[static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)];
      const float want[3] = {std::clamp(p.r + cur[at * 3], 0.0f, 255.0f), std::clamp(p.g + cur[at * 3 + 1], 0.0f, 255.0f),
                             std::clamp(p.b + cur[at * 3 + 2], 0.0f, 255.0f)};
      const Rgb& q = palette[static_cast<size_t>(nearest(static_cast<int>(want[0]), static_cast<int>(want[1]), static_cast<int>(want[2])))];
      out[static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)] = q;
      const float err[3] = {want[0] - q.r, want[1] - q.g, want[2] - q.b};
      const size_t ahead = static_cast<size_t>(static_cast<std::ptrdiff_t>(at) + dir), behind = static_cast<size_t>(static_cast<std::ptrdiff_t>(at) - dir);
      for (int k = 0; k < 3; k++) {
        cur[ahead * 3 + static_cast<size_t>(k)] += err[k] * 7 / 16;
        nxt[behind * 3 + static_cast<size_t>(k)] += err[k] * 3 / 16;
        nxt[at * 3 + static_cast<size_t>(k)] += err[k] * 5 / 16;
        nxt[ahead * 3 + static_cast<size_t>(k)] += err[k] * 1 / 16;
      }
    }
    std::swap(cur, nxt);
  }
  return out;
}

// The Sixel text for a w x h picture made by reduce_colours (empty when pix is not w*h long).
inline std::string sixel_of(const std::vector<Rgb>& pix, int w, int h) {
  if (w <= 0 || h <= 0 || pix.size() != static_cast<size_t>(w) * static_cast<size_t>(h)) return std::string();
  return vtscreen::detail::sixel_encode(pix.data(), w, w, h);
}

}  // namespace vtmux
