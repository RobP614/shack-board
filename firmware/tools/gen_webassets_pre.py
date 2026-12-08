"""PlatformIO pre: script: embed firmware/data/ into src/hal/webassets_gen.* before every ESP32 build
(writes only when the output changes, and verifies the embedded bytes against data/)."""
import os
import subprocess
import sys

Import("env")  # noqa: F821

script = os.path.join(env.subst("$PROJECT_DIR"), "tools", "gen_webassets.py")  # noqa: F821
subprocess.check_call([sys.executable, script])
