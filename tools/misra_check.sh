#!/usr/bin/env bash
# misra_check.sh - Kiem tra MISRA C:2012 thong nhat cho ca nhom (cppcheck + addon misra)
# Dung:  tools/misra_check.sh                 -> quet ma cua moi dich vu
#        tools/misra_check.sh file1.c file2.c -> quet file chi dinh
# Ngoai le da duyet: tools/misra_suppressions.txt (giai thich trong docs/MISRA_C.md)
# Thoat 0 khi khong con vi pham nao NGOAI danh sach ngoai le.
set -uo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
CPPCHECK="${CPPCHECK:-cppcheck}"
command -v "$CPPCHECK" >/dev/null || { echo "Chua cai cppcheck: sudo apt install cppcheck"; exit 2; }

if [[ $# -gt 0 ]]; then
    FILES=("$@")
else
    # Ma cua nhom; bo qua thu vien ngoai (DEV-01) va ma kiem thu
    mapfile -t FILES < <(find "$ROOT"/{common,sensor_service,display_service,ai_service,web_service,ota_agent}/src \
        -name '*.c' ! -name 'cJSON.c' ! -name 'mongoose.c' 2>/dev/null | sort)
fi

INCS=()
for d in "$ROOT"/common/include "$ROOT"/common/src "$ROOT"/*/include "$ROOT"/web_service/src; do
    [[ -d "$d" ]] && INCS+=("-I$d")
done

BUILD_DIR="$(mktemp -d)"
trap 'rm -rf "$BUILD_DIR"' EXIT

OUT=$("$CPPCHECK" --addon=misra --enable=style,warning,portability --std=c11 --library=posix \
      --cppcheck-build-dir="$BUILD_DIR" -q -D__GNUC__ -DCLOCK_MONOTONIC=1 "${INCS[@]}" \
      ${EXTRA_INC:-} \
      --suppress=missingIncludeSystem \
      --suppress='*:*mongoose.h' --suppress='*:*cJSON.h' \
      --suppress='*:*mosquitto.h' --suppress='*:*sqlite3.h' \
      --suppressions-list="$ROOT/tools/misra_suppressions.txt" \
      --template='{file}:{line}: [{id}] {message}' \
      "${FILES[@]}" 2>&1)

N=$(printf '%s\n' "$OUT" | grep -c '\[' || true)
echo "MISRA C:2012 - so file: ${#FILES[@]}"
printf '%s\n' "$OUT" | grep '\[' | sed "s|$ROOT/||"
if [[ "$N" -eq 0 ]]; then
    echo "KET QUA: 0 vi pham ngoai danh sach ngoai le da duyet."
    exit 0
fi
echo "KET QUA: $N vi pham can sua hoac xin ngoai le."
exit 1
