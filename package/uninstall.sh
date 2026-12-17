#!/system/bin/sh
# Remove En2Info from the head unit. Run as root, then restart the head unit.
set -u

if [ "$(id -u)" != "0" ]; then
    echo "En2Info: please run as root."
    exit 1
fi

if ! mount -o remount,rw /; then
    if ! mount | grep ' on / ' | grep -q '(rw,'; then
        echo "En2Info: failed to make / read-write."
        exit 1
    fi
fi
rm -rf /opt/hmi/data/ro/Plugins/En2Info
rm -rf /opt/en2info
sync
mount -o remount,ro / || echo "En2Info: warning: could not remount / read-only."
echo "En2Info removed. Restart the head unit."
