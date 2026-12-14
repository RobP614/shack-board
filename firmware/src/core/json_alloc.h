#pragma once
// The allocator every JsonDocument in src/core uses. The board points it at PSRAM (hal/memory.cpp) so settings,
// feed replies and API documents stay out of the internal RAM that TLS and WiFi need; the native tests and the
// simulator keep ArduinoJson's default (malloc). Set it before anything constructs a JsonDocument (main.cpp does it
// right before it constructs the App, during static initialisation): a document keeps the allocator it was built with.
#include <ArduinoJson.h>

ArduinoJson::Allocator *jsonAllocator();
void setJsonAllocator(ArduinoJson::Allocator *a);   // nullptr = ArduinoJson's default
