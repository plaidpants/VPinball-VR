// license:GPLv3+

#pragma once

#include <mutex>

// Select the render resolution of each table from the speed measured while playing it: standalone headsets are mostly GPU
// limited, by an amount which depends a lot on the table. The result is applied the next time the table is played.
class VRAutoResolution final
{
public:
   struct State
   {
      float m_scale = 1.f; // Resolution scale, relative to the one recommended by the headset
      float m_previousRate = 0.f; // Speed before the last change, 0 if there was none, -1 if lowering the resolution does not help
      bool operator==(const State&) const = default;
   };

   // Called by the render thread for each frame submitted to the headset
   void AddFrame(const int64_t displayTimeNs, const int64_t periodNs, const bool isPlaying)
   {
      const std::lock_guard lock(m_mutex);
      const int64_t delta = displayTimeNs - m_lastDisplayTime;
      m_lastDisplayTime = displayTimeNs;
      if (!isPlaying || periodNs <= 0)
      {
         m_warmup = 0.f;
         return;
      }
      const float periods = static_cast<float>(static_cast<double>(delta) / static_cast<double>(periodNs));
      const float seconds = static_cast<float>(static_cast<double>(delta) / 1e9);
      if (delta <= 0 || seconds > 0.25f) // First frame or stall (loading, headset removed,...) which do not depend on resolution
         return;
      if (m_warmup < WarmupLength) // Shaders and textures are still being loaded just after starting
      {
         m_warmup += seconds;
         return;
      }
      m_frames += 1.f;
      m_periods += periods;
      m_seconds += seconds;
      if (m_seconds >= SampleLength)
      {
         m_rates.push_back(min(m_frames / m_periods, 1.f));
         m_frames = m_periods = m_seconds = 0.f;
      }
   }

   // Discard what was measured so far
   void Reset()
   {
      const std::lock_guard lock(m_mutex);
      m_warmup = m_frames = m_periods = m_seconds = 0.f;
      m_rates.clear();
   }

   // Ratio of the display refresh rate which was reached, or 0 if the table was not played long enough
   float GetRate() const
   {
      const std::lock_guard lock(m_mutex);
      if (m_rates.size() < MinSamples)
         return 0.f;
      vector<float> rates = m_rates;
      std::ranges::sort(rates);
      return rates[rates.size() / 4]; // Favor slow samples: looking away from the table is much faster than playing
   }

   static State Next(const State& current, const float rate)
   {
      if (rate <= 0.f || rate >= SmoothRate || current.m_previousRate < 0.f)
         return current;
      if (current.m_scale < 1.f && current.m_previousRate > 0.f && rate - current.m_previousRate < 0.02f)
         return State { 1.f, -1.f }; // Not limited by the GPU: get full quality back and give up
      if (current.m_scale <= MinScale)
         return current;
      // About half of the time needed to render a frame depends on its number of pixels
      constexpr float pixelShare = 0.45f;
      const float excess = 1.f - SmoothRate * rate;
      const float scale = current.m_scale * sqrtf(max(1.f - excess / pixelShare, 0.5f));
      const float rounded = 0.05f * roundf(scale / 0.05f);
      return State { max(min(rounded, current.m_scale - 0.05f), MinScale), rate };
   }

   static constexpr float MinScale = 0.6f;
   static constexpr float SmoothRate = 0.975f;

private:
   static constexpr float WarmupLength = 5.f;
   static constexpr float SampleLength = 5.f;
   static constexpr size_t MinSamples = 5;

   mutable std::mutex m_mutex;
   int64_t m_lastDisplayTime = 0;
   float m_warmup = 0.f;
   float m_frames = 0.f;
   float m_periods = 0.f;
   float m_seconds = 0.f;
   vector<float> m_rates;
};
