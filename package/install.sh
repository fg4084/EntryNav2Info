#!/system/bin/sh
# EntryNav2Info installer. Run as root on the head unit:
#   cd /tmp/EntryNav2Info-car-zh && sh install.sh
# The root filesystem is remounted read-write for the copy and returned to
# read-only afterwards. A head-unit reboot is required to load the HMI plugin.
set -u

HERE=$(cd "$(dirname "$0")" && pwd)

if [ "$(id -u)" != "0" ]; then
    echo "EntryNav2Info: please run as root."
    exit 1
fi

if [ ! -d "$HERE/opt/en2info" ] || [ ! -d "$HERE/opt/hmi/data/ro/Plugins/En2Info" ]; then
    echo "EntryNav2Info: package is incomplete (opt/ not found next to install.sh)."
    exit 1
fi

echo "EntryNav2Info: remounting / read-write"
if ! mount -o remount,rw /; then
    if ! mount | grep ' on / ' | grep -q '(rw,'; then
        echo "EntryNav2Info: failed to make / read-write."
        exit 1
    fi
fi

LIST=/tmp/en2info-install.$$
find "$HERE/opt" -type f > "$LIST" 2>/dev/null
FAIL=0
while IFS= read -r src; do
    rel=${src#"$HERE/opt/"}
    dst="/opt/$rel"
    mkdir -p "$(dirname "$dst")" || { FAIL=1; break; }
    cp "$src" "$dst.en2tmp" && mv "$dst.en2tmp" "$dst" || { FAIL=1; break; }
done < "$LIST"
rm -f "$LIST"

if [ "$FAIL" != "0" ]; then
    echo "EntryNav2Info: copy failed. / left read-write."
    exit 1
fi

chmod 755 /opt/en2info/en2-hud
chmod 644 /opt/en2info/bg_orange_zh.bgra /opt/en2info/bg_orange_en.bgra \
    /opt/en2info/bg_green_zh.bgra /opt/en2info/bg_green_en.bgra \
    /opt/en2info/en2-cn.ttf /opt/en2info/en2-num.ttf /opt/en2info/lang
chmod 755 /opt/hmi/data/ro/Plugins/En2Info/libEn2Info.so
chmod 644 /opt/hmi/data/ro/Plugins/En2Info/En2Info.manifest \
    /opt/hmi/data/ro/Plugins/En2Info/En2Info.xml \
    /opt/hmi/data/ro/Plugins/En2Info/En2Info_ALL_Texts.zip \
    /opt/hmi/data/ro/Plugins/En2Info/En2Info_ALL_Images.zip

# First install only: seed the persistent settings from the package language
# default. Existing theme/language choices are preserved on upgrades.
SETTINGS_DIR=/var/local/data/EntryNav2Info
SETTINGS_FILE=$SETTINGS_DIR/settings.txt
mkdir -p "$SETTINGS_DIR" 2>/dev/null
if [ ! -f "$SETTINGS_FILE" ]; then
    LANG_CODE=$(cat /opt/en2info/lang 2>/dev/null)
    [ "$LANG_CODE" = "en" ] || LANG_CODE=zh
    printf 'theme=orange\nlang=%s\n' "$LANG_CODE" > "$SETTINGS_FILE"
    chmod 644 "$SETTINGS_FILE" 2>/dev/null
fi

sync
mount -o remount,ro / || echo "EntryNav2Info: warning: could not remount / read-only."

echo "EntryNav2Info installed. Restart the head unit, then open EN2 INFO in the iDrive menu."
