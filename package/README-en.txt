EntryNav2Info head-unit package (English UI by default)
=======================================================
Target: BMW EntryNav2 / EntryEvo (iDrive ID5, 1280x480)
Contents: EntryNav2Info HMI plugin + full-screen HUD + Chinese/English fonts and
backgrounds + licenses

Install (requires root SSH on the head unit):
1. Copy this whole directory to the head unit, e.g. /tmp/EntryNav2Info-car-en.
2. Log in as root and run:
     cd /tmp/EntryNav2Info-car-en
     sh install.sh
3. Restart the head unit (HMI).
4. In the iDrive Media menu open EN2 INFO and select Start Info HUD.

Notes:
- The HMI menu text stays English; the HUD page defaults to English in this
  package. Chinese is always included as well. The default language is in
  /opt/en2info/lang (zh or en). You can test manually with:
    /opt/en2info/en2-hud --lang zh
- The in-car menu entry and internal paths remain EN2 INFO and /opt/en2info
  for compatibility with existing installations.
- The installer remounts / read-write for the copy and returns it to
  read-only afterwards.
- No original HMI binaries, vehicle coding, or CarPlay files are modified.

Uninstall:
  cd /tmp/EntryNav2Info-car-en
  sh uninstall.sh
then restart the head unit.

See the GitHub README for the full description, architecture and known
limitations.

License: MIT for the original EntryNav2Info code (see LICENSE). The bundled fonts
keep their own licenses (see licenses/).
