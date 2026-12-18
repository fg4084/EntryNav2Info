EntryNav2Info head-unit package (English UI by default)
=======================================================
Target: BMW EntryNav2 / EntryEvo (iDrive ID5, 1280x480)
Contents: EntryNav2Info HMI plugin + full-screen HUD + EVA Orange Red /
Fighter Green themes + Chinese/English fonts and backgrounds + licenses

Install (requires root SSH on the head unit):
1. Copy this whole directory to the head unit, e.g. /tmp/EntryNav2Info-car-en.
2. Log in as root and run:
     cd /tmp/EntryNav2Info-car-en
     sh install.sh
3. Restart the head unit (HMI).
4. In the iDrive Media menu open EN2 INFO and select Start Info HUD.

Notes:
- The HMI menu text stays English; the HUD page defaults to English in this
  package. Chinese is always included as well. /opt/en2info/lang (zh or en)
  is the initial default; runtime choices live in settings.txt. You can test
  manually with:
    /opt/en2info/en2-hud --lang zh
- The in-car menu entry and internal paths use the shorter names EN2 INFO
  and /opt/en2info.
- The installer remounts / read-write for the copy and returns it to
  read-only afterwards.
- No original HMI binaries, vehicle coding, or CarPlay files are modified.
- The HMI plugin keeps the ignition-cycle peak records even while the HUD is
  closed; they reset when the next ignition cycle starts.
- While the HUD is shown, a volume key or audio knob press temporarily dims
  the HUD (or briefly hides it if opacity is refused) so the original iDrive
  volume bar underneath is visible. No custom volume bar is drawn.

Theme and language (OPTION):
With the HUD displayed, press OPTION on the iDrive controller. The HUD exits
so the native OPTION menu can be used. Open "HUD settings":
  - Theme: toggles EVA Orange Red / Fighter Green
  - Language: toggles Chinese / English
Press BACK to return to EN2 INFO, then Start Info HUD again. The settings are
stored in /var/local/data/EntryNav2Info/settings.txt. The HMI settings page
labels are English (ASCII text DB); the HUD page switches language.
If the OPTION menu does not appear, exit the HUD with BACK, open EN2 INFO,
press OPTION and open HUD settings before selecting Start Info HUD.

Uninstall:
  cd /tmp/EntryNav2Info-car-en
  sh uninstall.sh
then restart the head unit.

See the GitHub README for the full description, architecture and known
limitations.

License: MIT for the original EntryNav2Info code (see LICENSE). The bundled fonts
keep their own licenses (see licenses/).
