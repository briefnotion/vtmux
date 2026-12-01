// Tests for src/image.h (resample, reduce_colours, sixel_of): the picture work behind vtview.
// sources:
#include <algorithm>
#include <cmath>
#include <limits>
#include <set>
#include <string>
#include <string_view>

#include "check.h"
#include "../src/image.h"

using namespace vtmux;

static Image make(int w, int h, Rgb (*f)(int, int)) {
  Image im;
  im.w = w;
  im.h = h;
  for (int y = 0; y < h; y++)
    for (int x = 0; x < w; x++) im.pix.push_back(f(x, y));
  return im;
}

static int distinct(const std::vector<Rgb>& v) {
  std::set<uint32_t> s;
  for (const Rgb& c : v) s.insert((uint32_t(c.r) << 16) | (uint32_t(c.g) << 8) | c.b);
  return static_cast<int>(s.size());
}

static double mean_error(const std::vector<Rgb>& a, const std::vector<Rgb>& b) {
  double e = 0;
  for (size_t i = 0; i < a.size(); i++) e += std::abs(a[i].r - b[i].r) + std::abs(a[i].g - b[i].g) + std::abs(a[i].b - b[i].b);
  return e / (3.0 * static_cast<double>(a.size()));
}

// Average colour of a picture, per channel.
static void average(const std::vector<Rgb>& v, double out[3]) {
  out[0] = out[1] = out[2] = 0;
  for (const Rgb& c : v) { out[0] += c.r; out[1] += c.g; out[2] += c.b; }
  for (int k = 0; k < 3; k++) out[k] /= static_cast<double>(v.size());
}

// A smooth picture with thousands of colours.
static Rgb photo(int x, int y) {
  return {static_cast<uint8_t>(x * 255 / 127), static_cast<uint8_t>(y * 255 / 95),
          static_cast<uint8_t>(128 + 100 * std::sin(x * 0.11) * std::cos(y * 0.07))};
}

// The picture a Sixel string draws, read back with vtscreen's decoder. False when it does not decode.
static bool decode(const std::string& s, vtscreen::Raster& r) {
  const std::string head = "\x1bP0;1;0q";
  if (s.size() < head.size() + 2 || s.compare(0, head.size(), head) != 0 || s.compare(s.size() - 2, 2, "\x1b\\") != 0) return false;
  return vtscreen::sixel_decode(std::string_view(s).substr(head.size(), s.size() - head.size() - 2), 1, r);
}

static int dist(const Rgb& a, const Rgb& b) { return std::max({std::abs(a.r - b.r), std::abs(a.g - b.g), std::abs(a.b - b.b)}); }

int main() {
  const double nan = std::numeric_limits<double>::quiet_NaN(), inf = std::numeric_limits<double>::infinity();

  {  // sixel_of_pixels: the same picture comes back out of the decoder
    std::vector<Rgb> pix;
    for (int y = 0; y < 13; y++)
      for (int x = 0; x < 20; x++) pix.push_back(x < 10 ? rgb(255, 0, 0) : rgb(0, 90, 200));
    const std::string s = sixel_of(pix, 20, 13);
    vtscreen::Raster d;
    const bool ok = decode(s, d);
    CHECK(ok && d.w == 20 && d.h == 13);
    bool all = ok;
    for (size_t i = 0; all && i < pix.size(); i++) all = d.px[i].a != 0 && dist(d.px[i], pix[i]) <= 3;
    CHECK(all);
    CHECK(sixel_of(pix, 20, 12).empty());   // wrong length
    CHECK(sixel_of(pix, 0, 13).empty());
    CHECK(sixel_of({}, 0, 0).empty());
    CHECK(sixel_of(pix, -20, -13).empty());
  }

  {  // resample: same size gives the same picture
    Image im = make(37, 23, [](int x, int y) { return rgb(uint8_t(x * 7), uint8_t(y * 11), uint8_t(x ^ y)); });
    std::vector<Rgb> same = resample(im, 0, 0, 37, 23, 37, 23);
    CHECK(same == im.pix);
    // a sub-rectangle at its own size is that part of the picture
    std::vector<Rgb> part = resample(im, 5, 3, 10, 8, 10, 8);
    bool ok = part.size() == 80;
    for (int y = 0; ok && y < 8; y++)
      for (int x = 0; ok && x < 10; x++) ok = part[static_cast<size_t>(y) * 10 + x] == im.pix[static_cast<size_t>(y + 3) * 37 + x + 5];
    CHECK(ok);
  }

  {  // a flat colour stays that colour, bigger or smaller
    Image im = make(50, 40, [](int, int) { return rgb(12, 200, 99); });
    for (auto [dw, dh] : {std::pair<int, int>{7, 5}, {50, 40}, {200, 133}, {1, 1}, {49, 3}}) {
      std::vector<Rgb> r = resample(im, 0, 0, 50, 40, dw, dh);
      bool flat = r.size() == static_cast<size_t>(dw) * dh;
      for (const Rgb& c : r) flat = flat && c == rgb(12, 200, 99);
      CHECK(flat);
    }
  }

  {  // making it smaller averages: a black and white checker becomes grey
    Image im = make(64, 64, [](int x, int y) { return ((x + y) & 1) ? rgb(255, 255, 255) : rgb(0, 0, 0); });
    std::vector<Rgb> r = resample(im, 0, 0, 64, 64, 8, 8);
    bool grey = true;
    for (const Rgb& c : r) grey = grey && std::abs(c.r - 128) <= 1 && c.r == c.g && c.g == c.b;
    CHECK(grey);
    // a fraction of a pixel counts by its share: 2 pixels wide, 1 black then 1 white, taken 1.5 wide from 0
    Image two = make(2, 1, [](int x, int) { return x ? rgb(255, 255, 255) : rgb(0, 0, 0); });
    std::vector<Rgb> one = resample(two, 0, 0, 1.5, 1, 1, 1);
    CHECK(one.size() == 1);
    CHECK(std::abs(one[0].r - 85) <= 1);  // (1*0 + 0.5*255) / 1.5
  }

  {  // making it bigger blends: halfway between black and white is grey, and never outside them
    Image two = make(2, 1, [](int x, int) { return x ? rgb(200, 200, 200) : rgb(0, 0, 0); });
    std::vector<Rgb> r = resample(two, 0, 0, 2, 1, 8, 2);
    bool ok = r.size() == 16;
    for (const Rgb& c : r) ok = ok && c.r <= 200;
    CHECK(ok);
    CHECK(r[0].r == 0 && r[7].r == 200);
    CHECK(r[0].r <= r[1].r && r[3].r <= r[4].r && r[6].r <= r[7].r);
  }

  {  // a part that hangs over the edge is cut to the picture; nothing left is empty
    Image im = make(10, 10, [](int, int) { return rgb(1, 2, 3); });
    std::vector<Rgb> r = resample(im, -5, -5, 12, 12, 4, 4);   // really (0,0)-(7,7)
    CHECK(r.size() == 16 && (r[0] == rgb(1, 2, 3)));
    CHECK(resample(im, 20, 20, 5, 5, 4, 4).empty());
    CHECK(resample(im, 0, 0, 0, 5, 4, 4).empty());
    CHECK(resample(im, 0, 0, -3, 5, 4, 4).empty());
    CHECK(resample(im, 0, 0, 10, 10, 0, 4).empty());
    CHECK(resample(im, 0, 0, 10, 10, 4, -1).empty());
    CHECK(resample(im, nan, 0, 10, 10, 4, 4).empty());
    CHECK(resample(im, 0, 0, inf, 10, 4, 4).empty());
    CHECK(resample(Image(), 0, 0, 10, 10, 4, 4).empty());
    CHECK(resample(im, 0, 0, 10, 10, 100000, 100000).empty());   // too big to make
    Image broken;
    broken.w = 5;
    broken.h = 5;                                             // no pixels
    CHECK(resample(broken, 0, 0, 5, 5, 2, 2).empty());
    CHECK(resample(im, 0, 0, 1e300, 1e300, 3, 3).size() == 9);
    CHECK(resample(im, -1e300, -1e300, 10, 10, 3, 3).empty());
  }

  {  // reduce_colours: few colours pass through untouched
    Image im = make(30, 30, [](int x, int) { return rgb(uint8_t(x * 8), 0, 0); });   // 30 colours
    CHECK(reduce_colours(im.pix, 30, 30) == im.pix);
    Image none;
    CHECK(reduce_colours(none.pix, 0, 0).empty());
    CHECK(reduce_colours(im.pix, 30, 29).empty());            // wrong length
    CHECK(reduce_colours(im.pix, -30, -30).empty());
  }

  {  // reduce_colours: a smooth picture is cut to at most 255 colours and still looks like itself
    Image im = make(128, 96, photo);
    CHECK(distinct(im.pix) > 1000);
    std::vector<Rgb> plain = reduce_colours(im.pix, 128, 96, 255, false);
    std::vector<Rgb> dith = reduce_colours(im.pix, 128, 96, 255, true);
    CHECK(plain.size() == im.pix.size() && dith.size() == im.pix.size());
    CHECK(distinct(plain) <= 255 && distinct(dith) <= 255);
    CHECK(distinct(dith) > 100);                              // it really used its colours
    CHECK(mean_error(plain, im.pix) < 6);
    CHECK(mean_error(dith, im.pix) < 12);
    double a[3], b[3], c[3];
    average(im.pix, a); average(dith, b); average(plain, c);
    for (int k = 0; k < 3; k++) { CHECK(std::abs(a[k] - b[k]) < 2); CHECK(std::abs(a[k] - c[k]) < 3); }
    // with fewer colours allowed, fewer are used
    std::vector<Rgb> sixteen = reduce_colours(im.pix, 128, 96, 16, true);
    CHECK(distinct(sixteen) <= 16 && distinct(sixteen) >= 8);
    // limits are pulled in
    CHECK(distinct(reduce_colours(im.pix, 128, 96, 100000, true)) <= 255);
    CHECK(distinct(reduce_colours(im.pix, 128, 96, -5, true)) <= 2);
  }

  {  // two clear groups of colours stay two groups
    Image im = make(40, 40, [](int x, int y) {
      const int n = (x * 7 + y * 13) % 9;
      return x < 20 ? rgb(uint8_t(240 + n), uint8_t(10 + n), uint8_t(10 + n)) : rgb(uint8_t(10 + n), uint8_t(10 + n), uint8_t(240 + n));
    });
    std::vector<Rgb> r = reduce_colours(im.pix, 40, 40, 2, false);
    CHECK(distinct(r) == 2);
    bool ok = true;
    for (int y = 0; y < 40; y++)
      for (int x = 0; x < 40; x++) {
        const Rgb& c = r[static_cast<size_t>(y) * 40 + x];
        ok = ok && (x < 20 ? (c.r > 200 && c.b < 60) : (c.b > 200 && c.r < 60));
      }
    CHECK(ok);
  }

  {  // it works on a picture one pixel wide or tall, and on a big flat one
    Image col = make(1, 700, [](int, int y) { return rgb(uint8_t(y), uint8_t(y * 3), uint8_t(y * 5)); });
    CHECK(distinct(reduce_colours(col.pix, 1, 700)) <= 255);
    Image row = make(700, 1, [](int x, int) { return rgb(uint8_t(x), uint8_t(x * 3), uint8_t(x * 5)); });
    CHECK(distinct(reduce_colours(row.pix, 700, 1)) <= 255);
    Image one = make(1, 1, [](int, int) { return rgb(9, 9, 9); });
    CHECK(reduce_colours(one.pix, 1, 1) == one.pix);
  }

  {  // the whole path: cut out, shrink, reduce, Sixel, decode: close to the cut-out
    Image im = make(256, 192, photo);
    std::vector<Rgb> part = resample(im, 20, 10, 200, 150, 100, 75);
    std::vector<Rgb> few = reduce_colours(part, 100, 75);
    const std::string s = sixel_of(few, 100, 75);
    vtscreen::Raster d;
    const bool ok = decode(s, d);
    CHECK(ok && d.w == 100 && d.h == 75);
    bool all = ok;
    for (size_t i = 0; all && i < few.size(); i++) all = d.px[i].a != 0 && dist(d.px[i], few[i]) <= 3;
    CHECK(all);
  }

  {  // a photograph with more than 255 colours handed straight to the encoder still gives a picture
    Image im = make(128, 96, photo);
    vtscreen::Raster d;
    const bool ok = decode(sixel_of(im.pix, 128, 96), d);
    CHECK(ok && d.w == 128 && d.h == 96);
    CHECK(distinct(d.px) <= 255);
  }

  std::printf("%s (%d failures)\n", failures ? "FAILED" : "all image tests passed", failures);
  return failures ? 1 : 0;
}
