// BLE link to a phone app (device only). Protocol:
//
//   service  b7e10001-5a1e-4c2b-9f00-6279746c6e67
//   CMD      b7e10002-...  write (with or without response): command lines from api.h,
//                          separated by '\n' (one line per write is fine too)
//   OUT      b7e10003-...  notify: newline-terminated JSON messages, split into
//                          notifications of (MTU - 3) bytes; join until '\n'.
//                          Replies:      {"re":"<command>","data":<reply JSON>}
//                          Pushed state: {"re":"state","data":<state JSON>} when anything
//                          changes (at most every 2 s) and on connect.
//                          Before deep sleep: {"re":"sleep","data":{}}
//                          LINK, to a phone listed as a peer (see api.h "peer"):
//                            {"re":"link","data":{"type":"challenge"|"gift","seed":N,"item":N,
//                             "species":N,"strength":N,"effort":N,"power":N,"stage":N,"name":"..."}}
//   STATE    b7e10004-...  read: the current state JSON (long read)
//
// Ask for a bigger MTU (e.g. 247) after connecting; it works at 23, just in more pieces.
#pragma once
#include <stdint.h>

#define BLE_SERVICE_UUID "b7e10001-5a1e-4c2b-9f00-6279746c6e67"
#define BLE_CMD_UUID     "b7e10002-5a1e-4c2b-9f00-6279746c6e67"
#define BLE_OUT_UUID     "b7e10003-5a1e-4c2b-9f00-6279746c6e67"
#define BLE_STATE_UUID   "b7e10004-5a1e-4c2b-9f00-6279746c6e67"

bool bleBegin();
void blePoll();          // main loop: run queued commands, push state changes
bool bleConnected();
bool bleRecentlyUsed(uint32_t ms);   // connected and sent a command within ms
void bleAnnounceSleep();
void bleShutdown();
void bleEvent(const char* re, const char* json);  // push a message to the phone, if one is connected
