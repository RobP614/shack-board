"""PlatformIO pre: script. Sets the firmware version (and the optional deliberately-bad flag).
Copied from the Bills Board (BB_ -> SB_).

  SB_VERSION=0.2.0-beta.1   -> -DFW_VERSION=\"0.2.0-beta.1\"   (CI sets it from the git tag)
  (unset)                   -> LOCAL_VERSION below
  SB_FAIL_VALIDATION=1      -> -DSB_FAIL_VALIDATION=1: the image never marks itself valid, so the
                               bootloader/app rolls back (proves rollback works; CI sets it only for
                               tags containing "-bad").

Keep LOCAL_VERSION in step with the last release when cutting one.
"""
import os
import re

Import("env")  # noqa: F821  (provided by PlatformIO/SCons)

LOCAL_VERSION = "0.1.0"
SEMVER = re.compile(
    r"^(0|[1-9]\d*)\.(0|[1-9]\d*)\.(0|[1-9]\d*)(-[0-9A-Za-z-]+(\.[0-9A-Za-z-]+)*)?(\+[0-9A-Za-z.-]+)?$")

version = os.environ.get("SB_VERSION", "").strip() or LOCAL_VERSION
if not SEMVER.match(version):
    raise SystemExit("SB_VERSION %r is not valid semver (e.g. 1.2.3 or 1.2.3-beta.1)" % version)

defines = [("FW_VERSION", env.StringifyMacro(version))]  # noqa: F821
if os.environ.get("SB_FAIL_VALIDATION", "") == "1":
    defines.append(("SB_FAIL_VALIDATION", "1"))
    print("version.py: SB_FAIL_VALIDATION=1 -> this image will NEVER validate itself (rollback test build)")
env.Append(CPPDEFINES=defines)  # noqa: F821
print("version.py: FW_VERSION=%s" % version)
