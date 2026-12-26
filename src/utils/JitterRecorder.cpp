// license:GPLv3+

#include "core/stdafx.h"
#include "JitterRecorder.h"

#ifdef ENABLE_JITTER_RECORDER

#include <atomic>
#include <condition_variable>
#include <deque>
#include <fcntl.h>
#include <fstream>
#include <mutex>
#include <sched.h>
#include <sys/resource.h>
#include <thread>
#include <unistd.h>
#include <utility>

namespace Jitter
{

static constexpr uint64_t MinEventUs = 400; // Shorter operations are not kept
static constexpr int ReportDelay = 3; // Frames to wait before reporting, to know the whole activity of the game logic thread
static constexpr int MaxReportsPerSecond = 4;

// What a thread did since the last call: a late thread was either working, ready but without a processor, or blocked (the rest of the time)
struct ThreadUse
{
   float cpuMs = 0.f;
   float queuedMs = -1.f; // Ready to run but waiting for a processor. Negative if not provided by the system
   long preempted = 0, minorFaults = 0, majorFaults = 0;
   int core = -1;
};

class ThreadMeter
{
public:
   ~ThreadMeter()
   {
      if (m_schedstat >= 0)
         close(m_schedstat);
   }

   ThreadUse Update()
   {
      if (m_tid != gettid())
      {
         m_tid = gettid();
         if (m_schedstat >= 0)
            close(m_schedstat);
         m_schedstat = open(std::format("/proc/self/task/{}/schedstat", m_tid).c_str(), O_RDONLY | O_CLOEXEC);
         m_cpu = m_queued = 0;
      }
      ThreadUse use;
      use.core = sched_getcpu();
      uint64_t cpu = 0, queued = 0;
      char buffer[96];
      ssize_t length = m_schedstat >= 0 ? pread(m_schedstat, buffer, sizeof(buffer) - 1, 0) : 0;
      if (length > 0)
      {
         buffer[length] = 0;
         char* next = nullptr;
         cpu = strtoull(buffer, &next, 10);
         queued = strtoull(next, nullptr, 10);
         use.queuedMs = m_queued == 0 ? 0.f : static_cast<float>(queued - m_queued) * 1e-6f;
      }
      else
      {
         timespec time;
         clock_gettime(CLOCK_THREAD_CPUTIME_ID, &time);
         cpu = static_cast<uint64_t>(time.tv_sec) * 1000000000ull + static_cast<uint64_t>(time.tv_nsec);
      }
      use.cpuMs = m_cpu == 0 ? 0.f : static_cast<float>(cpu - m_cpu) * 1e-6f;
      m_cpu = cpu;
      m_queued = queued;
      rusage usage;
      if (getrusage(RUSAGE_THREAD, &usage) == 0)
      {
         use.preempted = usage.ru_nivcsw - m_preempted;
         use.minorFaults = usage.ru_minflt - m_minorFaults;
         use.majorFaults = usage.ru_majflt - m_majorFaults;
         m_preempted = usage.ru_nivcsw;
         m_minorFaults = usage.ru_minflt;
         m_majorFaults = usage.ru_majflt;
      }
      return use;
   }

private:
   pid_t m_tid = 0;
   int m_schedstat = -1;
   uint64_t m_cpu = 0, m_queued = 0;
   long m_preempted = 0, m_minorFaults = 0, m_majorFaults = 0;
};

struct EventRecord
{
   uint64_t start = 0, end = 0;
   pid_t tid = 0;
   const char* type = nullptr;
   std::string name;
};

struct LogicRecord
{
   uint64_t start = 0, end = 0;
   LogicTimes times {};
   ThreadUse use;
};

struct LateFrame
{
   uint64_t start = 0, end = 0; // Time between the 2 answers of the headset
   float lateMs = 0.f; // Time during which the previous frame was shown again
   float periodMs = 0.f;
   float gpuMs = 0.f;
   float sections[static_cast<int>(Render::Count)] = {};
   float prevSections[static_cast<int>(Render::Count)] = {}; // The images are prepared in advance, so the cause may be the frame before
   ThreadUse render;
   int framesToReport = 0;
};

static std::mutex s_mutex;
static std::condition_variable s_wakeUp;
static std::thread s_writer;
static bool s_running = false;
static std::deque<LateFrame> s_ready; // To be written
static std::array<EventRecord, 512> s_events;
static size_t s_eventPos = 0;
static std::array<LogicRecord, 32> s_logic;
static size_t s_logicPos = 0;
static unsigned int s_missed = 0; // Not written, there were too many

// Only used by the render thread
static uint64_t s_lastMark = 0, s_frameStart = 0;
static float s_sections[static_cast<int>(Render::Count)], s_prevSections[static_cast<int>(Render::Count)];
static int64_t s_lastDisplayTime = 0;
static uint64_t s_playingSince = 0;
static std::deque<LateFrame> s_pending;
static uint64_t s_secondStart = 0;
static int s_reportsInSecond = 0;

static std::atomic<int> s_soundPlayers = 0, s_soundPlayersCreated = 0, s_textures = 0, s_buffers = 0;
static std::atomic<int64_t> s_textureBytes = 0;
static std::atomic<pid_t> s_renderTid = 0, s_logicTid = 0;

// Statistics of the current minute
static std::atomic<unsigned int> s_frames = 0, s_lateFrames = 0;
static std::array<std::atomic<unsigned int>, static_cast<int>(Render::Count)> s_causes {};

static const char* const SectionNames[] = { "other", "headset wait", "image wait", "game wait", "submit", "graphics", "headset submit" };
static_assert(std::size(SectionNames) == static_cast<size_t>(Render::Count));

static int LargestExcess(const LateFrame& frame)
{
   // Usual times are far below the frame period, except waiting for the headset which fills what remains
   int largest = static_cast<int>(Render::HeadsetWait);
   float value = frame.periodMs * 0.75f;
   for (int i = 0; i < static_cast<int>(Render::Count); i++)
   {
      if (i == static_cast<int>(Render::HeadsetWait))
         continue;
      if (const float time = max(frame.sections[i], frame.prevSections[i]); time > value)
      {
         value = time;
         largest = i;
      }
   }
   return largest;
}

static std::string ReadFile(const std::string& path)
{
   std::ifstream file(path);
   std::string line;
   std::getline(file, line);
   return line;
}

static std::string Describe(const ThreadUse& use, const float wallMs)
{
   const std::string mhz = ReadFile(std::format("/sys/devices/system/cpu/cpu{}/cpufreq/scaling_cur_freq", use.core));
   return std::format("ran {:.1f}, queued {:.1f}, blocked {:.1f}, preempted {}, page faults {}+{}, core {} {}", use.cpuMs, use.queuedMs, max(0.f, wallMs - use.cpuMs - max(0.f, use.queuedMs)), use.preempted, use.minorFaults,
      use.majorFaults, use.core, mhz.empty() ? "?"s : std::to_string(atoi(mhz.c_str()) / 1000) + " MHz");
}

static std::string DescribeSections(const float* const sections)
{
   std::string text;
   for (int i = 0; i < static_cast<int>(Render::Count); i++)
      if (sections[i] >= 0.2f)
         text += std::format("{}{} {:.1f}", text.empty() ? "" : ", ", SectionNames[i], sections[i]);
   return text;
}

static void Write(const LateFrame& frame, const std::vector<LogicRecord>& logic, const std::vector<EventRecord>& events, const unsigned int missed)
{
   PLOGI << std::format("JITTER {:.1f} ms late, mostly {} | render: {} | before: {} | {} | GPU {:.1f}{}", frame.lateMs, SectionNames[LargestExcess(frame)], DescribeSections(frame.sections), DescribeSections(frame.prevSections),
      Describe(frame.render, static_cast<float>(frame.end - frame.start) * 1e-3f), frame.gpuMs, missed ? std::format(" | {} others not shown", missed) : ""s);
   for (const LogicRecord& record : logic)
   {
      const float wallMs = static_cast<float>(record.end - record.start) * 1e-3f;
      if (wallMs > 1.3f * frame.periodMs || record.times.sleep < 1000)
         PLOGI << std::format("JITTER   game {:+.1f} ms: took {:.1f}, prepare {:.1f}, script {:.1f}, physics {:.1f}, misc {:.1f}, idle {:.1f} | {}", (static_cast<double>(record.start) - static_cast<double>(frame.start)) * 1e-3, wallMs,
            record.times.prepare * 1e-3f, record.times.script * 1e-3f, record.times.physics * 1e-3f, record.times.misc * 1e-3f, record.times.sleep * 1e-3f, Describe(record.use, wallMs));
   }
   std::string list;
   for (const EventRecord& event : events)
      list += std::format("{}{}{}{} {:.1f} ms at {:+.1f} ({})", list.empty() ? "" : "; ", event.type, event.name.empty() ? "" : " ", event.name, static_cast<float>(event.end - event.start) * 1e-3f,
         (static_cast<double>(event.start) - static_cast<double>(frame.start)) * 1e-3, event.tid == s_renderTid ? "render"s : event.tid == s_logicTid ? "game"s : std::to_string(event.tid));
   if (!list.empty())
      PLOGI << "JITTER   slow: " << list.substr(0, 900);
}

static void WriteSummary()
{
   const unsigned int frames = s_frames.exchange(0);
   const unsigned int late = s_lateFrames.exchange(0);
   std::string causes;
   for (int i = 0; i < static_cast<int>(Render::Count); i++)
      if (const unsigned int count = s_causes[i].exchange(0); count > 0)
         causes += std::format("{}{} {}", causes.empty() ? "" : ", ", SectionNames[i], count);
   if (frames == 0)
      return;
   std::string memory;
   std::ifstream status("/proc/self/status");
   std::string line;
   while (std::getline(status, line))
      for (const char* const key : { "VmRSS:", "RssAnon:", "VmSwap:", "Threads:" })
         if (line.starts_with(key))
         {
            const int value = atoi(line.c_str() + strlen(key));
            memory += line.starts_with("Threads:") ? std::format(", {} threads", value) : std::format("{}{} {} MB", memory.empty() ? "" : ", ", string(key, strlen(key) - 1), value / 1024);
         }
   PLOGI << std::format("JITTER SUMMARY {} late frames of {} ({}) | {} | {} sound players ({} created), {} textures {} MB, {} buffers", late, frames, causes.empty() ? "-"s : causes, memory, s_soundPlayers.load(), s_soundPlayersCreated.load(),
      s_textures.load(), s_textureBytes.load() / 1000000, s_buffers.load());
}

static void WriterLoop()
{
   SetThreadName("VPX.Jitter"s);
   setpriority(PRIO_PROCESS, static_cast<id_t>(gettid()), 15);
   uint64_t lastSummary = usec();
   std::unique_lock lock(s_mutex);
   while (s_running)
   {
      s_wakeUp.wait_for(lock, std::chrono::seconds(1));
      while (!s_ready.empty())
      {
         const LateFrame frame = s_ready.front();
         s_ready.pop_front();
         const unsigned int missed = std::exchange(s_missed, 0);
         // The previous frame matters too, see LateFrame::prevSections
         const uint64_t start = frame.start - min(frame.start, static_cast<uint64_t>(frame.periodMs * 1000.f));
         std::vector<LogicRecord> logic;
         for (size_t i = 0; i < s_logic.size(); i++)
            if (const LogicRecord& record = s_logic[(s_logicPos + i) % s_logic.size()]; record.end > start && record.start < frame.end)
               logic.push_back(record);
         std::vector<EventRecord> events;
         for (size_t i = 0; i < s_events.size(); i++)
            if (const EventRecord& event = s_events[(s_eventPos + i) % s_events.size()]; event.type && event.end > start && event.start < frame.end)
               events.push_back(event);
         lock.unlock();
         Write(frame, logic, events, missed);
         lock.lock();
      }
      if (const uint64_t now = usec(); now - lastSummary > 60000000)
      {
         lastSummary = now;
         lock.unlock();
         WriteSummary();
         lock.lock();
      }
   }
}

void Start()
{
   Stop();
   s_renderTid = gettid();
   s_lastMark = s_frameStart = s_playingSince = 0;
   s_lastDisplayTime = 0;
   s_pending.clear();
   memset(s_sections, 0, sizeof(s_sections));
   memset(s_prevSections, 0, sizeof(s_prevSections));
   const std::lock_guard lock(s_mutex);
   s_running = true;
   s_writer = std::thread(WriterLoop);
}

void Stop()
{
   {
      const std::lock_guard lock(s_mutex);
      s_running = false;
   }
   s_wakeUp.notify_all();
   if (s_writer.joinable())
      s_writer.join();
}

void RenderMark(Render section)
{
   const uint64_t now = usec();
   if (s_lastMark != 0)
      s_sections[static_cast<int>(section)] += static_cast<float>(now - s_lastMark) * 1e-3f;
   s_lastMark = now;
}

void RenderFrame(int64_t displayTimeNs, int64_t periodNs, float gpuMs, bool isPlaying)
{
   static ThreadMeter meter;
   const uint64_t now = usec();
   const ThreadUse use = meter.Update();
   if (!isPlaying)
      s_playingSince = 0;
   else if (s_playingSince == 0)
      s_playingSince = now;
   const int64_t elapsed = displayTimeNs - s_lastDisplayTime;
   // The first seconds are spent creating the resources of the parts when they are first seen
   if (s_lastDisplayTime != 0 && periodNs > 0 && s_playingSince != 0 && now - s_playingSince > 5000000 && elapsed < 2000000000)
   {
      s_frames++;
      if (elapsed > periodNs * 3 / 2)
      {
         LateFrame frame;
         frame.start = s_frameStart;
         frame.end = now;
         frame.lateMs = static_cast<float>(elapsed - periodNs) * 1e-6f;
         frame.periodMs = static_cast<float>(periodNs) * 1e-6f;
         frame.gpuMs = gpuMs;
         memcpy(frame.sections, s_sections, sizeof(s_sections));
         memcpy(frame.prevSections, s_prevSections, sizeof(s_prevSections));
         frame.render = use;
         frame.framesToReport = ReportDelay;
         s_lateFrames++;
         s_causes[LargestExcess(frame)]++;
         if (now - s_secondStart > 1000000)
         {
            s_secondStart = now;
            s_reportsInSecond = 0;
         }
         if (++s_reportsInSecond <= MaxReportsPerSecond)
            s_pending.push_back(frame);
         else
         {
            const std::lock_guard lock(s_mutex);
            s_missed++;
         }
      }
   }
   bool wakeUp = false;
   for (LateFrame& frame : s_pending)
      frame.framesToReport--;
   while (!s_pending.empty() && s_pending.front().framesToReport <= 0)
   {
      const std::lock_guard lock(s_mutex);
      s_ready.push_back(s_pending.front());
      s_pending.pop_front();
      wakeUp = true;
   }
   if (wakeUp)
      s_wakeUp.notify_one();
   s_lastDisplayTime = displayTimeNs;
   s_frameStart = now;
   memcpy(s_prevSections, s_sections, sizeof(s_sections));
   memset(s_sections, 0, sizeof(s_sections));
}

void LogicFrame(const LogicTimes& previous)
{
   static ThreadMeter meter;
   static uint64_t start = 0;
   const uint64_t now = usec();
   LogicRecord record;
   record.start = start == 0 ? now : start;
   record.end = now;
   record.times = previous;
   record.use = meter.Update();
   start = now;
   s_logicTid = gettid();
   const std::lock_guard lock(s_mutex);
   s_logic[s_logicPos] = record;
   s_logicPos = (s_logicPos + 1) % s_logic.size();
}

void Event(const char* type, const std::string& name, uint64_t startUs, uint64_t endUs)
{
   if (endUs - startUs < MinEventUs)
      return;
   const std::lock_guard lock(s_mutex);
   s_events[s_eventPos] = { startUs, endUs, gettid(), type, name };
   s_eventPos = (s_eventPos + 1) % s_events.size();
}

void Resources(int textures, int64_t textureBytes, int buffers)
{
   s_textures = textures;
   s_textureBytes = textureBytes;
   s_buffers = buffers;
}

void SoundPlayers(int delta)
{
   s_soundPlayers += delta;
   if (delta > 0)
      s_soundPlayersCreated += delta;
}

Scope::Scope(const char* type, const std::string* name)
   : m_type(type)
   , m_name(name)
   , m_start(usec())
{
}

Scope::~Scope()
{
   if (const uint64_t end = usec(); end - m_start >= MinEventUs)
      Event(m_type, m_name ? *m_name : std::string(), m_start, end);
}

}

#endif
