"""PlatformIO pre: script: regenerate src/core/schema_gen.* from firmware/webdev/schema.json before every build
(writes only when the output changes, so it never forces a rebuild by itself)."""
import os
import subprocess
import sys

Import("env")  # noqa: F821

script = os.path.join(env.subst("$PROJECT_DIR"), "tools", "gen_schema.py")  # noqa: F821
subprocess.check_call([sys.executable, script])
