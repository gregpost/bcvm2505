```bash
#!/bin/bash
# autodeploy.sh - Watch sources, rebuild on change, deploy and run on target

AUTODEPLOY_VERSION="1.4.0"
echo "autodeploy v$AUTODEPLOY_VERSION"

WATCH_EXTENSIONS=(
    "c"
    "cpp"cat 
    "h"
    "hpp"
    "py"
    "rs"
)
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
echo "[$(date)] autodeploy v$AUTODEPLOY_VERSION started"
echo "[$(date)] Watching dirs:"
WATCH_DIRS=(
    "$SCRIPT_DIR/cpp_system/bcvm/timecode_processor"
    "$SCRIPT_DIR/cpp_system/bcvm/timecode_tftp_receiver"
    "$SCRIPT_DIR/cpp_system/bcvm/timecode_udp_receiver"
    "$SCRIPT_DIR/cpp_system/bcvm/yals_reader"
    "$SCRIPT_DIR/cpp_system/drivers/yav"
    "$SCRIPT_DIR/cpp_system/drivers/yav2"
)
for d in "${WATCH_DIRS[@]}"; do
    echo "  $d"
done
TARGET_IP="192.168.17.246"
TARGET_USER="root"
TARGET_DIR="/home"
DEBOUNCE_SEC=1

deploy_one() {
    local src_file="$1"
    local src_dir="$(dirname "$src_file")"
    local util="$(basename "$src_dir")"
    local binary="${util}-$(git rev-parse --short HEAD 2>/dev/null || echo "unknown")"

    cd "$src_dir" || { echo "Ошибка: не могу зайти в $src_dir"; return 1; }
    gcc -o "$binary" "$(basename "$src_file")" -Wall || { echo "Ошибка сборки $util"; return 1; }

    local local_md5=$(md5sum "$binary" | cut -d' ' -f1)
    local remote_md5=$(ssh "$TARGET_USER@$TARGET_IP" "md5sum $TARGET_DIR/$binary 2>/dev/null" | cut -d' ' -f1)

    if [ "$local_md5" = "$remote_md5" ]; then
        echo "$util: версия не изменилась, пропускаю"
        return 0
    fi

    scp -o StrictHostKeyChecking=no "$binary" "$TARGET_USER@$TARGET_IP:$TARGET_DIR/"
    ssh "$TARGET_USER@$TARGET_IP" "chmod +x $TARGET_DIR/$binary && $TARGET_DIR/$binary" &
    echo "Готово: $binary"
}

cd "$script_dir" || { echo "ошибка: не могу зайти в $script_dir"; exit 1; }

while true; do
    for dir in "${WATCH_DIRS[@]}"; do
        find "$dir" -type f \( -name "*.c" -o -name "*.cpp" -o -name "*.h" -o -name "*.hpp" -o -name "*.sh" -o -name "*.py" -o -name "*.rs" \) -newermt "${DEBOUNCE_SEC} seconds ago" 2>/dev/null | while IFS= read -r file; do
            echo "[$(date)] Changed: $file"
            deploy_one "$file"
        done
    done
    sleep "$DEBOUNCE_SEC"
done
```