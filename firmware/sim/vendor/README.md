Vendored single-header libraries for the Mac simulator (not used by the firmware build):

- `httplib.h`: cpp-httplib v0.18.3, MIT License, https://github.com/yhirose/cpp-httplib
- `ArduinoJson-v7.4.2.h`: ArduinoJson 7.4.2 single-header release, MIT License, https://arduinojson.org
  (`ArduinoJson.h` is a one-line shim so the core's `#include <ArduinoJson.h>` resolves here.)
