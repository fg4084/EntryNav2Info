#!/usr/bin/env python3
"""Generate En2Info plugin descriptor, text DB and image DB."""
import os
import zipfile
from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))

XML = """<?xml version="1.0" encoding="UTF-8"?>
<pluginApps>
  <pluginApp applicationType="Custom" applicationWeight="201" entryButtonFocusID="32755" insertAfterFocusID="2270" insertStateID="20" text="EN2 INFO">
    <comment/>
    <entryButton action="2" id="1" model="3" imageModel="4">
      <properties/>
    </entryButton>
    <actions>
      <raAction id="2"/>
      <hmiAction id="7" target="12"/>
      <raAction id="21"/>
      <raAction id="22"/>
      <raAction id="41"/>
      <raAction id="42"/>
    </actions>
    <models>
      <textIdModel id="3" textId="1"><synonyms/></textIdModel>
      <textIdModel id="31" textId="10"><synonyms/></textIdModel>
      <textIdModel id="32" textId="11"><synonyms/></textIdModel>
      <imageIdModel id="4" imageId="57001"/>
      <textIdModel id="70" textId="20"><synonyms/></textIdModel>
      <textIdModel id="71" textId="21"><synonyms/></textIdModel>
      <textIdModel id="72" textId="30"><synonyms/></textIdModel>
      <textIdModel id="73" textId="32"><synonyms/></textIdModel>
    </models>
    <events>
      <focusEvent id="51" target="10"/>
    </events>
    <hmiStates>
      <hmiState id="10" text="EN2 INFO" textModel="3">
        <optionComponents>
          <button action="7" id="80" model="70" text="HUD settings"/>
        </optionComponents>
        <components>
          <button action="21" id="61" model="31" text="Start Info HUD"/>
          <button action="22" id="62" model="32" text="Stop Info HUD"/>
        </components>
      </hmiState>
      <hmiState id="12" parentId="10" text="HUD settings" textModel="71">
        <components>
          <button action="41" id="81" model="72" text="Theme: Orange Red"/>
          <button action="42" id="82" model="73" text="Language: Chinese"/>
        </components>
      </hmiState>
    </hmiStates>
  </pluginApp>
</pluginApps>
"""

MANIFEST = """<?xml version="1.0" encoding="utf-8"?>
<plugin>
\t<name>En2Info</name>
\t<type>App</type>
\t<file>{pluginDir}/En2Info</file>
\t<config>
\t\t<autoStart>yes</autoStart>
\t\t<dependencies>
\t\t\t<pluginAppConnector>
\t\t\t\t<type>Etch</type>
\t\t\t\t<id>213</id>
\t\t\t\t<asyncCallbacks>yes</asyncCallbacks>
\t\t\t</pluginAppConnector>
\t\t</dependencies>
\t\t<parameters>
\t\t\t<DescFile>{pluginDir}/En2Info.xml</DescFile>
\t\t\t<TextDBFile>{pluginDir}/En2Info_ALL_Texts.zip</TextDBFile>
\t\t\t<ImageDBFile>{pluginDir}/En2Info_ALL_Images.zip</ImageDBFile>
\t\t</parameters>
\t</config>
</plugin>
"""

LANGS = ["de", "en-UK", "en-US", "es-ES", "es-US", "fr-FR", "fr-CA", "it", "pt", "ru", "pl"]
LANG_NAMES = {
    "de": "Deutsch", "en-UK": "English (UK)", "en-US": "English (US)", "es-ES": "Espanol",
    "es-US": "Espanol (US)", "fr-FR": "Francais", "fr-CA": "Francais (CA)", "it": "Italiano",
    "pt": "Portugues", "ru": "Russian", "pl": "Polski",
}
TEXTS = {
    "1": "EN2 INFO",
    "10": "Start Info HUD",
    "11": "Stop Info HUD",
    "20": "HUD settings",
    "21": "HUD settings",
    "30": "Theme: Orange Red",
    "31": "Theme: Fighter Green",
    "32": "Language: Chinese",
    "33": "Language: English",
}


def make_icon():
    w, h = 63, 54
    im = Image.new("RGB", (w, h), (5, 7, 16))
    d = ImageDraw.Draw(im)
    d.rectangle([0, 0, w - 1, h - 1], outline=(58, 22, 20))
    for i in range(3):
        x = 7 + i * 9
        d.polygon([(x, 18), (x + 6, 6), (x + 12, 6), (x + 6, 18)],
                  fill=[(255, 74, 26), (255, 122, 0), (255, 178, 74)][i])
    font = ImageFont.truetype("/usr/share/fonts/truetype/dejavu/DejaVuSansCondensed-Bold.ttf", 22)
    d.text((8, 22), "EN2", font=font, fill=(255, 74, 26))
    im.save(os.path.join(HERE, "57001.png"))


def main():
    make_icon()
    with open(os.path.join(HERE, "En2Info.manifest"), "w") as f:
        f.write(MANIFEST)
    with open(os.path.join(HERE, "En2Info.xml"), "w") as f:
        f.write(XML)
    with zipfile.ZipFile(os.path.join(HERE, "En2Info_ALL_Texts.zip"), "w", zipfile.ZIP_DEFLATED) as z:
        for lang in LANGS:
            body = "100000=%s\n" % LANG_NAMES[lang]
            for k, v in TEXTS.items():
                body += "%s=%s\n" % (k, v)
            z.writestr(lang + ".txt", body.encode("ascii"))
    with zipfile.ZipFile(os.path.join(HERE, "En2Info_ALL_Images.zip"), "w", zipfile.ZIP_DEFLATED) as z:
        z.write(os.path.join(HERE, "57001.png"), "57001.png")
    print("plugin assets generated")


if __name__ == "__main__":
    main()
