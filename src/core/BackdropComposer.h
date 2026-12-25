// license:GPLv3+

#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <vector>

// Rebuild a backglass picture from a desktop backdrop.
//
// Desktop backdrops are screen overlays: the art is often split in a left and a right part along the screen borders, the middle being left empty for
// the playfield view, or shown twice side by side. Both parts are usually crops of the same backglass, each with the score windows of its side.
// This finds the parts, how they overlap (position, height and slight difference of scale), and blends them back in a single picture.
//
// This is a plain image to image operation, without dependency on the player, to allow testing it separately.
namespace BackdropComposer
{

struct Rect
{
   float x0, y0, x1, y1;
};

struct Layout
{
   int width = 0, height = 0; // Backdrop size
   int leftX = 0, leftW = 0; // Left part, or the full picture if there is a single part
   int rightX = 0, rightW = 0; // Right part, without right part if rightW is 0
   int top = 0, bottom = 0; // Rows with the art: backdrops may show it on a wall, with a floor under it
   bool isRoom = false; // The backdrop is a room with a floor, which has been removed
   bool overlap = false; // The right part shows the same art as the left one, otherwise it is simply set next to it
   // Position of the right part relatively to the left one: x = (x - rightX) * scaleX + shiftX, y = y + shiftY
   float shiftX = 0.f, shiftY = 0.f, scaleX = 1.f;
   float score = 0.f; // Correlation of the overlap (1 = same picture)
   float originX = 0.f, contentW = 0.f, contentH = 0.f; // Rebuilt picture, in backdrop pixels relatively to the left part
   float aspect = 1.f; // Width / height of the rebuilt picture as it is seen on a desktop, where the backdrop is stretched to the screen
   // For each row (from top), columns between which the backdrop is empty between both parts. It is not always a band: it may follow the shape of the playfield.
   std::vector<int> emptyStart, emptyEnd;

   bool IsRight(const float x) const { return rightW > 0 && x >= static_cast<float>(rightX); }
   bool IsOutside(const float x) const { return x < static_cast<float>(leftX) || (rightW > 0 && x >= static_cast<float>(leftX + leftW) && x < static_cast<float>(rightX)); }
   // Map a rectangle of the backdrop to the picture, in backdrop pixels relatively to the left part
   Rect ToContent(const Rect& r) const
   {
      if (IsRight(r.x0))
      {
         const float rx = static_cast<float>(rightX);
         return { (r.x0 - rx) * scaleX + shiftX, r.y0 + shiftY, (r.x1 - rx) * scaleX + shiftX, r.y1 + shiftY };
      }
      const float lx = static_cast<float>(leftX);
      return { r.x0 - lx, r.y0, r.x1 - lx, r.y1 };
   }
   // Map a rectangle of the backdrop to the panel (unit size)
   Rect ToPanel(const Rect& r) const
   {
      const Rect c = ToContent(r);
      const float t = static_cast<float>(top);
      return { (c.x0 - originX) / contentW, (c.y0 - t) / contentH, (c.x1 - originX) / contentW, (c.y1 - t) / contentH };
   }
};

// 8 bits per channel image, 3 or 4 channels
struct Image
{
   const uint8_t* data;
   int width, height, bpp;
   const uint8_t* At(const int x, const int y) const { return data + (static_cast<size_t>(y) * width + x) * bpp; }
};

namespace Detail
{
struct Gray
{
   int w = 0, h = 0;
   std::vector<float> v;
   float At(int x, int y) const { return v[static_cast<size_t>(y) * w + x]; }
   float Sample(const float x, const int y) const
   {
      const int ix = static_cast<int>(x);
      const float f = x - static_cast<float>(ix);
      return At(ix, y) * (1.f - f) + At(std::min(ix + 1, w - 1), y) * f;
   }
};

// Reduce by averaging blocks of n x n pixels
inline Gray Reduce(const Image& img, const int n)
{
   Gray g;
   g.w = img.width / n;
   g.h = img.height / n;
   g.v.resize(static_cast<size_t>(g.w) * g.h);
   for (int y = 0; y < g.h; y++)
      for (int x = 0; x < g.w; x++)
      {
         int sum = 0;
         for (int j = 0; j < n; j++)
         {
            const uint8_t* p = img.At(x * n, y * n + j);
            for (int i = 0; i < n; i++, p += img.bpp)
               sum += p[0] + 2 * p[1] + p[2];
         }
         g.v[static_cast<size_t>(y) * g.w + x] = static_cast<float>(sum) / static_cast<float>(4 * n * n);
      }
   return g;
}

// Normalized correlation between the left and the right part, over their common area which is not empty. Unlike a difference, not fooled by
// a dark or uniform art, nor by parts of different brightness.
struct Parts
{
   int leftX, leftW, rightX, rightW, top, bottom;
   std::vector<int> emptyStart, emptyEnd; // For each row from top
};

inline float Correlation(const Gray& g, const Parts& p, const float shift, const int dy, const float scale, const int step, const int stepY, int& count)
{
   const int x0 = std::max(0, static_cast<int>(std::ceil(shift)));
   const int x1 = std::min(p.leftW, static_cast<int>(shift + static_cast<float>(p.rightW - 1) * scale));
   const int y0 = std::max(p.top, p.top + dy), y1 = std::min(p.bottom, p.bottom + dy);
   double sa = 0., sb = 0., saa = 0., sbb = 0., sab = 0.;
   count = 0;
   for (int y = y0; y < y1; y += stepY)
   {
      const int xEnd = std::min(x1, p.emptyStart[y - p.top] - p.leftX);
      const float rightStart = static_cast<float>(p.emptyEnd[y - dy - p.top]);
      for (int x = x0; x < xEnd; x += step)
      {
         const float rx = static_cast<float>(p.rightX) + (static_cast<float>(x) - shift) / scale;
         if (rx < rightStart)
            continue;
         const float a = g.At(p.leftX + x, y);
         const float b = g.Sample(rx, y - dy);
         sa += a;
         sb += b;
         saa += a * a;
         sbb += b * b;
         sab += a * b;
         count++;
      }
   }
   if (count < 60)
      return -1.f;
   const double n = count;
   const double va = saa - sa * sa / n, vb = sbb - sb * sb / n;
   if (va < 20. * n || vb < 20. * n) // Uniform area: no information
      return -1.f;
   return static_cast<float>((sab - sa * sb / n) / std::sqrt(va * vb));
}

inline float SmoothStep(const float a, const float b, const float x)
{
   const float t = std::clamp((x - a) / (b - a), 0.f, 1.f);
   return t * t * (3.f - 2.f * t);
}

inline void SampleRGB(const Image& img, const float x, const float y, const int minX, const int maxX, float* const rgb)
{
   const float cx = std::clamp(x, static_cast<float>(minX), static_cast<float>(maxX - 1)), cy = std::clamp(y, 0.f, static_cast<float>(img.height - 1));
   const int ix = static_cast<int>(cx), iy = static_cast<int>(cy);
   const int ix1 = std::min(ix + 1, maxX - 1), iy1 = std::min(iy + 1, img.height - 1);
   const float fx = cx - static_cast<float>(ix), fy = cy - static_cast<float>(iy);
   const uint8_t *const a = img.At(ix, iy), *const b = img.At(ix1, iy), *const c = img.At(ix, iy1), *const d = img.At(ix1, iy1);
   const float wa = (1.f - fx) * (1.f - fy), wb = fx * (1.f - fy), wc = (1.f - fx) * fy, wd = fx * fy;
   const auto alpha = [&img](const uint8_t* const p) { return img.bpp == 4 ? static_cast<float>(p[3]) * static_cast<float>(1. / 255.) : 1.f; }; // Transparent parts are black
   const float aa = wa * alpha(a), ab = wb * alpha(b), ac = wc * alpha(c), ad = wd * alpha(d);
   for (int i = 0; i < 3; i++)
      rgb[i] = aa * a[i] + ab * b[i] + ac * c[i] + ad * d[i];
}
}

// A column (or row) is empty when it is transparent or of uniform color, like the band left for the playfield view
inline bool IsEmptyLine(const Image& img, const bool isColumn, const int index)
{
   double sum = 0., sum2 = 0.;
   int n = 0;
   const int count = isColumn ? img.height : img.width;
   for (int i = 0; i < count; i += 4) // Sampled for speed
   {
      const uint8_t* const p = isColumn ? img.At(index, i) : img.At(i, index);
      if (img.bpp == 4 && p[3] <= 24)
         continue;
      const double l = (p[0] + p[1] + p[2]) / 3;
      sum += l;
      sum2 += l * l;
      n++;
   }
   if (n == 0)
      return true;
   const double mean = sum / n;
   return sum2 / n - mean * mean < 36.; // Standard deviation under 6
}

// Some backdrops show a room instead of a backglass: a wall, with a wooden floor under it. Returns the first row of the floor, or the height of the image without one.
inline int FindFloor(const Image& img)
{
   // Share of the pixels of each row with the color of wood
   const int w = img.width, h = img.height, step = std::max(1, w / 240);
   std::vector<float> wood(h);
   for (int y = 0; y < h; y++)
   {
      int count = 0, total = 0;
      for (int x = 0; x < w; x += step, total++)
      {
         const uint8_t* const p = img.At(x, y);
         const int r = p[0], g = p[1], b = p[2];
         count += g >= b && (r - b) * 4 > r && (r - g) * 6 > r && (r - g) * 10 < r * 7 && (img.bpp == 3 || p[3] > 24) ? 1 : 0;
      }
      wood[y] = static_cast<float>(count) / static_cast<float>(total);
   }
   // From the bottom, as long as the rows are made of wood (a few pixels of a reflection or of a dark gap between boards are allowed)
   const int smooth = std::max(1, h / 25); // Rows between the boards may have another color
   int floor = h;
   float sum = 0.f;
   for (int y = h - 1; y >= 0; y--)
   {
      sum += wood[y];
      if (y + smooth < h)
         sum -= wood[y + smooth];
      if (y + smooth <= h && sum < 0.75f * static_cast<float>(smooth))
         break;
      if (wood[y] > 0.7f)
         floor = y;
   }
   if (h - floor < h / 6 || floor < h / 4) // Too small to be a floor, or a picture with warm colors
      return h;
   // The wall must be something else
   float above = 0.f;
   const int from = std::max(0, floor - h / 8);
   for (int y = from; y < floor; y++)
      above += wood[y];
   return above < 0.5f * static_cast<float>(floor - from) ? floor : h;
}

// Look for the picture of the backglass hung on the wall of a room: a filled rectangle with many colors, on a wall without. Returns an empty area if there is none.
inline Rect FindPictureOnWall(const Image& img)
{
   const int n = std::max(1, img.width / 80);
   const int mw = img.width / n, mh = img.height / n;
   std::vector<uint8_t> hue(static_cast<size_t>(mw) * mh); // 0 without color, or 1 + hue
   constexpr int nHues = 12;
   size_t nColored = 0;
   for (int y = 0; y < mh; y++)
      for (int x = 0; x < mw; x++)
      {
         int count = 0, total = 0, rgb[3] = {};
         for (int j = 0; j < n; j += std::max(1, n / 5))
            for (int i = 0; i < n; i += std::max(1, n / 5), total++)
            {
               const uint8_t* const p = img.At(x * n + i, y * n + j);
               const int hi = std::max({ p[0], p[1], p[2] }), lo = std::min({ p[0], p[1], p[2] });
               if (hi > 70 && ((hi - lo) * 20 > hi * 9 || (p[2] >= p[0] && (hi - lo) * 5 > hi))) // Walls have dull and mostly warm colors
               {
                  count++;
                  for (int c = 0; c < 3; c++)
                     rgb[c] += p[c];
               }
            }
         if (count * 4 < total)
            continue;
         const int hi = std::max({ rgb[0], rgb[1], rgb[2] }), lo = std::min({ rgb[0], rgb[1], rgb[2] });
         const float range = static_cast<float>(std::max(1, hi - lo));
         float h = hi == rgb[0] ? static_cast<float>(rgb[1] - rgb[2]) / range : hi == rgb[1] ? 2.f + static_cast<float>(rgb[2] - rgb[0]) / range : 4.f + static_cast<float>(rgb[0] - rgb[1]) / range;
         if (h < 0.f)
            h += 6.f;
         hue[static_cast<size_t>(y) * mw + x] = static_cast<uint8_t>(1 + std::min(nHues - 1, static_cast<int>(h * nHues / 6.f)));
         nColored++;
      }
   Rect best { 0.f, 0.f, 0.f, 0.f };
   if (nColored * 2 > hue.size()) // Not a wall with something on it
      return best;

   // Groups of colored blocks
   std::vector<uint8_t> seen(hue.size());
   std::vector<int> stack;
   int bestHues = 3;
   for (int start = 0; start < static_cast<int>(hue.size()); start++)
   {
      if (seen[start] || hue[start] == 0)
         continue;
      int x0 = mw, x1 = 0, y0 = mh, y1 = 0, count = 0, perHue[nHues] = {};
      std::vector<int> columns(mw), rows(mh);
      stack.assign(1, start);
      seen[start] = 1;
      while (!stack.empty())
      {
         const int i = stack.back(), x = i % mw, y = i / mw;
         stack.pop_back();
         x0 = std::min(x0, x);
         x1 = std::max(x1, x + 1);
         y0 = std::min(y0, y);
         y1 = std::max(y1, y + 1);
         count++;
         columns[x]++;
         rows[y]++;
         perHue[hue[i] - 1]++;
         for (int dy = -1; dy <= 1; dy++)
            for (int dx = -1; dx <= 1; dx++)
            {
               const int nx = x + dx, ny = y + dy;
               if (nx < 0 || ny < 0 || nx >= mw || ny >= mh)
                  continue;
               const int k = ny * mw + nx;
               if (!seen[k] && hue[k])
               {
                  seen[k] = 1;
                  stack.push_back(k);
               }
            }
      }
      // Ignore the few blocks of the wall linked to the picture
      while (x0 < x1 && columns[x0] * 4 < y1 - y0)
         x0++;
      while (x1 > x0 && columns[x1 - 1] * 4 < y1 - y0)
         x1--;
      while (y0 < y1 && rows[y0] * 4 < x1 - x0)
         y0++;
      while (y1 > y0 && rows[y1 - 1] * 4 < x1 - x0)
         y1--;
      const int cw = x1 - x0, ch = y1 - y0;
      if (cw < mw / 8 || ch < mh / 5 || cw * 10 < ch * 7 || cw * 10 > ch * 18 || count * 100 < cw * ch * 55)
         continue;
      int nUsed = 0;
      for (const int c : perHue)
         nUsed += c * 25 > count ? 1 : 0;
      if (nUsed > bestHues)
      {
         bestHues = nUsed;
         best = { static_cast<float>(x0 * n), static_cast<float>(y0 * n), static_cast<float>(x1 * n), static_cast<float>(y1 * n) };
      }
   }
   return best;
}

inline Layout AnalyzeArt(const Image& img, int backdropHeight);

inline Layout Analyze(const Image& img)
{
   // Look for a room on a reduced image: the grain of the wood and of the walls would hide the overall look
   const int k = std::max(1, (img.width + 479) / 480);
   const int rw = img.width / k, rh = img.height / k;
   std::vector<uint8_t> pixels(static_cast<size_t>(rw) * rh * img.bpp);
   for (int y = 0; y < rh; y++)
      for (int x = 0; x < rw; x++)
         for (int c = 0; c < img.bpp; c++)
         {
            int sum = 0;
            for (int j = 0; j < k; j++)
               for (int i = 0; i < k; i++)
                  sum += img.At(x * k + i, y * k + j)[c];
            pixels[(static_cast<size_t>(y) * rw + x) * img.bpp + c] = static_cast<uint8_t>(sum / (k * k));
         }
   const Image reduced { pixels.data(), rw, rh, img.bpp };
   int floor = FindFloor(reduced);
   if (floor >= reduced.height)
      return AnalyzeArt(img, img.height);
   floor -= 2 + floor / 50; // Without the edge of the floor
   const Image reducedWall { reduced.data, reduced.width, floor, reduced.bpp };
   Layout layout;
   if (const Rect picture = FindPictureOnWall(reducedWall); picture.x1 > picture.x0)
   {
      layout.leftX = static_cast<int>(picture.x0) * k;
      layout.leftW = static_cast<int>(picture.x1 - picture.x0) * k;
      layout.top = static_cast<int>(picture.y0) * k;
      layout.bottom = static_cast<int>(picture.y1) * k;
      layout.contentW = static_cast<float>(layout.leftW);
      layout.contentH = static_cast<float>(layout.bottom - layout.top);
      layout.aspect = layout.contentW / layout.contentH;
   }
   else
   {
      const Image wall { img.data, img.width, floor * k, img.bpp };
      layout = AnalyzeArt(wall, img.height);
      if (!layout.overlap || layout.score < 0.8f)
      {
         // Not the backglass standing on a floor, but the decor of a room: its overall look is what matters here too
         layout = AnalyzeArt(reducedWall, reduced.height);
         const float scale = static_cast<float>(k);
         layout.leftX *= k;
         layout.leftW *= k;
         layout.rightX *= k;
         layout.rightW *= k;
         layout.top *= k;
         layout.bottom *= k;
         layout.shiftX *= scale;
         layout.shiftY *= scale;
         layout.originX *= scale;
         layout.contentW *= scale;
         layout.contentH *= scale;
         for (std::vector<int>* const border : { &layout.emptyStart, &layout.emptyEnd })
         {
            std::vector<int> rows(border->size() * k);
            for (size_t i = 0; i < rows.size(); i++)
               rows[i] = (*border)[i / k] * k;
            *border = std::move(rows);
         }
      }
   }
   layout.isRoom = true;
   layout.width = img.width;
   layout.height = img.height;
   return layout;
}

// The image may only be the upper part of the backdrop
inline Layout AnalyzeArt(const Image& img, const int backdropHeight)
{
   Layout layout;
   const int w = img.width, h = img.height;
   layout.width = w;
   layout.height = h;
   int top = 0, bottom = h;

   // Reduced map of the dark (or transparent) areas
   const int n = std::max(1, w / 480);
   const int mw = w / n, mh = h / n;
   std::vector<uint8_t> dark(static_cast<size_t>(mw) * mh);
   for (int y = 0; y < mh; y++)
      for (int x = 0; x < mw; x++)
      {
         int peak = 0;
         for (int j = 0; j < n; j += std::max(1, n / 2))
            for (int i = 0; i < n; i += std::max(1, n / 2))
            {
               const uint8_t* const p = img.At(x * n + i, y * n + j);
               if (img.bpp == 3 || p[3] > 24)
                  peak = std::max({ peak, static_cast<int>(p[0]), static_cast<int>(p[1]), static_cast<int>(p[2]) });
            }
         dark[static_cast<size_t>(y) * mw + x] = peak <= 20;
      }
   const auto isDark = [&](const int x, const int y) { return dark[static_cast<size_t>(y) * mw + x] != 0; };

   // Empty band between both parts, for the view of the playfield: the columns with the longest dark run, starting from the top or the bottom of the image
   struct Run
   {
      int start = 0, end = 0;
      int Length() const { return end - start; }
   };
   std::vector<Run> runs(mw);
   for (int x = 0; x < mw; x++)
      for (int y = 0; y < mh; y++)
      {
         const int start = y;
         int gaps = 0; // Allow a few lighter pixels (compression noise)
         int end = y;
         while (y < mh && gaps <= 1)
         {
            if (isDark(x, y))
            {
               end = y + 1;
               gaps = 0;
            }
            else
               gaps++;
            y++;
         }
         if (end - start > runs[x].Length() && (start <= mh / 16 || end >= mh - mh / 16))
            runs[x] = { start, end };
      }
   int longest = 0;
   for (int x = mw / 5; x < mw * 4 / 5; x++)
      longest = std::max(longest, runs[x].Length());
   Run band; // Columns
   if (longest >= mh * 11 / 20)
      for (int x = mw / 8; x < mw * 7 / 8; x++)
      {
         const int start = x;
         while (x < mw * 7 / 8 && runs[x].Length() >= longest - std::max(2, mh / 40))
            x++;
         if (x - start > band.Length())
            band = { start, x };
      }
   bool hasBand = band.Length() >= std::max(3, mw / 100);
   if (hasBand)
   {
      // The art is as high as the band: what is over or under it is the decor of the backdrop (floor,...)
      const Run& rows = runs[(band.start + band.end) / 2];
      if (rows.start > mh / 16)
         top = rows.start * n;
      if (rows.end < mh - mh / 40)
         bottom = rows.end * n;
      layout.leftW = band.start * n;
      layout.rightX = band.end * n;
      layout.rightW = w - layout.rightX;
   }
   else
   {
      // The band may also be of another uniform color
      constexpr int step = 2;
      int bestStart = 0, bestLength = 0;
      for (int x = 0; x < w; x += step)
      {
         if (!IsEmptyLine(img, true, x))
            continue;
         const int start = x;
         while (x < w && IsEmptyLine(img, true, x))
            x += step;
         if (start > 0 && x < w && x - start > bestLength)
         {
            bestStart = start;
            bestLength = x - start;
         }
      }
      if (bestLength >= w / 10)
      {
         hasBand = true;
         layout.leftW = bestStart;
         layout.rightX = bestStart + bestLength;
         layout.rightW = w - layout.rightX;
      }
      else
         layout.leftW = w;
   }

   // A dark line across the full width in the lower part separates the art from the decor under it. If there was no straight band, this may be all there is to see it
   for (int y = mh * 95 / 100 - 1; y >= mh * 11 / 20; y--)
   {
      int count = 0;
      for (int x = 0; x < mw; x++)
         count += isDark(x, y) ? 1 : 0;
      if (count >= mw * 98 / 100 && y * n < bottom)
      {
         bottom = y * n;
         break;
      }
   }

   // Remove the empty borders
   {
      constexpr int step = 2;
      int t = top, b = bottom;
      while (t < b && IsEmptyLine(img, false, t))
         t += step;
      while (b > t + step && IsEmptyLine(img, false, b - step))
         b -= step;
      if (b - t > h / 8)
      {
         top = t;
         bottom = b;
      }
      const auto isColumnEmpty = [&](const int x)
      {
         int count = 0;
         const int mx = std::min(x / n, mw - 1), y0 = top / n, y1 = std::min(bottom / n, mh);
         for (int y = y0; y < y1; y++)
            count += isDark(mx, y) ? 0 : 1;
         return count <= (y1 - y0) / 100;
      };
      while (layout.leftX < layout.leftW / 2 && isColumnEmpty(layout.leftX))
         layout.leftX += n;
      layout.leftW -= layout.leftX;
      if (hasBand)
         while (layout.rightW > w / 16 && isColumnEmpty(layout.rightX + layout.rightW - 1))
            layout.rightW -= n;
      else
         while (layout.leftW > w / 2 && isColumnEmpty(layout.leftX + layout.leftW - 1))
            layout.leftW -= n;
   }

   // Without empty band, look for 2 copies side by side: the second one starts somewhere around the middle
   if (!hasBand)
   {
      const int m = std::max(1, w / 320);
      const Detail::Gray coarse = Detail::Reduce(img, m);
      const auto match = [](const Detail::Gray& g, const int offset, const int t, const int b, const int step)
      {
         Detail::Parts p { 0, offset, offset, g.w - offset, t, b, {}, {} };
         p.emptyStart.assign(b - t, offset);
         p.emptyEnd.assign(b - t, offset);
         int count;
         return Detail::Correlation(g, p, 0.f, 0, 1.f, step, step, count);
      };
      float best = -1.f;
      int bestOffset = 0;
      for (int offset = coarse.w * 3 / 10; offset < coarse.w * 7 / 10; offset++)
         if (const float score = match(coarse, offset, (top + m - 1) / m, std::min(bottom / m, coarse.h), 2); score > best)
         {
            best = score;
            bestOffset = offset;
         }
      layout.score = best;
      if (best >= 0.55f)
      {
         const Detail::Gray fine = Detail::Reduce(img, 1);
         best = -1.f;
         int offset = bestOffset * m;
         for (int o = (bestOffset - 1) * m; o <= (bestOffset + 1) * m; o++)
            if (const float score = match(fine, o, top, bottom, 7); score > best)
            {
               best = score;
               offset = o;
            }
         hasBand = true;
         layout.leftX = 0;
         layout.leftW = layout.rightX = offset;
         layout.rightW = w - offset;
      }
   }

   layout.top = top;
   layout.bottom = bottom;
   layout.contentW = static_cast<float>(layout.leftW);
   layout.contentH = static_cast<float>(bottom - top);
   if (hasBand)
   {
      // Extend the band on each row over the dark pixels next to it, to follow its shape
      const int leftEnd = layout.leftX + layout.leftW;
      layout.emptyStart.assign(bottom - top, leftEnd);
      layout.emptyEnd.assign(bottom - top, layout.rightX);
      const int my0 = top / n, my1 = std::min((bottom + n - 1) / n, mh);
      std::vector<int> starts(my1 - my0), ends(my1 - my0);
      size_t emptyArea = 0;
      for (int y = my0; y < my1; y++)
      {
         int x = leftEnd / n - 1;
         while (x > layout.leftX / n && isDark(x, y))
            x--;
         starts[y - my0] = x + 1;
         x = layout.rightX / n;
         while (x < (layout.rightX + layout.rightW) / n - 1 && isDark(x, y))
            x++;
         ends[y - my0] = x;
         emptyArea += leftEnd / n - starts[y - my0] + ends[y - my0] - layout.rightX / n;
      }
      // Art drawn on a black background, instead of a picture with a hole: keep the background
      const bool isShaped = static_cast<float>(emptyArea) < 0.45f * static_cast<float>((layout.leftW + layout.rightW) / n) * static_cast<float>(my1 - my0);
      // The shape is made of long slanted lines, starting from the band: ignore the dark areas of the art touching the band (they start and end abruptly)
      const auto keepSlanted = [&](std::vector<int>& border, const int bandX, const int partW)
      {
         const int count = static_cast<int>(border.size()), jump = std::max(3, partW / 14);
         const auto extent = [&](const int i) { return std::abs(border[i] - bandX); };
         // Remove the noise first (letters of the art,...)
         const std::vector<int> raw = border;
         for (int i = 0; i < count; i++)
         {
            int window[7], k = 0;
            for (int j = std::max(0, i - 3); j <= std::min(count - 1, i + 3); j++)
               window[k++] = raw[j];
            std::nth_element(window, window + k / 2, window + k);
            border[i] = window[k / 2];
         }
         for (int start = 0; start < count;)
         {
            int end = start + 1;
            while (end < count && std::abs(border[end] - border[end - 1]) <= jump)
               end++;
            int maxExtent = extent(start);
            for (int i = start; i < end; i++)
               maxExtent = std::max(maxExtent, extent(i));
            const bool isSlanted = maxExtent > jump && (end - start) >= count * 2 / 5;
            for (int i = start; i < end; i++)
               if (!isSlanted)
                  border[i] = bandX;
            start = end;
         }
      };
      if (isShaped)
      {
         keepSlanted(starts, leftEnd / n, layout.leftW / n);
         keepSlanted(ends, layout.rightX / n, layout.rightW / n);
         for (int y = top; y < bottom; y++)
         {
            // Ignore what is not shared with the rows around
            const int i = std::min(y / n, my1 - 1) - my0;
            int s = 0, e = w;
            for (int k = std::max(0, i - 3); k <= std::min(static_cast<int>(starts.size()) - 1, i + 3); k++)
            {
               s = std::max(s, starts[k]);
               e = std::min(e, ends[k]);
            }
            if (s * n < leftEnd - 2 * n)
               layout.emptyStart[y - top] = s * n;
            if (e * n > layout.rightX + 2 * n)
               layout.emptyEnd[y - top] = e * n;
         }
      }

      // Find how the parts overlap, on a reduced image, then refine
      const auto reduceParts = [&](const Detail::Gray& g, const int m)
      {
         Detail::Parts p { layout.leftX / m, layout.leftW / m, (layout.rightX + m - 1) / m, 0, (top + m - 1) / m, std::min(bottom / m, g.h), {}, {} };
         p.rightW = std::min(layout.rightW / m, g.w - p.rightX);
         for (int y = p.top; y < p.bottom; y++)
         {
            const int i = std::clamp(y * m - top, 0, bottom - top - 1);
            p.emptyStart.push_back(layout.emptyStart[i] / m - 1);
            p.emptyEnd.push_back(layout.emptyEnd[i] / m + 2);
         }
         return p;
      };
      const int m = std::max(1, w / 320);
      const Detail::Gray coarse = Detail::Reduce(img, m);
      const Detail::Parts cp = reduceParts(coarse, m);
      const int smallest = std::min(cp.leftW, cp.rightW);
      const float partArea = static_cast<float>(smallest) * static_cast<float>(cp.bottom - cp.top) * 0.1f; // Number of samples in a full part
      float best = -1.f, bestShift = 0.f, bestScale = 1.f;
      int bestDy = 0;
      const int maxDy = std::max(2, coarse.h / 40) & ~1;
      for (int is = -4; is <= 4; is++)
         for (int dy = -maxDy; dy <= maxDy; dy += 2) // Every other line, refined below
            for (int shift = -smallest / 5; shift <= cp.leftW - 4; shift++)
            {
               const float scale = 1.f + 0.025f * static_cast<float>(is);
               int count;
               const float score = Detail::Correlation(coarse, cp, static_cast<float>(shift), dy, scale, 2, 5, count);
               // Require a better match for a small overlap, and favor the simplest placement
               const float part = static_cast<float>(count) / partArea;
               const float adjusted = score - 3.f * std::max(0.f, 0.15f - part) - 0.01f * static_cast<float>(std::abs(dy)) - 1.2f * std::abs(scale - 1.f);
               if (score > 0.f && adjusted > best)
               {
                  best = adjusted;
                  layout.score = score;
                  bestShift = static_cast<float>(shift);
                  bestDy = dy;
                  bestScale = scale;
               }
            }
      layout.overlap = best >= 0.45f;
      if (layout.overlap)
      {
         const int f = std::max(1, m / 4);
         const Detail::Gray fine = f == m ? coarse : Detail::Reduce(img, f);
         const Detail::Parts fp = reduceParts(fine, f);
         const float ratio = static_cast<float>(m) / static_cast<float>(f);
         const float centerShift = bestShift * ratio, centerScale = bestScale;
         const int centerDy = static_cast<int>(static_cast<float>(bestDy) * ratio), range = static_cast<int>(ratio) + 1;
         float fineBest = -1.f;
         for (int is = -2; is <= 2; is++)
            for (int dy = centerDy - range; dy <= centerDy + range; dy++)
               for (int ds = -2 * range; ds <= 2 * range; ds++)
               {
                  const float scale = centerScale + 0.006f * static_cast<float>(is), shift = centerShift + static_cast<float>(ds);
                  int count;
                  const float score = Detail::Correlation(fine, fp, shift, dy, scale, 5, 6, count) - 0.5f * std::abs(scale - 1.f);
                  if (score > fineBest)
                  {
                     fineBest = score;
                     bestShift = shift;
                     bestDy = dy;
                     bestScale = scale;
                  }
               }
         layout.shiftX = bestShift * static_cast<float>(f);
         layout.shiftY = static_cast<float>(bestDy * f);
         layout.scaleX = bestScale;
      }
      else
         layout.shiftX = static_cast<float>(layout.leftW); // Unrelated parts: simply put side by side
      const float rightEnd = layout.shiftX + static_cast<float>(layout.rightW) * layout.scaleX;
      layout.originX = std::min(0.f, layout.shiftX);
      layout.contentW = std::max(static_cast<float>(layout.leftW), rightEnd) - layout.originX;
   }

   // Backdrops are stretched to the screen, which is a 16:9 one for nearly all of the tables using these layouts
   constexpr float screenAspect = static_cast<float>(16. / 9.);
   const float imageAspect = static_cast<float>(w) / static_cast<float>(backdropHeight);
   layout.aspect = layout.contentW / layout.contentH * (imageAspect < 1.7f && layout.rightW > 0 ? screenAspect / imageAspect : 1.f);
   return layout;
}

// Render the rebuilt picture to an RGB image. The score windows are only drawn on the part of their side, so take the picture around each of them
// (given in backdrop pixels) from the part it belongs to.
inline void Compose(const Image& img, const Layout& layout, const std::vector<Rect>& windows, uint8_t* const out, const int outW, const int outH)
{
   using namespace Detail;
   const float leftX = static_cast<float>(layout.leftX), leftW = static_cast<float>(layout.leftW), rightX = static_cast<float>(layout.rightX), rightW = static_cast<float>(layout.rightW);
   const float rightEnd = layout.shiftX + rightW * layout.scaleX;
   const int leftEndX = layout.leftX + layout.leftW, rightEndX = layout.rightX + layout.rightW;
   const int rows = layout.bottom - layout.top;
   const float edge = std::max(1.f, 0.004f * static_cast<float>(layout.width)); // Blend at the border of the empty area
   const float inset = std::max(1.f, 0.003f * static_cast<float>(layout.width));

   // Vertical seam, in the common area where both parts are the most similar
   float seam = leftW, seamWidth = 1.f;
   if (layout.rightW > 0 && layout.overlap)
   {
      const float common = std::min(leftW, rightEnd) - std::max(0.f, layout.shiftX);
      seamWidth = std::clamp(0.15f * common, 1.f, 0.03f * static_cast<float>(layout.width));
      {
         float best = 1e30f;
         for (int i = 0; i <= 24; i++)
         {
            const float x = std::max(0.f, layout.shiftX) + common * (0.12f + 0.76f * static_cast<float>(i) / 24.f);
            float diff = 0.f;
            int count = 0;
            for (float y = static_cast<float>(layout.top); y < static_cast<float>(layout.bottom); y += 6.f)
               for (int k = -2; k <= 2; k++, count++)
               {
                  float a[3], b[3];
                  const float sx = x + 0.25f * static_cast<float>(k) * seamWidth;
                  SampleRGB(img, leftX + sx, y, layout.leftX, leftEndX, a);
                  SampleRGB(img, rightX + (sx - layout.shiftX) / layout.scaleX, y - layout.shiftY, layout.rightX, rightEndX, b);
                  diff += std::abs(a[0] - b[0]) + std::abs(a[1] - b[1]) + std::abs(a[2] - b[2]);
               }
            diff = diff / static_cast<float>(count) + 6.f * std::abs(static_cast<float>(i) / 12.f - 1.f); // Favor the middle
            if (diff < best)
            {
               best = diff;
               seam = x;
            }
         }
      }
   }

   // Windows, in the space of the rebuilt picture
   struct Window
   {
      Rect r;
      bool right;
   };
   std::vector<Window> areas;
   if (layout.overlap)
      for (const Rect& r : windows)
         if (!layout.IsOutside(r.x0))
            areas.push_back({ layout.ToContent(r), layout.IsRight(r.x0) });

   std::vector<float> cover(static_cast<size_t>(outW) * outH, 1.f); // 0 where none of the parts has the art
   bool hasHole = false;
   const float feather = 0.012f * static_cast<float>(layout.width), margin = 0.008f * static_cast<float>(layout.width);
   for (int oy = 0; oy < outH; oy++)
   {
      const float y = (static_cast<float>(oy) + 0.5f) / static_cast<float>(outH) * layout.contentH + static_cast<float>(layout.top) - 0.5f;
      const float ry = y - layout.shiftY;
      const int row = std::clamp(static_cast<int>(y) - layout.top, 0, rows - 1), rowRight = std::clamp(static_cast<int>(ry) - layout.top, 0, rows - 1);
      for (int ox = 0; ox < outW; ox++)
      {
         const float x = (static_cast<float>(ox) + 0.5f) / static_cast<float>(outW) * layout.contentW + layout.originX - 0.5f;
         const size_t index = static_cast<size_t>(oy) * outW + ox;
         float weightLeft = 1.f, weightRight = 0.f;
         float srcRight = 0.f;
         if (layout.rightW > 0)
         {
            srcRight = rightX + (x - layout.shiftX) / layout.scaleX;
            float weight = SmoothStep(seam - seamWidth, seam + seamWidth, x);
            for (const Window& a : areas)
            {
               const float dx = std::max({ a.r.x0 - margin - x, x - a.r.x1 - margin, 0.f }), dy = std::max({ a.r.y0 - margin - y, y - a.r.y1 - margin, 0.f });
               const float k = 1.f - SmoothStep(0.f, feather, std::sqrt(dx * dx + dy * dy));
               weight += ((a.right ? 1.f : 0.f) - weight) * k;
            }
            // Where each part has the art
            const int emptyStart = layout.emptyStart[row], emptyEnd = layout.emptyEnd[rowRight];
            float hasLeft = x < -0.5f || x > leftW - 0.5f ? 0.f : 1.f;
            if (emptyStart < leftEndX)
               hasLeft = std::min(hasLeft, std::clamp((static_cast<float>(emptyStart) - inset - leftX - x) / edge, 0.f, 1.f));
            float hasRight = x < layout.shiftX - 0.5f || x > rightEnd - 0.5f || ry < static_cast<float>(layout.top) - 0.5f || ry > static_cast<float>(layout.bottom) - 0.5f ? 0.f : 1.f;
            if (emptyEnd > layout.rightX)
               hasRight = std::min(hasRight, std::clamp((srcRight - static_cast<float>(emptyEnd) - inset) / edge, 0.f, 1.f));
            weightLeft = (1.f - weight + 0.001f) * hasLeft;
            weightRight = (weight + 0.001f) * hasRight;
            cover[index] = std::max(hasLeft, hasRight);
            hasHole |= cover[index] < 0.99f;
         }
         float rgb[3] = { 0.f, 0.f, 0.f };
         const float sum = weightLeft + weightRight;
         if (sum > 0.f)
         {
            float a[3] = { 0.f, 0.f, 0.f }, b[3] = { 0.f, 0.f, 0.f };
            if (weightLeft > 0.f)
               SampleRGB(img, leftX + x, y, layout.leftX, leftEndX, a);
            if (weightRight > 0.f)
               SampleRGB(img, srcRight, ry, layout.rightX, rightEndX, b);
            for (int i = 0; i < 3; i++)
               rgb[i] = (a[i] * weightLeft + b[i] * weightRight) / sum;
         }
         for (int i = 0; i < 3; i++)
            out[index * 3 + i] = static_cast<uint8_t>(std::clamp(rgb[i] + 0.5f, 0.f, 255.f));
      }
   }

   // The part of the art which is missing on both sides can not be recovered: fill it with the colors around it, fading to a darker tone
   if (hasHole)
   {
      constexpr int k = 8;
      const int gw = (outW + k - 1) / k, gh = (outH + k - 1) / k;
      std::vector<float> color(static_cast<size_t>(gw) * gh * 3, 0.f), known(static_cast<size_t>(gw) * gh, 0.f);
      for (int y = 0; y < outH; y++)
         for (int x = 0; x < outW; x++)
         {
            const size_t i = static_cast<size_t>(y) * outW + x, g = static_cast<size_t>(y / k) * gw + x / k;
            if (cover[i] < 0.99f)
               continue;
            known[g] += 1.f;
            for (int c = 0; c < 3; c++)
               color[g * 3 + c] += out[i * 3 + c];
         }
      float mean[3] = { 0.f, 0.f, 0.f };
      float nMean = 0.f;
      for (size_t g = 0; g < known.size(); g++)
         if (known[g] > 0.f)
         {
            for (int c = 0; c < 3; c++)
            {
               color[g * 3 + c] /= known[g];
               mean[c] += color[g * 3 + c];
            }
            nMean += 1.f;
         }
      for (size_t g = 0; g < known.size(); g++)
         if (known[g] == 0.f)
            for (int c = 0; c < 3; c++)
               color[g * 3 + c] = 0.6f * mean[c] / std::max(nMean, 1.f);
      // Diffuse the colors of the borders in the hole
      for (int pass = 0; pass < 400; pass++)
         for (int y = 0; y < gh; y++)
            for (int x = 0; x < gw; x++)
            {
               const size_t g = static_cast<size_t>(y) * gw + x;
               if (known[g] > 0.f)
                  continue;
               const size_t l = x > 0 ? g - 1 : g, r = x < gw - 1 ? g + 1 : g, t = y > 0 ? g - gw : g, b = y < gh - 1 ? g + gw : g;
               for (int c = 0; c < 3; c++)
                  color[g * 3 + c] = 0.998f * 0.25f * (color[l * 3 + c] + color[r * 3 + c] + color[t * 3 + c] + color[b * 3 + c]);
            }
      for (int y = 0; y < outH; y++)
      {
         const float gy = std::clamp((static_cast<float>(y) + 0.5f) / k - 0.5f, 0.f, static_cast<float>(gh - 1));
         const int y0 = static_cast<int>(gy), y1 = std::min(y0 + 1, gh - 1);
         const float fy = gy - static_cast<float>(y0);
         for (int x = 0; x < outW; x++)
         {
            const size_t i = static_cast<size_t>(y) * outW + x;
            if (cover[i] >= 0.99f)
               continue;
            const float gx = std::clamp((static_cast<float>(x) + 0.5f) / k - 0.5f, 0.f, static_cast<float>(gw - 1));
            const int x0 = static_cast<int>(gx), x1 = std::min(x0 + 1, gw - 1);
            const float fx = gx - static_cast<float>(x0);
            for (int c = 0; c < 3; c++)
            {
               const auto at = [&](const int px, const int py) { return color[(static_cast<size_t>(py) * gw + px) * 3 + c]; };
               const float fill = (at(x0, y0) * (1.f - fx) + at(x1, y0) * fx) * (1.f - fy) + (at(x0, y1) * (1.f - fx) + at(x1, y1) * fx) * fy;
               out[i * 3 + c] = static_cast<uint8_t>(std::clamp(static_cast<float>(out[i * 3 + c]) * cover[i] + fill * (1.f - cover[i]) + 0.5f, 0.f, 255.f));
            }
         }
      }
   }

   // Look of a glass lit from behind: bring dark art up to the brightness of a lit one, with the light falling off slightly towards the borders
   size_t histogram[256] = {};
   for (size_t i = 0; i < static_cast<size_t>(outW) * outH; i++)
      histogram[std::max({ out[i * 3], out[i * 3 + 1], out[i * 3 + 2] })]++;
   size_t above = 0;
   int bright = 255;
   while (bright > 0 && above + histogram[bright] < static_cast<size_t>(outW) * outH / 20) // 95% of the picture is darker
      above += histogram[bright--];
   const float level = std::clamp(235.f / static_cast<float>(std::max(bright, 1)), 1.f, 1.6f);
   for (int y = 0; y < outH; y++)
   {
      const float dy = 2.f * (static_cast<float>(y) + 0.5f) / static_cast<float>(outH) - 1.f;
      for (int x = 0; x < outW; x++)
      {
         const float dx = 2.f * (static_cast<float>(x) + 0.5f) / static_cast<float>(outW) - 1.f;
         const float light = level * (1.f - 0.10f * (dx * dx * dx * dx + dy * dy * dy * dy));
         uint8_t* const p = out + (static_cast<size_t>(y) * outW + x) * 3;
         for (int i = 0; i < 3; i++)
            p[i] = static_cast<uint8_t>(std::min(static_cast<float>(p[i]) * light + 0.5f, 255.f));
      }
   }
}

}
