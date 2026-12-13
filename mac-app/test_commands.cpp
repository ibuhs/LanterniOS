// Level commands for the macOS build only; the iOS app does not contain them.
//
// The shipped game still has the developers' table of levels. "cmd <text>" in the input script
// (input_script.cpp) queues a command here; the main thread runs it at its next level check, once
// per frame:
//
//   level <n> [checkpoint]   the next level change goes to this level instead (1 to 10 are the
//                            story's, 11 is the main menu): give it before "Continue"
//   god                      the player takes no damage (the developers' own switch)
//
// Addresses belong to default.xex 0.0.0.5 (title 575207E9, media 20E053E5).

#include "greenlantern_pch.h"

#include <cstdio>
#include <mutex>
#include <string>
#include <vector>

namespace {

std::mutex g_lock;
std::vector<std::string> g_commands;

constexpr uint32_t kGamePointer = 0x8283691C;
constexpr uint32_t kDebugOptions = 0x82838F54;  // options object; its word at +224 is god mode
uint32_t g_next_level = 0;
uint32_t g_next_checkpoint = 0;

}  // namespace

void RunEngineCommand(const std::string& text) {
  std::lock_guard lock(g_lock);
  g_commands.push_back(text);
}

// Starts a level. r3 is the game's session object: level now playing at +52, next one at +56.
REX_EXTERN(__imp__sub_82221BA0);
REX_HOOK_RAW(sub_82221BA0) {
  std::fprintf(stderr, "start level %u, checkpoint %u\n", REX_LOAD_U32(ctx.r3.u32 + 56),
               REX_LOAD_U32(REX_LOAD_U32(kGamePointer) + 1488));
  __imp__sub_82221BA0(ctx, base);
}

// Leaves the level now playing for the one at session + 56.
REX_EXTERN(__imp__sub_822222E0);
REX_HOOK_RAW(sub_822222E0) {
  if (g_next_level) {
    REX_STORE_U32(ctx.r3.u32 + 56, g_next_level);
    REX_STORE_U32(REX_LOAD_U32(kGamePointer) + 1488, g_next_checkpoint);
    g_next_level = 0;
  }
  std::fprintf(stderr, "leave level %u for %u\n", REX_LOAD_U32(ctx.r3.u32 + 52),
               REX_LOAD_U32(ctx.r3.u32 + 56));
  __imp__sub_822222E0(ctx, base);
}

// Runs once a level is loaded, before the game looks its checkpoint up in the level's list (count at
// level + 100, 80-byte records at level + 188, number first). Prints the list, and starts the level
// from its beginning when a command asked for a number that is not in it: the game reads through a
// null record then.
REX_EXTERN(__imp__sub_823953B8);
REX_HOOK_RAW(sub_823953B8) {
  const uint32_t game = REX_LOAD_U32(kGamePointer);
  const uint32_t level = REX_LOAD_U32(game + 312);
  const uint32_t count = REX_LOAD_U32(level + 100);
  const uint32_t records = REX_LOAD_U32(level + 188);
  const uint32_t wanted = REX_LOAD_U32(game + 1488);
  std::string list;
  bool found = wanted == 0;
  for (uint32_t i = 0; records && i < count; ++i) {
    const uint32_t number = REX_LOAD_U32(records + i * 80);
    list += " " + std::to_string(number);
    found |= number == wanted;
  }
  std::fprintf(stderr, "checkpoints in this level:%s; asked for %u%s\n", list.c_str(), wanted,
               found ? "" : ", not there");
  if (!found) {
    REX_STORE_U32(game + 1488, 0);
  }
  __imp__sub_823953B8(ctx, base);
}

// The main thread's level check, once per frame.
REX_EXTERN(__imp__sub_8237ACB8);
REX_HOOK_RAW(sub_8237ACB8) {
  std::vector<std::string> commands;
  {
    std::lock_guard lock(g_lock);
    commands.swap(g_commands);
  }
  for (const std::string& command : commands) {
    const uint32_t game = REX_LOAD_U32(kGamePointer);
    unsigned level = 0, checkpoint = 0;
    if (game && std::sscanf(command.c_str(), "level %u %u", &level, &checkpoint) >= 1 &&
        level < REX_LOAD_U32(game + 508)) {
      g_next_level = level;
      g_next_checkpoint = checkpoint;
      std::fprintf(stderr, "test command: level %u, checkpoint %u\n", level, checkpoint);
    } else if (command == "god" && REX_LOAD_U32(kDebugOptions)) {
      REX_STORE_U32(REX_LOAD_U32(kDebugOptions) + 224, 1);
      std::fprintf(stderr, "test command: god mode\n");
    } else {
      std::fprintf(stderr, "test command not known: %s\n", command.c_str());
    }
  }
  __imp__sub_8237ACB8(ctx, base);
}
