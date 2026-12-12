"""PlatformIO source-only build hook. It never opens a physical port."""
Import("env")
from pathlib import Path
import os
import re

project = Path(env.subst("$PROJECT_DIR"))
source = os.environ.get("GFX_SOURCE_SHA", "unverified-local-build")
if not re.fullmatch(r"[A-Za-z0-9_.-]+", source):
    raise ValueError("unsafe source identity")
env.Append(CPPDEFINES=[("GFX_SOURCE_SHA", env.StringifyMacro(source))])
env.BuildSources(env.subst("$BUILD_DIR") + "/fabric", str((project / "../../../fabric/src").resolve()),
                 src_filter=["+<codec.c>", "+<bank.c>"])
env.BuildSources(env.subst("$BUILD_DIR") + "/memory", str((project / "../../memory").resolve()),
                 src_filter=["+<gfx_flash_bank.c>"])
