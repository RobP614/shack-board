#include "json_alloc.h"

static ArduinoJson::Allocator *gAlloc = nullptr;

ArduinoJson::Allocator *jsonAllocator() { return gAlloc ? gAlloc : ArduinoJson::detail::DefaultAllocator::instance(); }

void setJsonAllocator(ArduinoJson::Allocator *a) { gAlloc = a; }
