// license:GPLv3+

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <utility>

// The headset moves each image to match the head orientation measured when it is displayed. When the head turned further than what was
// predicted when the image was rendered (or when an image is displayed again since the next one is late), there is nothing to show along
// the side of the view, which appears as a flickering black bar, mostly visible on the outer side of one eye (these bars are added by the
// headset, so they do not appear on screenshots). To avoid this, the images are rendered slightly larger than the view, with a margin which
// follows the head rotation speed. This has no rendering cost, but slightly lowers the resolution while the head is turning.
class VRViewMargin
{
public:
   struct Quat { float x, y, z, w; };
   struct Angles { float left = 0.f, right = 0.f, up = 0.f, down = 0.f; }; // In radians

   // Rotation from a to b, as angles around the horizontal (positive looks up) and vertical (positive looks to the left) axes of the head
   static void Rotation(const Quat& a, const Quat& b, float& pitch, float& yaw)
   {
      const float w = a.w * b.w + a.x * b.x + a.y * b.y + a.z * b.z;
      const float x = a.w * b.x - a.x * b.w - a.y * b.z + a.z * b.y;
      const float y = a.w * b.y + a.x * b.z - a.y * b.w - a.z * b.x;
      const float s = w < 0.f ? -2.f : 2.f;
      pitch = s * x;
      yaw = s * y;
   }

   // Compute the margin of a frame from the orientation predicted for it, and the one predicted dt seconds earlier
   const Angles& Update(const Quat& earlier, const Quat& predicted, const float dt, const float elapsed)
   {
      float pitch = 0.f, yaw = 0.f;
      if (dt > 0.f)
         Rotation(earlier, predicted, pitch, yaw);
      const float pitchSpeed = dt > 0.f ? pitch / dt : 0.f;
      const float yawSpeed = dt > 0.f ? yaw / dt : 0.f;
      const float decay = std::exp(-std::clamp(elapsed, 0.f, 1.f) / 0.25f); // Grows immediately, then slowly fades out
      const auto follow = [decay](float& margin, const float speed)
      {
         const float target = std::min(MinMargin + (speed > 0.f ? speed * LeadTime : -speed * TrailTime), MaxMargin);
         margin = std::max(target, target + (margin - target) * decay);
      };
      follow(m_margin.left, yawSpeed);
      follow(m_margin.right, -yawSpeed);
      follow(m_margin.up, pitchSpeed);
      follow(m_margin.down, -pitchSpeed);
      return m_margin;
   }

   // Remember what was submitted, to later compare it with the orientation that the head really had
   struct Frame { int64_t time = 0; Quat orientation {}; Angles margin; };
   void Submitted(const int64_t time, const Quat& orientation)
   {
      m_frames[m_nFrames % m_frames.size()] = { time, orientation, m_margin };
      m_nFrames++;
   }

   // Find a frame which was replaced on the display before the given time, and the last time at which it was displayed
   bool PopDisplayed(const int64_t before, const int64_t period, Frame& frame, int64_t& lastDisplay)
   {
      m_checked = std::max(m_checked, m_nFrames > m_frames.size() ? m_nFrames - m_frames.size() : 0);
      if (m_checked + 1 >= m_nFrames)
         return false;
      frame = m_frames[m_checked % m_frames.size()];
      lastDisplay = std::max(frame.time, m_frames[(m_checked + 1) % m_frames.size()].time - period);
      if (lastDisplay > before)
         return false;
      m_checked++;
      return true;
   }

   struct Stats { int frames = 0, withoutMargin = 0, visible = 0; float maxError = 0.f, maxVisible = 0.f, maxMargin = 0.f; };
   void AddMeasure(const Frame& frame, const Quat& real)
   {
      float pitch, yaw;
      Rotation(frame.orientation, real, pitch, yaw);
      const float error = std::max(std::abs(pitch), std::abs(yaw));
      const float visible = std::max({ yaw - frame.margin.left, -yaw - frame.margin.right, pitch - frame.margin.up, -pitch - frame.margin.down });
      constexpr float threshold = 0.0087f; // Half a degree
      m_stats.frames++;
      m_stats.withoutMargin += error > threshold ? 1 : 0;
      m_stats.visible += visible > threshold ? 1 : 0;
      m_stats.maxError = std::max(m_stats.maxError, error);
      m_stats.maxVisible = std::max(m_stats.maxVisible, visible);
      m_stats.maxMargin = std::max({ m_stats.maxMargin, frame.margin.left, frame.margin.right, frame.margin.up, frame.margin.down });
   }
   Stats PopStats() { return std::exchange(m_stats, {}); }

private:
   static constexpr float MinMargin = 0.0175f; // 1 degree
   static constexpr float MaxMargin = 0.122f; // 7 degrees
   static constexpr float LeadTime = 0.045f; // Around 3 frames
   static constexpr float TrailTime = 0.02f;

   Angles m_margin { MinMargin, MinMargin, MinMargin, MinMargin };
   std::array<Frame, 32> m_frames;
   size_t m_nFrames = 0;
   size_t m_checked = 0;
   Stats m_stats;
};
