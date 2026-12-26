// license:GPLv3+

#pragma once

#include <cstdint>
#include <string>

// Finds the cause of late frames in VR: each time the headset had to show the same frame again, logs where the time was spent by the render and
// game logic threads, whether they were running, waiting for a processor or blocked, and the slow operations which happened meanwhile.
// Everything is written by a dedicated low priority thread, to not add its own jitters. Not included in releases.

#if defined(__ANDROID__) && defined(ENABLE_XR) && !defined(QUEST_RELEASE)
#define ENABLE_JITTER_RECORDER
#endif

namespace Jitter
{

// Where the render thread spends its time
enum class Render
{
   Other,
   HeadsetWait, // The headset asks to wait before the next frame: normal when everything is on time, also long when the GPU is late
   ImageWait, // Waiting for an image to render to
   GameWait, // Waiting for the game logic thread to prepare the frame
   Submit, // Sending the frame to the graphics library
   Graphics, // Graphics library: resources, command buffers, waiting for the GPU
   HeadsetSubmit, // Giving the frame to the headset
   Count
};

struct LogicTimes // Microseconds
{
   unsigned int prepare, script, physics, misc, sleep;
};

#ifdef ENABLE_JITTER_RECORDER

void Start(); // Render thread, when it starts
void Stop(); // Same
void RenderMark(Render section); // Render thread: the time elapsed since the previous call was spent in this section
void RenderFrame(int64_t displayTimeNs, int64_t periodNs, float gpuMs, bool isPlaying); // Render thread: the headset gave the time of the next frame
void LogicFrame(const LogicTimes& previous); // Game logic thread: start of a frame, with the times of the previous one
void Event(const char* type, const std::string& name, uint64_t startUs, uint64_t endUs); // Any thread: something which took time
void Resources(int textures, int64_t textureBytes, int buffers); // Render thread, from time to time
void SoundPlayers(int delta);

class Scope final
{
public:
   explicit Scope(const char* type, const std::string* name = nullptr);
   ~Scope();
   Scope(const Scope&) = delete;
   Scope& operator=(const Scope&) = delete;

private:
   const char* const m_type;
   const std::string* const m_name;
   const uint64_t m_start;
};

#else

inline void Start() { }
inline void Stop() { }
inline void RenderMark(Render) { }
inline void RenderFrame(int64_t, int64_t, float, bool) { }
inline void LogicFrame(const LogicTimes&) { }
inline void Event(const char*, const std::string&, uint64_t, uint64_t) { }
inline void Resources(int, int64_t, int) { }
inline void SoundPlayers(int) { }

class Scope final
{
public:
   explicit Scope(const char*, const std::string* = nullptr) { }
};

#endif

}
