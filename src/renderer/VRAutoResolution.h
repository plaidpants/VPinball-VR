// license:GPLv3+

#pragma once

#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>

// Adjusts the render resolution while playing, to hold the refresh rate of the headset: quickly down when the GPU can not
// follow (multiball, busy light shows,...), slowly back up when there is time left. It can also select the refresh rate.
// All methods are called by the render thread, except the ones reading the selected scale.
class VRAutoResolution final
{
public:
   struct Frame
   {
      int64_t m_displayTimeNs = 0;
      int64_t m_periodNs = 0;
      float m_gpuMs = 0.f; // Time used by the GPU for the last frame, 0 if the headset does not give it
      bool m_playing = false;
   };

   enum class Change
   {
      None,
      Scale,
      Rate, // The caller must request GetRate() from the headset (scale may have changed too)
   };

   static constexpr std::array<float, 5> Scales { 0.6f, 0.7f, 0.8f, 0.9f, 1.f }; // Each one needs its own set of render targets, so keep them few
   static constexpr std::array<float, 3> Rates { 72.f, 90.f, 120.f };

   void Start(const float scale, const bool selectRate, const float rate)
   {
      *this = VRAutoResolution();
      SetSelectRate(selectRate, rate);
      int step = 0;
      while (step + 1 < static_cast<int>(Scales.size()) && Scales[step + 1] <= scale + 0.01f)
         step++;
      SetStep(step);
      m_hold = StartHold;
   }

   VRAutoResolution() = default;
   VRAutoResolution& operator=(const VRAutoResolution& o)
   {
      m_state = o.m_state;
      m_scale = o.m_scale.load();
      m_hold = o.m_hold;
      m_window = o.m_window;
      return *this;
   }

   void SetSelectRate(const bool selectRate, const float rate)
   {
      m_state.m_selectRate = selectRate;
      m_state.m_rate = 0;
      while (m_state.m_rate + 1 < static_cast<int>(Rates.size()) && Rates[m_state.m_rate + 1] <= rate + 1.f)
         m_state.m_rate++;
      m_state.m_rateFailures = {};
   }

   float GetScale() const { return m_scale; } // Any thread
   float GetRate() const { return Rates[m_state.m_rate]; }

   // The headset refused the refresh rate
   void RateRefused()
   {
      m_state.m_rateFailures[m_state.m_rate] = MaxRateFailures;
      m_state.m_rate = max(0, m_state.m_rate - 1);
      SetStep(m_state.m_stepBeforeRate); // The resolution was selected for the refused rate
   }

   // Statistics of the last window, for logging
   float GetLate() const { return m_state.m_late; }
   float GetGpuMs() const { return m_state.m_gpuMs; }

   Change AddFrame(const Frame& frame)
   {
      const int64_t delta = frame.m_displayTimeNs - m_state.m_lastDisplayTime;
      m_state.m_lastDisplayTime = frame.m_displayTimeNs;
      if (!frame.m_playing || frame.m_periodNs <= 0)
      {
         Hold(ChangeHold);
         return Change::None;
      }
      const float seconds = static_cast<float>(static_cast<double>(delta) * 1e-9);
      if (delta <= 0 || seconds > 0.25f) // First frame or stall (loading, headset removed,...), which do not depend on resolution
      {
         m_window = {};
         return Change::None;
      }
      if (m_hold > 0.f) // Let the pipeline settle after a change
      {
         m_hold -= seconds;
         return Change::None;
      }
      m_window.m_frames++;
      m_window.m_periods += max(1, static_cast<int>(std::lround(static_cast<double>(delta) / static_cast<double>(frame.m_periodNs))));
      m_window.m_seconds += seconds;
      if (frame.m_gpuMs > 0.f)
      {
         m_window.m_gpuSum += frame.m_gpuMs;
         m_window.m_gpuCount++;
      }
      if (m_window.m_seconds < WindowLength)
         return Change::None;
      const Window window = m_window;
      m_window = {};
      return Evaluate(window, static_cast<float>(static_cast<double>(frame.m_periodNs) * 1e-6));
   }

   // Time expected at another scale: about half of the time at full resolution depends on the number of pixels
   static float Predict(const float ms, const float scale, const float newScale)
   {
      constexpr float pixels = 0.45f;
      return ms * (1.f - pixels + pixels * newScale * newScale) / (1.f - pixels + pixels * scale * scale);
   }

private:
   static constexpr float StartHold = 3.f; // Shaders and textures are still being loaded just after starting
   static constexpr float ChangeHold = 0.75f;
   static constexpr float RateHold = 2.f;
   static constexpr float WindowLength = 0.5f;
   static constexpr float LateFrames = 0.04f; // Share of late frames which is visible
   static constexpr float DownTarget = 0.9f, UpTarget = 0.85f; // Share of the frame time to use after a change
   static constexpr float MinUpDelay = 4.f;
   static constexpr int MaxStepFailures = 2;
   static constexpr float RateUpDelay = 10.f;
   static constexpr int MinFastRateStep = 2; // Do not go under this step (80%) to reach a faster rate
   static constexpr int MaxRateFailures = 2;

   struct Window
   {
      int m_frames = 0;
      int m_periods = 0;
      float m_seconds = 0.f;
      float m_gpuSum = 0.f;
      int m_gpuCount = 0;
   };

   struct State
   {
      int64_t m_lastDisplayTime = 0;
      int m_step = 0;
      int m_lateWindows = 0;
      float m_goodTime = 0.f;
      float m_sinceUp = 1e6f; // Seconds since the resolution was raised
      std::array<int, Scales.size()> m_stepFailures {}; // Wait longer before trying again a resolution which was too high
      float m_late = 0.f;
      float m_gpuMs = 0.f;

      // Without GPU time: check that lowering the resolution helps
      bool m_checkDown = false;
      float m_lateBefore = 0.f;
      int m_stepBefore = 0;
      float m_lock = 0.f; // Time during which resolution is not lowered, as it is not what limits the speed

      bool m_selectRate = false;
      int m_rate = 0;
      int m_stepBeforeRate = 0;
      std::array<int, Rates.size()> m_rateFailures {};
   };

   void Hold(const float seconds)
   {
      m_hold = max(m_hold, seconds);
      m_window = {};
      m_state.m_lateWindows = 0;
      m_state.m_goodTime = 0.f;
   }

   void SetStep(const int step)
   {
      m_state.m_step = step;
      m_scale = Scales[step];
   }

   Change ChangeStep(const int step)
   {
      SetStep(step);
      Hold(ChangeHold);
      return Change::Scale;
   }

   Change ChangeRate(const int rate, const int step)
   {
      m_state.m_stepBeforeRate = m_state.m_step;
      if (rate < m_state.m_rate)
         m_state.m_rateFailures[m_state.m_rate]++;
      m_state.m_rate = rate;
      SetStep(step);
      Hold(RateHold);
      return Change::Rate;
   }

   Change Evaluate(const Window& window, const float budget)
   {
      State& s = m_state;
      s.m_late = 1.f - static_cast<float>(window.m_frames) / static_cast<float>(window.m_periods);
      const bool hasGpu = window.m_gpuCount > 0;
      s.m_gpuMs = hasGpu ? window.m_gpuSum / static_cast<float>(window.m_gpuCount) : 0.f;
      s.m_sinceUp += window.m_seconds;
      s.m_lock = max(0.f, s.m_lock - window.m_seconds);

      const bool isLate = s.m_late > LateFrames;
      if (!isLate && !(hasGpu && s.m_gpuMs > budget))
      {
         s.m_checkDown = false;
         s.m_lateWindows = 0;
         s.m_goodTime += window.m_seconds;
         if (s.m_sinceUp > 15.f && s.m_sinceUp < 1e5f) // The last raise was fine
            s.m_stepFailures[s.m_step] = 0;
         return Raise(budget, hasGpu);
      }

      s.m_goodTime = 0.f;
      s.m_lateWindows++;
      if (hasGpu && s.m_gpuMs < 0.85f * budget)
      { // Not limited by the GPU: only a lower refresh rate may help
         if (s.m_selectRate && s.m_rate > 0 && s.m_lateWindows >= 4)
            return ChangeRate(s.m_rate - 1, s.m_step);
         return Change::None;
      }
      // React at once to a real overload, but not to a few late frames, which are often a single hitch
      const bool isOverloaded = hasGpu && isLate && (s.m_late > 0.1f || s.m_gpuMs > 0.97f * budget);
      if (s.m_lateWindows < (isOverloaded ? 1 : 2))
         return Change::None;
      if (!hasGpu)
      {
         if (s.m_lock > 0.f)
            return Change::None;
         if (s.m_checkDown && s.m_late > s.m_lateBefore - 0.02f)
         { // Lowering did not help, so give the quality back
            s.m_checkDown = false;
            s.m_lock = 30.f;
            if (s.m_selectRate && s.m_rate > 0)
               return ChangeRate(s.m_rate - 1, s.m_stepBefore);
            return ChangeStep(s.m_stepBefore);
         }
      }
      return Lower(hasGpu ? s.m_gpuMs : budget / (1.f - s.m_late), budget, hasGpu);
   }

   Change Lower(const float ms, const float budget, const bool hasGpu)
   {
      State& s = m_state;
      int step = s.m_step - 1;
      while (step > 0 && Predict(ms, Scales[s.m_step], Scales[step]) > DownTarget * budget)
         step--;
      if (s.m_selectRate && s.m_rate > 0 && step < MinFastRateStep)
         return ChangeRate(s.m_rate - 1, s.m_step);
      if (s.m_step == 0)
         return Change::None;
      if (s.m_sinceUp < 10.f) // Raising was a mistake
         s.m_stepFailures[s.m_step] = min(s.m_stepFailures[s.m_step] + 1, MaxStepFailures);
      s.m_sinceUp = 1e6f;
      if (!hasGpu)
      {
         s.m_checkDown = true;
         s.m_lateBefore = s.m_late;
         s.m_stepBefore = s.m_step;
      }
      return ChangeStep(step);
   }

   Change Raise(const float budget, const bool hasGpu)
   {
      State& s = m_state;
      const int last = static_cast<int>(Scales.size()) - 1;

      // A faster rate is preferred over the last bits of resolution
      if (s.m_selectRate && hasGpu && s.m_goodTime >= RateUpDelay && s.m_rate + 1 < static_cast<int>(Rates.size()) && s.m_rateFailures[s.m_rate + 1] < MaxRateFailures)
      {
         const float nextBudget = 1000.f / Rates[s.m_rate + 1];
         for (int step = last; step >= MinFastRateStep; step--)
            if (Predict(s.m_gpuMs, Scales[s.m_step], Scales[step]) <= UpTarget * nextBudget)
               return ChangeRate(s.m_rate + 1, step);
      }

      if (s.m_step == last || s.m_goodTime < MinUpDelay * static_cast<float>(1 << (2 * s.m_stepFailures[s.m_step + 1]))) // 4, 16 or 64 seconds
         return Change::None;
      if (hasGpu && Predict(s.m_gpuMs, Scales[s.m_step], Scales[s.m_step + 1]) > UpTarget * budget)
         return Change::None;
      s.m_sinceUp = 0.f;
      return ChangeStep(s.m_step + 1);
   }

   State m_state;
   Window m_window;
   float m_hold = 0.f;
   std::atomic<float> m_scale { 1.f };
};
