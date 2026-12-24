// license:GPLv3+

#pragma once

#include <algorithm>
#include <cmath>
#include <cstring>
#include <mutex>

namespace VPX
{

// Brings an audio source to a given loudness, whatever its original level, with a peak limiter to avoid saturation.
//
// The level of the tables is very different from one to another, for their ROM audio, music and mechanical sounds. The gain is not computed from the
// current level, which would remove the dynamic (raising the quiet parts, the ball rolling alone,...), but from the overall loudness of what was
// played so far, ignoring silence and quiet parts like broadcast loudness meters do (EBU R128). So it settles after a few seconds, then hardly moves.
class LoudnessLeveler final
{
public:
   struct Config
   {
      float targetDb; // Loudness to reach (dBFS, RMS)
      float minGainDb, maxGainDb;
   };

   explicit LoudnessLeveler(const Config& config)
      : m_config(config)
   {
   }

   void SetEnabled(const bool enable)
   {
      std::lock_guard lock(m_mutex);
      if (enable != m_enabled)
         m_limiterGain = 1.f;
      m_enabled = enable;
   }

   // Volume selected by the user and already applied to the processed samples: it must not be compensated
   void SetSourceVolume(const float volume)
   {
      std::lock_guard lock(m_mutex);
      m_sourceVolume = volume;
   }

   float GetGainDb() const { return m_gainDb; }
   float GetLoudnessDb() const { return m_loudnessDb; }
   float GetActiveTime() const { return m_activeTime; } // Seconds of (non silent) audio evaluated so far

   // Apply to interleaved samples
   void Process(float* const samples, const int nFrames, const int nChannels, const int sampleRate)
   {
      if (nFrames <= 0 || nChannels <= 0 || sampleRate <= 0)
         return;
      std::lock_guard lock(m_mutex);
      if (!m_enabled)
         return;
      const int blockSize = std::max(1, sampleRate / 10); // 100ms
      const float highPass = 1.f - std::exp(-2.f * 3.14159265f * 150.f / static_cast<float>(sampleRate)); // Low frequencies are hardly heard, especially on headsets
      const float release = 1.f - std::exp(-1.f / (0.15f * static_cast<float>(sampleRate)));
      const float gainSmoothing = 1.f - std::exp(-1.f / (0.05f * static_cast<float>(sampleRate)));
      const float targetGain = std::pow(10.f, m_gainDb / 20.f);
      constexpr float ceiling = 0.95f;
      for (int i = 0; i < nFrames; i++)
      {
         float* const frame = samples + static_cast<size_t>(i) * nChannels;
         float peak = 0.f, energy = 0.f;
         for (int c = 0; c < nChannels; c++)
         {
            peak = std::max(peak, std::fabs(frame[c]));
            float& low = m_low[c & 7];
            low += (frame[c] - low) * highPass;
            energy += (frame[c] - low) * (frame[c] - low);
         }
         m_blockEnergy += energy / static_cast<float>(std::min(nChannels, 2)); // Power of the loudest pair, the other channels being usually silent
         if (++m_blockFrames >= blockSize)
            EndBlock(static_cast<float>(blockSize) / static_cast<float>(sampleRate));

         m_smoothGain += (targetGain - m_smoothGain) * gainSmoothing;
         m_limiterGain += (1.f - m_limiterGain) * release;
         if (peak * m_smoothGain * m_limiterGain > ceiling)
            m_limiterGain = ceiling / (peak * m_smoothGain);
         const float gain = m_smoothGain * m_limiterGain;
         for (int c = 0; c < nChannels; c++)
            frame[c] *= gain;
      }
   }

private:
   static constexpr int minDb = -60, nBins = 66; // Bins of 1dB

   void EndBlock(const float duration)
   {
      const float power = static_cast<float>(m_blockEnergy) / static_cast<float>(m_blockFrames) / std::max(m_sourceVolume * m_sourceVolume, 1e-6f);
      m_blockEnergy = 0.;
      m_blockFrames = 0;
      const float db = 10.f * std::log10(power + 1e-12f);
      if (m_sourceVolume < 0.01f || db < -52.f) // Silence
         return;
      m_activeTime += duration;

      // Distribution of the levels, slowly forgetting the past (about 2 minutes)
      for (float& bin : m_bins)
         bin *= 1.f - duration / 120.f;
      m_bins[std::clamp(static_cast<int>(db) - minDb, 0, nBins - 1)] += duration;

      // Loudness is the mean power, without the parts which are more than 10dB below the mean power of everything
      const auto meanDb = [this](const float gate)
      {
         float sum = 0.f, weight = 0.f;
         for (int i = 0; i < nBins; i++)
         {
            const float level = static_cast<float>(minDb + i) + (minDb + i < 0 ? -0.5f : 0.5f); // Bins are truncated toward 0
            if (level < gate)
               continue;
            sum += m_bins[i] * std::pow(10.f, level / 10.f);
            weight += m_bins[i];
         }
         return weight > 0.f ? 10.f * std::log10(sum / weight) : -100.f;
      };
      m_loudnessDb = meanDb(meanDb(-1000.f) - 10.f);

      // Wait to have heard enough, then settle quickly, and slowly follow the changes afterward
      if (m_activeTime < 1.5f)
         return;
      const float target = std::clamp(m_config.targetDb - m_loudnessDb, m_config.minGainDb, m_config.maxGainDb);
      const float step = (m_activeTime < 15.f ? 6.f : 1.f) * duration;
      m_gainDb += std::clamp(target - m_gainDb, -step, step);
   }

   const Config m_config;
   std::mutex m_mutex;
   bool m_enabled = false;
   float m_sourceVolume = 1.f;
   float m_low[8] = {};
   double m_blockEnergy = 0.;
   int m_blockFrames = 0;
   float m_bins[nBins] = {};
   float m_activeTime = 0.f;
   float m_loudnessDb = -100.f;
   float m_gainDb = 0.f;
   float m_smoothGain = 1.f;
   float m_limiterGain = 1.f;
};

}
