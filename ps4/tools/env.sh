# Source this inside a subshell: it points the PS4 tools at the downloaded toolchain.
#   (. ps4/tools/env.sh && make)
# LD_LIBRARY_PATH adds OpenSSL 1.1 only for the PS4 packaging tool; do not source this in your normal shell.
HT_CACHE="${HOPTUNES_PS4_CACHE:-$HOME/.cache/hoptunes-ps4}"
export HT_CACHE
export OO_PS4_TOOLCHAIN="$HT_CACHE/toolchain/OpenOrbis/PS4Toolchain"
export LD_LIBRARY_PATH="$HT_CACHE/ssl11/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
export DOTNET_SYSTEM_GLOBALIZATION_INVARIANT=1
export PATH="$OO_PS4_TOOLCHAIN/bin/linux:$PATH"
