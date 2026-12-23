ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
UE="${UE_ROOT:-/Users/Shared/Epic Games/UE_5.9}"
EDITOR="$UE/Engine/Binaries/Mac/UnrealEditor.app/Contents/MacOS/UnrealEditor"
[ -x "$EDITOR" ] || EDITOR="$UE/Engine/Binaries/Mac/UnrealEditor"
