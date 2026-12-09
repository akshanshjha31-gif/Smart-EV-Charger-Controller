# PlatformIO extra script (see platformio.ini): link options matching the CMake build.
import os

Import("env")  # noqa: F821  (provided by PlatformIO/SCons)

# Relative path: the project folder name contains spaces, which would split -Map=<abs path>.
_map = os.path.relpath(env.subst("$BUILD_DIR"), env.subst("$PROJECT_DIR")).replace("\\", "/")  # noqa: F821

env.Append(  # noqa: F821
    LINKFLAGS=[
        "-mfloat-abi=soft",
        "--specs=nano.specs",
        "--specs=nosys.specs",
        "-Wl,--print-memory-usage",
        "-Wl,-Map=%s/firmware.map,--cref" % _map,
    ]
)
# The app never uses C++; drop libstdc++ from the bare-metal default library list.
env.Replace(LIBS=[lib for lib in env.get("LIBS", []) if lib != "stdc++"])  # noqa: F821
