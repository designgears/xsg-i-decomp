/* RetroAchievements in the renderer (port/docs/ACHIEVEMENTS.md): the requests the game's client asks for, the badges,
 * the unlock notice, and what the settings and the Progress page show.  The client itself runs in the game
 * (port/runtime/achievements.c); the two meet in the shared block of ach_shared.h. */
#pragma once
#include <cstdint>
#include <string>

#include "../../runtime/ach_shared.h"
#include "art.h"
#include "ui.h"

namespace pcui {

/* ach_net.cpp */
void AchNetInit(void* shm_base);               // the shared block; nothing without it (or in a recording of 12)
void AchNetPoll();                             // once per frame: the worker that sends the requests, while they are on
AchShared* AchShm();                           // null: no game
/* One GET, waited for (so not on the drawing thread): the HTTP status, 0 without an answer or with more than `most` bytes. */
int WebGet(const std::string& url, const char* agent, size_t most, std::string* body);
/* A badge by its address: tex 0 until it has been fetched (or read from the cache) and made a texture. */
Picture AchBadge(const char* url);
void AchBadgesPump();                          // once per frame: fetched badges become textures

/* ach_ui.cpp */
const AchState& AchNow();                      // the client's state, as last published whole
bool AchOn();                                  // achievements.enabled
void AchLogin();                               // asks for the name, then the password
void AchLogout();
std::string AchAccount();                      // "Logged in as ...", "Not logged in", ...
std::string AchSummary();                      // the set: "12 of 40 unlocked, 85 of 400 points"
bool AchNoticeUp(double now);                  // a notice is to be drawn over the game
void AchNoticeDraw();
void AchProgress(const R& body);               // the Progress page's view of the set

}  // namespace pcui
