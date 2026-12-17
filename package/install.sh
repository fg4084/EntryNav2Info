#!/system/bin/sh
# En2Info installer. Run as root on the head unit:
#   cd /tmp/en2info-car-zh && sh install.sh
# The root filesystem is remounted read-write for the copy and returned to
# read-only afterwards. A head-unit reboot is required to load the HMI plugin.
set -u

HERE=$(cd "$(dirname "$0")" && pwd)

if [ "$(id -u)" != "0" ]; then
    echo "En2Info: please run as root."
    exit 1
fi

if [ ! -d "$HERE/opt/en2info" ] || [ ! -d "$HERE/opt/hmi/data/ro/Plugins/En2Info" ]; then
    echo "En2Info: package is incomplete (opt/ not found next to install.sh)."
    exit 1
fi

echo "En2Info: remounting / read-write"
if ! mount -o remount,rw /; then
    if ! mount | grep ' on / ' | grep -q '(rw,'; then
        echo "En2Info: failed to make / read-write."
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
    echo "En2Info: copy failed. / left read-write."
    exit 1
fi

chmod 755 /opt/en2info/en2-hud
chmod 644 /opt/en2info/bg_zh.bgra /opt/en2info/bg_en.bgra \
    /opt/en2info/en2-cn.ttf /opt/en2info/en2-num.ttf /opt/en2info/lang
chmod 755 /opt/hmi/data/ro/Plugins/En2Info/libEn2Info.so
chmod 644 /opt/hmi/data/ro/Plugins/En2Info/En2Info.manifest \
    /opt/hmi/data/ro/Plugins/En2Info/En2Info.xml \
    /opt/hmi/data/ro/Plugins/En2Info/En2Info_ALL_Texts.zip \
    /opt/hmi/data/ro/Plugins/En2Info/En2Info_ALL_Images.zip

sync
mount -o remount,ro / || echo "En2Info: warning: could not remount / read-only."

echo "En2Info installed. Restart the head unit, then open EN2 INFO in the iDrive menu."
