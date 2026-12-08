#pragma once
// WSJT-X UDP listener (ARCHITECTURE section 9). AsyncUDP receives on its own task; the callback only copies each
// datagram (at most WSJTX_MAX_PACKET bytes; bigger ones are counted and dropped) into a FreeRTOS queue. The loop task
// drains the queue and hands each datagram to core (App::wsjtxPacket) under the data lock: no parsing in the
// callback. Multicast (wsjtx.addr, default 224.0.0.1) is joined on the station interface; unicast mode listens on the
// board's own address. Both on wsjtx.port. The listener is (re)started when WiFi (re)connects, which re-joins the
// group, and when the WSJT-X settings change.
#include <stddef.h>

#include <string>

#include "core/app.h"

void wsjtxUdpBegin();
void wsjtxUdpLoop(App &app);          // every loop(): start / restart / stop the listener, drain up to 16 datagrams
std::string wsjtxUdpListen();         // "224.0.0.1:2237", "unicast :2237", "" = not listening
void wsjtxUdpDescribe(char *out, size_t n);   // one line for the serial status
