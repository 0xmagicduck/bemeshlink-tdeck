# Stamps the firmware version (from VERSION) and git revision into the build.
import subprocess
Import("env")  # noqa: F821
root = env.subst("$PROJECT_DIR")  # noqa: F821
version = open(f"{root}/VERSION").read().strip()
try:
    rev = subprocess.check_output(["git", "-C", root, "rev-parse", "--short", "HEAD"], text=True).strip()
except Exception:
    rev = "dev"
env.Append(CPPDEFINES=[("BML_VERSION", f'\\"{version}\\"'), ("BML_GIT_REV", f'\\"{rev}\\"')])  # noqa: F821
