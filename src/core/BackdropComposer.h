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
   int leftW = 0; // Left part is 0..leftW, (or the full image if there is a single part)
   int rightX = 0, rightW = 0; // Right part is rightX..rightX + rightW, without right part if rightW is 0
   int top = 0, bottom = 0; // Rows with content
   bool overlap = false; // The right part shows the same art as the left one, otherwise it is simply set next to it
   bool duplicate = false; // 2 copies side by side, without empty band
   float shiftX = 0.f, shiftY = 0.f, scaleX = 1.f; // Position of the right part: content.x = (x - rightX) * scaleX + shiftX, content.y = y + shiftY
   float score = 0.f; // Correlation of the overlap (1 = same picture)
   float contentW = 0.f, contentH = 0.f; // Size of the rebuilt picture, in backdrop pixels
   // Placement of the rebuilt picture on the panel, as a scale and an offset, for a panel of unit size
   float panelX = 0.f, panelY = 0.f, panelW = 1.f, panelH = 1.f;

   bool IsInBand(const float x) const { return rightW > 0 && x >= static_cast<float>(leftW) && x < static_cast<float>(rightX); }
   bool IsRight(const float x) const { return rightW > 0 && x >= static_cast<float>(rightX); }
   // Map a rectangle of the backdrop to the panel (unit size)
   Rect ToPanel(Rect r) const
   {
      if (IsRight(r.x0))
      {
         const float rx = static_cast<float>(rightX);
         r = { (r.x0 - rx) * scaleX + shiftX, r.y0 + shiftY, (r.x1 - rx) * scaleX + shiftX, r.y1 + shiftY };
      }
      const float t = static_cast<float>(top);
      return { panelX + r.x0 / contentW * panelW, panelY + (r.y0 - t) / contentH * panelH, panelX + r.x1 / contentW * panelW, panelY + (r.y1 - t) / contentH * panelH };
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

// Normalized correlation between the left part (at shift) and the right part, over their common area. Unlike a difference, not fooled by
// a dark or uniform art, nor by parts of different brightness.
inline float Correlation(const Gray& g, const int leftW, const int rightX, const int rightW, const int top, const int bottom, const float shift, const int dy, const float scale, const int step)
{
   const int x0 = std::max(0, static_cast<int>(std::ceil(shift)));
   const int x1 = std::min(leftW, static_cast<int>(shift + static_cast<float>(rightW - 1) * scale));
   const int y0 = std::max(top, top + dy), y1 = std::min(bottom, bottom + dy);
   double sa = 0., sb = 0., saa = 0., sbb = 0., sab = 0.;
   int n = 0;
   for (int y = y0; y < y1; y += step)
      for (int x = x0; x < x1; x += step)
      {
         const float a = g.At(x, y);
         const float b = g.Sample(static_cast<float>(rightX) + (static_cast<float>(x) - shift) / scale, y - dy);
         sa += a;
         sb += b;
         saa += a * a;
         sbb += b * b;
         sab += a * b;
         n++;
      }
   if (n < 32)
      return -1.f;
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

// panelAspect is width / height of the panel the picture will be shown on
inline Layout Analyze(const Image& img, const float panelAspect)
{
   Layout layout;
   const int w = img.width, h = img.height;
   layout.width = w;
   layout.height = h;
   layout.leftW = w;
   layout.bottom = h;

   // Longest run of empty columns, which must be inside the image (content on both sides) and at least 10% of its width
   constexpr int step = 2;
   std::vector<bool> empty((w + step - 1) / step);
   for (int i = 0; i < static_cast<int>(empty.size()); i++)
      empty[i] = IsEmptyLine(img, true, i * step);
   int bestStart = 0, bestLength = 0;
   for (int i = 0; i < static_cast<int>(empty.size()); i++)
   {
      if (!empty[i])
         continue;
      const int start = i;
      while (i < static_cast<int>(empty.size()) && empty[i])
         i++;
      if (start > 0 && i < static_cast<int>(empty.size()) && (i - start) * step > bestLength)
      {
         bestStart = start * step;
         bestLength = (i - start) * step;
      }
   }
   int top = 0, bottom = h;
   while (top < h && IsEmptyLine(img, false, top))
      top += step;
   while (bottom > top + step && IsEmptyLine(img, false, bottom - step))
      bottom -= step;
   if (top >= bottom)
   {
      top = 0;
      bottom = h;
   }
   layout.top = top;
   layout.bottom = bottom;
   layout.contentW = static_cast<float>(w);
   layout.contentH = static_cast<float>(bottom - top);

   const bool hasBand = bestLength >= w / 10;
   const int n = std::max(1, w / 320); // Search is done on a reduced image, then refined
   const Detail::Gray coarse = Detail::Reduce(img, n);
   const int cTop = (top + n - 1) / n, cBottom = std::min(bottom / n, coarse.h);
   if (hasBand)
   {
      layout.leftW = bestStart;
      layout.rightX = bestStart + bestLength;
      layout.rightW = w - layout.rightX;
   }
   const auto search = [&](const int leftW, const int rightX, const int rightW, const int minShift, const int maxShift, const bool withScale)
   {
      const int cLeft = leftW / n, cRightX = (rightX + n - 1) / n, cRight = std::min(rightW / n, coarse.w - (rightX + n - 1) / n);
      float best = -1.f, bestShift = 0.f, bestScale = 1.f;
      int bestDy = 0;
      const int maxDy = std::max(2, coarse.h / 40);
      for (float scale = withScale ? 0.90f : 1.f; scale < (withScale ? 1.11f : 1.01f); scale += 0.025f)
         for (int dy = -maxDy; dy <= maxDy; dy++)
            for (int shift = minShift / n; shift <= maxShift / n; shift++)
            {
               const int overlap = std::min(cLeft - shift, static_cast<int>(static_cast<float>(cRight) * scale));
               if (overlap < std::min(cLeft, cRight) / 12)
                  continue;
               // Require a better match for a small overlap, and favor the simplest placement
               const float score = Detail::Correlation(coarse, cLeft, cRightX, cRight, cTop, cBottom, static_cast<float>(shift), dy, scale, 2)
                  - 0.25f * std::max(0.f, 0.3f - static_cast<float>(overlap) / static_cast<float>(std::min(cLeft, cRight))) - 0.005f * static_cast<float>(std::abs(dy))
                  - 0.2f * std::abs(scale - 1.f);
               if (score > best)
               {
                  best = score;
                  bestShift = static_cast<float>(shift);
                  bestDy = dy;
                  bestScale = scale;
               }
            }
      layout.score = best;
      if (best < 0.45f)
         return false;
      // Refine on a finer image
      const int m = std::max(1, n / 4);
      const Detail::Gray fine = m == n ? coarse : Detail::Reduce(img, m);
      const int fLeft = leftW / m, fRightX = (rightX + m - 1) / m, fRight = std::min(rightW / m, fine.w - fRightX);
      const float ratio = static_cast<float>(n) / static_cast<float>(m);
      const float centerShift = bestShift * ratio, centerScale = bestScale;
      const int centerDy = static_cast<int>(static_cast<float>(bestDy) * ratio), range = static_cast<int>(ratio) + 1;
      float fineBest = -1.f;
      for (int is = withScale ? -2 : 0; is <= (withScale ? 2 : 0); is++)
         for (int dy = centerDy - range; dy <= centerDy + range; dy++)
            for (int ds = -2 * range; ds <= 2 * range; ds++)
            {
               const float scale = centerScale + 0.006f * static_cast<float>(is), shift = centerShift + static_cast<float>(ds);
               const float score = Detail::Correlation(fine, fLeft, fRightX, fRight, (top + m - 1) / m, std::min(bottom / m, fine.h), shift, dy, scale, 5);
               if (score > fineBest)
               {
                  fineBest = score;
                  bestShift = shift;
                  bestDy = dy;
                  bestScale = scale;
               }
            }
      layout.shiftX = bestShift * static_cast<float>(m);
      layout.shiftY = static_cast<float>(bestDy * m);
      layout.scaleX = bestScale;
      return true;
   };

   if (hasBand)
   {
      layout.overlap = search(layout.leftW, layout.rightX, layout.rightW, 0, layout.leftW - std::min(layout.leftW, layout.rightW) / 12, true);
      if (!layout.overlap)
      {
         layout.shiftX = static_cast<float>(layout.leftW); // Unrelated parts: simply put side by side
         layout.shiftY = 0.f;
         layout.scaleX = 1.f;
      }
      layout.contentW = std::max(static_cast<float>(layout.leftW), layout.shiftX + static_cast<float>(layout.rightW) * layout.scaleX);
   }
   else
   {
      // Without empty band, look for 2 copies side by side: the second one starts somewhere around the middle
      const int cw = coarse.w;
      float best = -1.f;
      int bestOffset = 0;
      for (int offset = cw * 3 / 10; offset < cw * 7 / 10; offset++)
         if (const float score = Detail::Correlation(coarse, std::min(offset, cw - offset), offset, cw - offset, cTop, cBottom, 0.f, 0, 1.f, 2); score > best)
         {
            best = score;
            bestOffset = offset;
         }
      layout.score = best;
      if (best >= 0.55f)
      {
         const Detail::Gray fine = Detail::Reduce(img, 1);
         best = -1.f;
         int offset = bestOffset * n;
         for (int o = (bestOffset - 1) * n; o <= (bestOffset + 1) * n; o++)
            if (const float score = Detail::Correlation(fine, std::min(o, w - o), o, w - o, top, bottom, 0.f, 0, 1.f, 7); score > best)
            {
               best = score;
               offset = o;
            }
         layout.duplicate = layout.overlap = true;
         layout.leftW = layout.rightX = offset;
         layout.rightW = w - offset;
         layout.contentW = static_cast<float>(std::max(layout.leftW, layout.rightW));
      }
   }

   // Desktop art is often stretched to the screen, so allow some stretching to fill the panel, but not to the point of a visibly distorted picture
   constexpr float maxStretch = 1.35f;
   const float aspect = layout.contentW / layout.contentH;
   if (aspect * maxStretch < panelAspect)
      layout.panelW = aspect * maxStretch / panelAspect;
   else if (aspect > panelAspect * maxStretch)
      layout.panelH = panelAspect * maxStretch / aspect;
   layout.panelX = 0.5f * (1.f - layout.panelW);
   layout.panelY = 0.5f * (1.f - layout.panelH);
   return layout;
}

// Render the rebuilt picture to an RGB image. The score windows are only drawn on the part of their side, so take the picture around each of them
// (given in backdrop pixels) from the part it belongs to.
inline void Compose(const Image& img, const Layout& layout, const std::vector<Rect>& windows, uint8_t* const out, const int outW, const int outH)
{
   using namespace Detail;
   const float leftW = static_cast<float>(layout.leftW), rightX = static_cast<float>(layout.rightX), rightW = static_cast<float>(layout.rightW);
   const float rightEnd = layout.shiftX + rightW * layout.scaleX;

   // Vertical seam, in the middle of the common area where both parts are the most similar
   float seam = leftW, seamWidth = 1.f;
   if (layout.duplicate)
      seam = leftW + 1000.f; // The first copy is complete
   else if (layout.rightW > 0 && layout.overlap)
   {
      const float common = std::min(leftW, rightEnd) - layout.shiftX;
      seamWidth = std::clamp(0.15f * common, 1.f, 0.03f * static_cast<float>(layout.width));
      float best = 1e30f;
      for (int i = 0; i <= 24; i++)
      {
         const float x = layout.shiftX + common * (0.12f + 0.76f * static_cast<float>(i) / 24.f);
         float diff = 0.f;
         int n = 0;
         for (float y = static_cast<float>(layout.top); y < static_cast<float>(layout.bottom); y += 6.f)
            for (int k = -2; k <= 2; k++, n++)
            {
               float a[3], b[3];
               const float sx = x + 0.25f * static_cast<float>(k) * seamWidth;
               SampleRGB(img, sx, y, 0, layout.leftW, a);
               SampleRGB(img, rightX + (sx - layout.shiftX) / layout.scaleX, y - layout.shiftY, layout.rightX, layout.width, b);
               diff += std::abs(a[0] - b[0]) + std::abs(a[1] - b[1]) + std::abs(a[2] - b[2]);
            }
         diff = diff / static_cast<float>(n) + 6.f * std::abs(static_cast<float>(i) / 12.f - 1.f); // Favor the middle
         if (diff < best)
         {
            best = diff;
            seam = x;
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
      {
         if (layout.IsInBand(r.x0))
            continue;
         const bool right = layout.IsRight(r.x0);
         Rect c = r;
         if (right)
            c = { (r.x0 - rightX) * layout.scaleX + layout.shiftX, r.y0 + layout.shiftY, (r.x1 - rightX) * layout.scaleX + layout.shiftX, r.y1 + layout.shiftY };
         areas.push_back({ c, right });
      }

   const float feather = 0.012f * static_cast<float>(layout.width), margin = 0.008f * static_cast<float>(layout.width);
   for (int oy = 0; oy < outH; oy++)
   {
      const float py = (static_cast<float>(oy) + 0.5f) / static_cast<float>(outH);
      const float cv = (py - layout.panelY) / layout.panelH;
      for (int ox = 0; ox < outW; ox++)
      {
         const float px = (static_cast<float>(ox) + 0.5f) / static_cast<float>(outW);
         const float cu = (px - layout.panelX) / layout.panelW;
         // Outside of the picture: continue it mirrored and darkened, like the painted border of a glass
         float mu = cu, mv = cv, gain = 1.f;
         if (cu < 0.f || cu > 1.f || cv < 0.f || cv > 1.f)
         {
            mu = cu < 0.f ? -cu : cu > 1.f ? 2.f - cu : cu;
            mv = cv < 0.f ? -cv : cv > 1.f ? 2.f - cv : cv;
            gain = 0.25f;
         }
         const float x = mu * layout.contentW - 0.5f, y = mv * layout.contentH + static_cast<float>(layout.top) - 0.5f;

         float weight = 0.f; // Of the right part
         if (layout.rightW > 0)
         {
            weight = SmoothStep(seam - seamWidth, seam + seamWidth, x);
            for (const Window& a : areas)
            {
               const float dx = std::max({ a.r.x0 - margin - x, x - a.r.x1 - margin, 0.f }), dy = std::max({ a.r.y0 - margin - y, y - a.r.y1 - margin, 0.f });
               const float k = 1.f - SmoothStep(0.f, feather, std::sqrt(dx * dx + dy * dy));
               weight += ((a.right ? 1.f : 0.f) - weight) * k;
            }
            const float ry = y - layout.shiftY;
            if (x < layout.shiftX || x >= rightEnd || ry < 0.f || ry >= static_cast<float>(layout.height))
               weight = 0.f;
            if (x >= leftW)
               weight = 1.f;
         }
         float rgb[3] = { 0.f, 0.f, 0.f };
         if (weight < 1.f)
            SampleRGB(img, x, y, 0, layout.leftW, rgb);
         if (weight > 0.f)
         {
            float r[3];
            SampleRGB(img, rightX + (x - layout.shiftX) / layout.scaleX, y - layout.shiftY, layout.rightX, layout.width, r);
            for (int i = 0; i < 3; i++)
               rgb[i] += (r[i] - rgb[i]) * weight;
         }
         uint8_t* const p = out + (static_cast<size_t>(oy) * outW + ox) * 3;
         for (int i = 0; i < 3; i++)
            p[i] = static_cast<uint8_t>(std::clamp(rgb[i] * gain + 0.5f, 0.f, 255.f));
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
