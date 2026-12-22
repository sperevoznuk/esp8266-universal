#!/usr/bin/env bash
# Сборка прошивки и выпуск релиза.
# Политика: в репозитории (firmware/) остаётся ТОЛЬКО последний бинарник,
# все версии публикуются в GitHub Releases.
#
# Требования: platformio (pio), git, python3.
# Для автоматического создания GitHub Release — gh CLI (авторизованный);
# без него скрипт создаст тег и подскажет ссылку для релиза вручную.
#
# Использование:
#   tools/release.sh            # собрать, заменить firmware/, коммит/пуш, тег, релиз
#   tools/release.sh --no-push  # только собрать и обновить firmware/ (без git/релиза)
set -euo pipefail

cd "$(dirname "$0")/.."

NO_PUSH=0
[[ "${1:-}" == "--no-push" ]] && NO_PUSH=1

echo "==> Сборка (pio run)"
pio run

BIN=".pio/build/esp8266/firmware.bin"
[[ -f "$BIN" ]] || { echo "ОШИБКА: нет $BIN"; exit 1; }

# Версия из src/config.h
FW_VER=$(sed -n 's/^#define[[:space:]]\+FW_VERSION[[:space:]]\+"\(.*\)"/\1/p' src/config.h | head -1)
[[ -n "$FW_VER" ]] || { echo "ОШИБКА: FW_VERSION не найдена в src/config.h"; exit 1; }

# Сырая метка сборки из бинарника: "BUILD:Mmm dd yyyy HH:MM:SS" (FW_BUILD_STAMP)
STAMP=$(grep -aoE 'BUILD:(Jan|Feb|Mar|Apr|May|Jun|Jul|Aug|Sep|Oct|Nov|Dec) [ 0-9][0-9] [0-9]{4} [0-9]{2}:[0-9]{2}:[0-9]{2}' "$BIN" | head -1)
[[ -n "$STAMP" ]] || { echo "ОШИБКА: не найдена метка сборки (BUILD:...) в $BIN"; exit 1; }

# "BUILD:Dec 22 2026 03:11:57" -> "20261222-0311"
BUILD_TAG=$(python3 - "$STAMP" <<'PY'
import sys
s = sys.argv[1]
if s.startswith("BUILD:"):
    s = s[6:]
months = ["Jan","Feb","Mar","Apr","May","Jun","Jul","Aug","Sep","Oct","Nov","Dec"]
m = months.index(s[0:3]) + 1
day = int(s[4:6])
year = s[7:11]
t = s[12:]
print(f"{year}{m:02d}{day:02d}-{t[0:2]}{t[3:5]}")
PY
)

FILE_NAME="esp8266-universal_${FW_VER}-${BUILD_TAG}.bin"
RELEASE_TAG="v${FW_VER}-${BUILD_TAG}"
echo "==> Версия: $FW_VER, сборка: $BUILD_TAG"

# В firmware/ оставляем только последний бинарник
mkdir -p firmware
find firmware -maxdepth 1 -name '*.bin' ! -name "$FILE_NAME" -print -delete
cp "$BIN" "firmware/$FILE_NAME"
echo "==> firmware/$FILE_NAME"

if [[ $NO_PUSH -eq 1 ]]; then
    echo "Готово (без git/релиза): firmware/$FILE_NAME"
    exit 0
fi

echo "==> Коммит и пуш"
git add -A firmware
if git diff --cached --quiet; then
    echo "Нет изменений в firmware/ для коммита"
else
    git commit -m "release: прошивка $FW_VER (сборка $BUILD_TAG)"
fi
git push origin master

echo "==> Тег $RELEASE_TAG"
if git rev-parse -q --verify "refs/tags/$RELEASE_TAG" >/dev/null; then
    echo "Тег уже существует: $RELEASE_TAG"
else
    git tag -a "$RELEASE_TAG" -m "Прошивка $FW_VER (сборка $BUILD_TAG)"
fi
git push origin "$RELEASE_TAG"

if command -v gh >/dev/null 2>&1; then
    echo "==> GitHub Release $RELEASE_TAG"
    gh release create "$RELEASE_TAG" "firmware/$FILE_NAME" \
        --title "Прошивка $FW_VER (сборка $BUILD_TAG)" \
        --notes "Собранная прошивка: \`$FILE_NAME\`. Прошивка через веб-интерфейс (вкладка «Прошивка») или \`esptool.py\`."
else
    echo "gh CLI не найден — создайте релиз вручную:"
    echo "  https://github.com/sperevoznuk/esp8266-universal/releases/new?tag=$RELEASE_TAG"
    echo "  прикрепите файл: firmware/$FILE_NAME"
fi
