// Green Lantern: Rise of the Manhunters: game-specific host code.
//
// Every address belongs to default.xex 0.0.0.5 (title 575207E9, media 20E053E5),
// as pinned in disc-manifest.json.

#include "greenlantern_pch.h"

#include <sched.h>
#include <time.h>

#include <algorithm>
#include <atomic>
#include <bit>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <mutex>
#include <thread>
#include <unordered_map>

namespace {

uint32_t LoadWord(uint8_t* base, uint32_t address) {
  return REX_LOAD_U32(address);
}

}  // namespace

// The XDK Direct3D library waits for the GPU (ring buffer space, fences) in loops that call
// sub_8259FC30 with a wait record that sub_8259FB38 set up (+0 device, +4 reason, +20 start
// timebase). It pauses with db16cyc instructions, checks for a GPU hang, and returns 1 to keep
// waiting. The pause translates to nothing, so a waiting thread would spin a whole core. A check
// that says "keep waiting" yields during the first millisecond of a wait, so short waits end as
// soon as the GPU catches up, and sleeps 0.1 ms at a time after that.
REX_EXTERN(__imp__sub_8259FC30);
REX_HOOK_RAW(sub_8259FC30) {
  using Clock = std::chrono::steady_clock;
  thread_local uint32_t wait_record = 0;
  thread_local uint32_t wait_started_tb = 0;
  thread_local Clock::time_point wait_started;
  const uint32_t record = ctx.r3.u32;
  __imp__sub_8259FC30(ctx, base);
  if (ctx.r3.u32 == 0) {
    return;
  }
  const uint32_t started_tb = LoadWord(base, record + 20);
  const auto now = Clock::now();
  if (record != wait_record || started_tb != wait_started_tb) {
    wait_record = record;
    wait_started_tb = started_tb;
    wait_started = now;
  }
  if (now - wait_started < std::chrono::milliseconds(1)) {
    sched_yield();
  } else {
    const timespec pause = {0, 100000};
    nanosleep(&pause, nullptr);
  }
}

// The game waits for the display (the frame limiter sub_82402E38, which lets a frame start two
// refreshes after the last one, or one in menus that run at 60) and for occlusion queries by
// testing and calling sub_82375480, a bare NtYieldExecution, until the answer comes. All four
// callers only get there after a "not yet". A yield returns at once here, so the main thread spun
// for whatever was left of each frame: 74 to 89% of a core on the title screen and in the menus.
REX_HOOK_RAW(sub_82375480) {
  const timespec pause = {0, 100000};
  nanosleep(&pause, nullptr);
  ctx.r3.u64 = 1;
}

// The engine's worker threads run one loop (sub_824E8E28): Sleep(0), wait for "run", do one pass.
// The movie player's thread leaves "run" set and so calls the movie decoder without a pause, with
// nothing to do most of the time. After a pass that did next to nothing its Sleep(0) becomes a
// short sleep; passes that decode follow each other as before.
REX_EXTERN(__imp__sub_82375450);
REX_HOOK_RAW(sub_82375450) {
  constexpr uint32_t kWorkerLoop = 0x824E8E94;       // return address in sub_824E8E28
  constexpr uint32_t kMoviePlayerPass = 0x82142130;  // the movie thread's pass, at worker + 8
  if (ctx.lr != kWorkerLoop || LoadWord(base, ctx.r31.u32 + 8) != kMoviePlayerPass) {
    __imp__sub_82375450(ctx, base);
    return;
  }
  using Clock = std::chrono::steady_clock;
  thread_local Clock::time_point pass_started;
  if (Clock::now() - pass_started < std::chrono::microseconds(150)) {
    const timespec pause = {0, 250000};
    nanosleep(&pause, nullptr);
  } else {
    sched_yield();
  }
  pass_started = Clock::now();
}

// Events the XAudio2 library writes itself.
//
// The library builds its events in its own memory, and the Xbox kernel uses that memory as the
// event. ReXGlue creates a host event the first time a guest address is waited on or signalled and
// keeps it, so it misses two things:
//
// - sub_825E52A0 writes a new event in place. One at the address of a freed event inherits the old
//   host state.
// - The render client's shutdown (sub_825E5530) sets its "stop" event (at client + 48), unregisters
//   the client and then resets the event with a plain store.
//
// Every movie has an audio client of its own, built at the address of the last one. After the
// logos, the New Game movie's client found "stop" still signalled on the host and never rendered.
// The movie's sound was not consumed, the player could not read past it, and the picture stopped
// after 35 frames for good. After each of those writes the host event now gets the state the guest
// header holds.
REX_EXTERN(__imp__KeSetEvent);
REX_EXTERN(__imp__KeResetEvent);

namespace {

void SyncGuestEvent(PPCContext& ctx, u8* base, uint32_t event) {
  if (event == 0) {
    return;
  }
  const PPCContext saved = ctx;
  ctx.r3.u64 = event;
  if (LoadWord(base, event + 4) != 0) {
    ctx.r4.u64 = 0;  // priority increment
    ctx.r5.u64 = 0;  // no wait follows
    __imp__KeSetEvent(ctx, base);
  } else {
    __imp__KeResetEvent(ctx, base);
  }
  ctx = saved;
}

}  // namespace

REX_EXTERN(__imp__sub_825E52A0);
REX_HOOK_RAW(sub_825E52A0) {
  __imp__sub_825E52A0(ctx, base);
  SyncGuestEvent(ctx, base, ctx.r3.u32);
}

REX_EXTERN(__imp__sub_825E5530);
REX_HOOK_RAW(sub_825E5530) {
  const uint32_t client = ctx.r3.u32;
  __imp__sub_825E5530(ctx, base);
  SyncGuestEvent(ctx, base, LoadWord(base, client + 48));
}

// Sounds far too slow. FMOD mixes into a short ring that an XAudio voice plays in a loop, and its
// mixer thread looks at the play position about every 1.3 ms to see which blocks have been played.
// XAudio moves that position by one block per request for sound, which the console makes every
// 5.33 ms. A host device that takes 1024 samples at a time makes four requests at once: the position
// goes once around the ring between two looks and the mixer misses it. Lines of speech then took
// many times their length, and scenes that wait for a line seemed to hang at the first Manhunter
// gate. Requests (sub_825E5438, the render client's callback) are therefore spaced 5 ms apart, at
// most one of them early, which is still faster than the host takes them.
// GREENLANTERN_AUDIO_PACING=0 in the environment turns it off, for comparison.
REX_EXTERN(__imp__sub_825E5438);
REX_HOOK_RAW(sub_825E5438) {
  static const bool enabled = [] {
    const char* given = std::getenv("GREENLANTERN_AUDIO_PACING");
    return !given || *given != '0';
  }();
  if (enabled) {
    using Clock = std::chrono::steady_clock;
    constexpr auto kSpacing = std::chrono::microseconds(5000);
    static std::mutex lock;
    static std::unordered_map<uint32_t, Clock::time_point> due_by_client;  // FMOD's and a movie's
    Clock::time_point due;
    const auto now = Clock::now();
    {
      std::lock_guard guard(lock);
      Clock::time_point& next = due_by_client[ctx.r3.u32];
      next = std::max(next + kSpacing, now - kSpacing);
      due = next;
    }
    if (due > now) {
      std::this_thread::sleep_until(due);
    }
  }
  __imp__sub_825E5438(ctx, base);
}

// A stream's file that stays busy.
//
// FMOD keeps a streamed file's state in one word (file + 392): 0x10 busy, 0x40 stop reading, 0x80 half
// of the buffer wanted, and more. The threads that read a stream clear 0x40 in it at every read
// (sub_82692EC8), the file thread clears 0x10 and 0x80 in it when a half is filled (sub_82693910),
// and each does so with a load, a change and a store. When a reader loads the word just before the
// file thread's stores and stores it just after, 0x10 and 0x80 come back with no read pending. The
// next thread that moves the stream (sub_82697DA0) waits for 0x10 to clear for ever, the sound bank
// stays "loading", and the streamer waits for it on the next level change: a black screen when level
// 6 was restarted after 13 minutes of play, with DIALOG_EN.fsb in that state.
//
// midasm_hook entries in the manifest replace all those stores. Each changes only the bits that
// differ between the value loaded and the value to store, atomically.
namespace {

std::atomic<uint8_t*> g_memory{nullptr};

void ChangeFileFlags(uint32_t file, uint32_t set, uint32_t clear) {
  uint8_t* base = g_memory.load(std::memory_order_relaxed);
  auto* word = reinterpret_cast<uint32_t*>(REX_RAW_ADDR(file + 392));
  std::atomic_ref<uint32_t> flags(*word);
  uint32_t old = flags.load(std::memory_order_relaxed);
  while (!flags.compare_exchange_weak(
      old, std::byteswap((std::byteswap(old) & ~clear) | set), std::memory_order_seq_cst)) {
  }
}

}  // namespace

// The file object's constructor: runs before any of the hooks below.
REX_EXTERN(__imp__sub_82693CD0);
REX_HOOK_RAW(sub_82693CD0) {
  g_memory.store(base, std::memory_order_relaxed);
  __imp__sub_82693CD0(ctx, base);
}

void GreenLanternFileFlags(PPCRegister& loaded, PPCRegister& changed, PPCRegister& file) {
  ChangeFileFlags(file.u32, changed.u32 & ~loaded.u32, loaded.u32 & ~changed.u32);
}

void GreenLanternFileFlagsReadStart(PPCRegister& file) { ChangeFileFlags(file.u32, 0, 0x40); }

// The first or the second half of the buffer now holds data.
void GreenLanternFileFlagsHalfFilled(PPCRegister& file, PPCRegister& offset) {
  ChangeFileFlags(file.u32, offset.u32 != 0 ? 0x200 : 0x100, 0);
}
