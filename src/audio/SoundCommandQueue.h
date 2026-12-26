// license:GPLv3+

#pragma once

#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>

namespace VPX
{

// Commands of a sound player, run in order by a thread which is shared by all the players. There used to be one thread per player, and players are
// kept until the table is closed: after some minutes of play this was hundreds of threads.
class SoundCommandQueue final
{
public:
   // Opening a music file can take some time, so it does not share the thread of the other sounds
   explicit SoundCommandQueue(const bool isMusic)
      : m_worker(GetWorker(isMusic))
   {
   }
   ~SoundCommandQueue() { Wait(); }
   SoundCommandQueue(const SoundCommandQueue&) = delete;
   SoundCommandQueue& operator=(const SoundCommandQueue&) = delete;

   void Enqueue(std::function<void()>&& command)
   {
      {
         const std::lock_guard lock(m_worker.mutex);
         m_pending++;
         m_worker.commands.push_back({ std::move(command), this });
      }
      m_worker.wakeUp.notify_one();
   }

   // Until all the commands of this player are done. Must not be called from a command
   void Wait()
   {
      std::unique_lock lock(m_worker.mutex);
      m_worker.done.wait(lock, [this]() { return m_pending == 0; });
   }

private:
   struct Command
   {
      std::function<void()> run;
      SoundCommandQueue* owner;
   };

   struct Worker
   {
      explicit Worker(const char* const name)
         : thread([this, name]() { Loop(name); })
      {
      }

      ~Worker()
      {
         {
            const std::lock_guard lock(mutex);
            stop = true;
         }
         wakeUp.notify_all();
         thread.join();
      }

      void Loop(const char* name);

      std::mutex mutex;
      std::condition_variable wakeUp;
      std::condition_variable done;
      std::deque<Command> commands;
      bool stop = false;
      std::thread thread; // Last member, as it uses the others
   };

   static Worker& GetWorker(const bool isMusic);

   Worker& m_worker;
   int m_pending = 0; // Guarded by the mutex of the worker
};

}
