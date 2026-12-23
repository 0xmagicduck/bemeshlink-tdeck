# Stamps the firmware version (from VERSION) and git revision into the build.
import subprocess
Import("env")  # noqa: F821
root = env.subst("$PROJECT_DIR")  # noqa: F821
version = open(f"{root}/VERSION").read().strip()
try:
    rev = subprocess.check_output(["git", "-C", root, "rev-parse", "--short", "HEAD"], text=True).strip()
except Exception:
    rev = "dev"
# The public binary must not carry the builder's paths (user name): rewrite them in __FILE__ and asserts.
for var, alias in (("$PROJECT_DIR", "."), ("$PROJECT_CORE_DIR", "pio")):
    env.Append(CCFLAGS=[f"-ffile-prefix-map={env.subst(var)}={alias}"])  # noqa: F821
env.Append(CPPDEFINES=[("BML_VERSION", f'\\"{version}\\"'), ("BML_GIT_REV", f'\\"{rev}\\"')])  # noqa: F821
