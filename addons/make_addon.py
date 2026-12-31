#!/usr/bin/env python3
"""Makes an add-on zip for the installer's Google services choice.

An add-on is an ext4 image laid over the system by pc-init (overlayfs, from lineage/addons/*.img). It
mirrors the Android root: files it adds, and whiteouts (character devices 0:0) that hide what the
system has at a path. The public build has microG; the google, google-apps and none add-ons hide it:

  make_addon.py google --from DIR -o google.zip   Google Play services, Services Framework, Play
                                                  Store and ConfigUpdater taken from DIR, the product/
                                                  and system_ext/ folders of an Android 17 x86_64
                                                  Google image (yours: Google's apps may not be
                                                  redistributed)
  make_addon.py none -o none.zip                  no Google services at all
  make_addon.py google-apps --from DIR --version V [--build B] -o google-apps.zip
                                                  the add-on every ISO's owner can add on top of the microG
                                                  edition: everything the Google apps edition has
                                                  (Chrome, Google services, the Googlebook's apps, their
                                                  permission files; see google_apps_entries)
  make_addon.py webview --from DIR --version V -o webview.zip
                                                  Google's Android System WebView alone, for the microG
                                                  edition (microG stays; see webview_entries). V is the
                                                  APK's versionName
  make_addon.py gemini --from DIR --version V -o gemini.zip
                                                  Gemini and Magic Pointer, as on a Googlebook, over the
                                                  google-apps add-on (see gemini_entries). DIR is a folder
                                                  with the Googlebook image's paths, kept on the build
                                                  machine only (vendor/pc-gemini-local): never in git

The zip holds addon.img and addon.json (what the installer shows and checks).
"""

import argparse
import json
import shutil
import subprocess
import tempfile
import xml.etree.ElementTree as ET
import zipfile
from pathlib import Path
from xml.sax.saxutils import quoteattr

ANDROID = 17
ARCH = "x86_64"
FORMAT = 1
LABEL = "u:object_r:system_file:s0"
DEVICE = Path(__file__).resolve().parent.parent

# What the public build's microG (vendor/partner_gms) puts in the system; Google's apps use the same
# package names (com.google.android.gms, com.android.vending, com.google.android.gsf).
MICROG_PATHS = [
    "system/product/priv-app/GmsCore",
    "system/product/priv-app/FakeStore",
    "system/product/app/GsfProxy",
    "system/product/etc/permissions/privapp-permissions-com.google.android.gms.xml",
    "system/product/etc/permissions/privapp-permissions-com.android.vending.xml",
    "system/product/etc/default-permissions/default-permissions-com.google.android.gms.xml",
    "system/product/etc/default-permissions/default-permissions-com.android.vending.xml",
    "system/product/etc/sysconfig/sysconfig-com.google.android.gms.xml",
    "system/product/etc/microg.xml",
]

# (path in the Google image, path in the add-on). GmsCore ships in the gmssystem APEX on Android 17;
# it downloads its dynamic modules itself.
# The Google apps edition browses with Google's Chrome for desktop, as a Googlebook does: our Chromium
# goes away so Chrome is the only browser and the default one.
CHROMIUM_PATHS = [
    "system/product/app/PcChromium",
]

# Google's desktop Camera (com.google.android.desktop.camera) is the camera app there, as on a Googlebook:
# Aperture and its lens launcher go away (#204). The microG edition keeps Aperture.
APERTURE_PATHS = [
    "system/product/app/Aperture",
    "system/product/app/ApertureLensLauncher",
]

# The microG edition's screen reader and speech engine (a11y/): the Google apps edition has TalkBack and
# Google's voice instead (#254).
A11Y_PATHS = [
    "system/product/app/PcBackTalk",
    "system/product/app/PcEspeak",
]

# Smart pointer (packages/apps/PcSmartPointer) stays in the Google apps edition for its area tool (Meta+Shift+S, #732).
# Its pointer is microG only: the Google apps edition has Google's Magic Pointer (Gemini add-on) on the same shake and
# Meta+G, and the app itself turns its pointer settings off there (Edition.kt reads config_defaultContextualSearchPackageName,
# which overlay-config-google.xml leaves to the Google app), so two pointers never answer one gesture.
# Quick Share for the microG edition (packages/apps/PcQuickShare): the Google apps edition has Google's own.
QUICKSHARE_PATHS = [
    "system/system_ext/app/PcQuickShare",
    "system/system_ext/etc/default-permissions/default-permissions-pcquickshare.xml",
    "system/system_ext/etc/sysconfig/preinstalled-packages-pcquickshare.xml",
]


def _same_path(*paths):
    """(path in the Google image, path in the add-on) of files the add-on keeps where the image has them."""
    return [(path, "system/" + path) for path in paths]


# The Googlebook's own apps the Google apps edition takes instead of ours (#204), each with the open apps it
# replaces, so there is one of each. The microG edition keeps the open ones. Every APK is one file (no splits),
# with x86_64 code where it has native code, no static library to match, and Google's signature (the Play
# Store updates them). Their runtime permissions are in default-permissions-google.xml and the Clock's
# privileged ones in privapp-permissions-google-p.xml, both below; Gboard's privileged ones are in
# privapp-permissions-pc-gboard.xml (EDITION_FILES).
GOOGLEBOOK_APPS = {
    "camera": {
        "files": _same_path("product/app/AL_Camera/AL_Camera.apk",
                            "product/etc/default-permissions/default-permissions-camera.xml"),
        "hidden": APERTURE_PATHS + ["system/product/overlay/ApertureFrameworksBaseOverlay.apk"],
    },
    # Text (com.google.android.desktop.texteditor).
    "text": {
        "files": _same_path("product/app/TextEditor/TextEditor.apk"),
        "hidden": ["system/product/app/PcTextEditor"],
    },
    # Calculator (com.google.android.calculator).
    "calculator": {
        "files": _same_path(
            "product/app/CalculatorGooglePrebuilt_85011599/CalculatorGooglePrebuilt_85011599.apk"),
        "hidden": ["system/product/app/ExactCalculator"],
    },
    # Clock (com.google.android.deskclock), privileged as on a Googlebook.
    "clock": {
        "files": _same_path(
            "product/priv-app/DesktopPrebuiltDeskClockGoogle_76042530/DesktopPrebuiltDeskClockGoogle_76042530.apk"),
        "hidden": ["system/product/app/DeskClock"],
    },
    # Calendar (com.google.android.calendar), with its own sync adapter.
    "calendar": {
        "files": _same_path("product/app/WorkspacePreloadsCalendar/WorkspacePreloadsCalendar.apk"),
        "hidden": ["system/product/app/Etar"],
    },
    # Photos (com.google.android.apps.photos) is the gallery there.
    "gallery": {
        "files": _same_path("product/app/Photos/Photos.apk"),
        "hidden": ["system/product/app/Glimpse", "system/product/overlay/GlimpseFrameworksBaseOverlay.apk"],
    },
    # Viewer (com.google.android.desktop.backpack.client) opens images, video, audio and PDF.
    "viewer": {
        "files": _same_path("product/app/Backpack/Backpack.apk"),
        "hidden": ["system/product/app/PcViewer", "system/product/app/Camelot"],
    },
    # Gboard (com.google.android.inputmethod.latin), privileged as on a Googlebook, for the AOSP keyboard (#468). With
    # LatinIME gone the input method service picks Gboard, the system keyboard marked default. On a system that ran
    # with LatinIME, Gboard keeps LatinIME's name and input method id (original-package): see
    # editions/privapp-permissions-pc-gboard.xml.
    "keyboard": {
        "files": _same_path(
            "product/priv-app/LatinIMEGoogleDesktopPrebuilt/LatinIMEGoogleDesktopPrebuilt.apk"),
        "hidden": ["system/product/app/LatinIME"],
    },
}

# The Googlebook's default handlers: Viewer for images, video, audio and PDF, Text for text files. Android
# applies them when a person is set up, PcPreferredApps (editions/) to the people set up before.
GOOGLEBOOK_DEFAULTS = _same_path("product/etc/preferred-apps/google-desktop.xml")

# Files of this tree that the Google apps edition adds: (path in the device tree, path in the add-on). edition.xml
# makes the system's overlay config merge the system's own list of the Google apps edition (edition-google.xml: Google's
# Viewer as the image editor and the quick viewer instead of PcViewer, TalkBack, editions/overlay-config.xml). It names
# no overlay itself. The add-on once carried the whole config.xml of the build it was made for, and over another build
# that file named an overlay the system did not have, which stopped zygote at every start (#687). No file here may
# replace one the system has, except edition.xml (SYSTEM_FILES_REPLACED).
EDITION_FILES = [
    ("editions/overlay-edition-google.xml", "system/system_ext/overlay/config/edition.xml"),
    ("editions/privapp-permissions-pc-deskclock.xml",
     "system/product/etc/permissions/privapp-permissions-pc-deskclock.xml"),
    ("editions/privapp-permissions-pc-gboard.xml",
     "system/product/etc/permissions/privapp-permissions-pc-gboard.xml"),
    # The Googlebook app features the system leaves to the add-on: Recorder's (#777).
    ("editions/pc-google-apps.xml", "system/product/etc/sysconfig/pc-google-apps.xml"),
]

# The only files of the system an add-on lays its own over, whatever build it was made for: their text in the add-on
# names nothing that changes from one build to the next. pc-init leaves out an installed add-on that replaces any other
# file of a system it was not made for (initrd/pc_init.c is_foreign_layer).
SYSTEM_FILES_REPLACED = ("system/system_ext/overlay/config/edition.xml",)

# Google's Android System WebView (com.google.android.webview, #584), as on a Googlebook: one APK with its x86_64
# libraries, signed by Google (the Play Store or the Aurora Store update it). The Googlebook's is the standalone
# WebView: it uses no static library, so it does not have to match Chrome's TrichromeLibrary. Every edition's framework
# names it as the first WebView provider (vendor/lineage config_webview_packages.xml), so once it is in the system it
# is the WebView, with or without Google Play services. AOSP's WebView stays in the system: Settings > Developer options
# > WebView implementation can still pick it, and it is the WebView again when this one goes.
WEBVIEW_FILES = _same_path("product/app/WebViewGoogle/WebViewGoogle.apk")

GOOGLE_FILES = [
    ("product/app/Chrome/Chrome.apk", "system/product/app/Chrome/Chrome.apk"),
    ("product/app/TrichromeLibrary/TrichromeLibrary.apk",
     "system/product/app/TrichromeLibrary/TrichromeLibrary.apk"),
    *WEBVIEW_FILES,
    *[file for app in GOOGLEBOOK_APPS.values() for file in app["files"]],
    *GOOGLEBOOK_DEFAULTS,
    # The screen reader and its voice, as on a Googlebook (#156).
    ("product/app/talkback/talkback.apk", "system/product/app/talkback/talkback.apk"),
    ("product/app/GoogleTTS/GoogleTTS.apk", "system/product/app/GoogleTTS/GoogleTTS.apk"),
    ("product/apex/com.google.android.gmssystem.prodvic.apex",
     "system/product/apex/com.google.android.gmssystem.apex"),
    ("system_ext/priv-app/GoogleServicesFramework/GoogleServicesFramework.apk",
     "system/system_ext/priv-app/GoogleServicesFramework/GoogleServicesFramework.apk"),
    ("product/priv-app/Phonesky/Phonesky.apk", "system/product/priv-app/Phonesky/Phonesky.apk"),
    ("product/priv-app/ConfigUpdater/ConfigUpdater.apk",
     "system/product/priv-app/ConfigUpdater/ConfigUpdater.apk"),
    # Digital Wellbeing (com.google.android.apps.wellbeing), privileged as on a Googlebook: its privileged
    # permissions are in privapp-permissions-google-p.xml below and wellbeing.xml declares its feature, as there.
    # The Google framework overlay (editions/PcGoogleViewerFrameworkOverlay) makes it the system wellbeing app,
    # which puts "Digital Wellbeing & parental controls" in Settings (#357).
    *_same_path("product/priv-app/WellbeingPrebuilt/WellbeingPrebuilt.apk",
                "product/etc/sysconfig/wellbeing.xml"),
    # Google's supervision app (com.google.android.gms.supervision, the Kids module of Play services), privileged as
    # on a Googlebook: Family Link sets a child account up through it. The Google framework overlay names it the
    # system supervision app (config_systemSupervision, the SYSTEM_SUPERVISION role, which only a system app may
    # hold) and names Play services' Kids receiver the supervision profile owner; without them supervision stays off
    # and the setup stalls on "Setting up supervision" (#445). Its privileged permissions are in
    # privapp-permissions-google-p.xml below.
    *_same_path("product/priv-app/KidsSupervisionStub/KidsSupervisionStub.apk"),
    ("product/etc/permissions/privapp-permissions-google-p.xml",
     "system/product/etc/permissions/privapp-permissions-google-p.xml"),
    ("product/etc/permissions/split-permissions-google.xml",
     "system/product/etc/permissions/split-permissions-google.xml"),
    ("system_ext/etc/permissions/privapp-permissions-google-se.xml",
     "system/system_ext/etc/permissions/privapp-permissions-google-se.xml"),
    ("product/etc/sysconfig/google.xml", "system/product/etc/sysconfig/google.xml"),
    ("product/etc/sysconfig/google-hiddenapi-package-whitelist.xml",
     "system/product/etc/sysconfig/google-hiddenapi-package-whitelist.xml"),
    ("product/etc/sysconfig/allowed_apex_com.google.android.gmssystem.xml",
     "system/product/etc/sysconfig/allowed_apex_com.google.android.gmssystem.xml"),
    ("product/etc/default-permissions/default-permissions-google.xml",
     "system/product/etc/default-permissions/default-permissions-google.xml"),
]

# What the Google apps edition hides from the system: microG, our Chromium, BackTalk and eSpeak NG, and the open apps
# the Googlebook's replace (the AOSP keyboard among them).
GAPPS_HIDDEN = MICROG_PATHS + CHROMIUM_PATHS + A11Y_PATHS + QUICKSHARE_PATHS + [path for app in GOOGLEBOOK_APPS.values() for path in app["hidden"]]

TITLES = {"google": "Google apps", "none": "No Google services", "google-apps": "Google apps",
          "webview": "Android System WebView", "gemini": "Gemini"}

# The add-on "google-apps": everything the Google apps edition has beyond the microG edition, so the microG ISO plus
# this add-on is the Google apps edition (owner, 2026-12-16): Google Play services, the Play Store and the Services
# Framework with their permission files, the Googlebook's own apps (Camera, Photos, Clock, Calendar, Calculator,
# Text, Viewer, Gboard, TalkBack, Google's voice) with their default permissions, preferred apps, the edition overlay
# config and the Clock's and Gboard's privileged allowlists, Chrome with its library, which hides our Chromium, and
# Google's WebView.
# Chrome and the WebView also have their own add-ons ("chrome" for microG users who only want the browser, "webview" for
# the ones who only want Google's WebView): pc-installd never keeps one of them with google-apps, installing google-apps
# removes them and they are refused while google-apps is in. Destinations (the second column of GOOGLE_FILES and
# EDITION_FILES) so the source paths stay in one list.
GOOGLE_APPS_DESTS = {dest for _, dest in GOOGLE_FILES + EDITION_FILES}

# What the add-on hides: what the Google apps edition hides.
GOOGLE_APPS_HIDDEN = list(GAPPS_HIDDEN)

# The installer and the System updates app tell the edition by folders (pc-installd source.c FLAVOR_MARKS): with the
# Google apps over it the system is still the microG edition, so it keeps getting the microG update. This folder
# marks that, and holds the manifest for anyone who looks.
GOOGLE_APPS_MARK = "system/product/etc/pc-addons/google-apps/addon.json"

GOOGLE_APPS_DESCRIPTION = {
    "en": "Google Play services, the Play Store, Chrome, the Android System WebView and the other Google apps of the Google apps edition. Replaces microG and includes the Chrome and WebView add-ons. Restart to finish.",
    "pt": "Serviços do Google Play, a Play Store, o Chrome, o WebView do sistema Android e os outros apps do Google da edição com os apps do Google. Substitui o microG e inclui os add-ons do Chrome e do WebView. Reinicie para concluir.",
    "zh": "Google 应用版包含的 Google Play 服务、Play 商店、Chrome、Android System WebView 及其他 Google 应用。将替换 microG 并包含 Chrome 和 WebView 附加组件。重启后完成安装。",
}

# The add-on "webview": Google's WebView alone (WEBVIEW_FILES), for the microG edition, as the chrome add-on is Chrome
# alone. It hides nothing: microG keeps working and AOSP's WebView stays as the other provider.
WEBVIEW_DESCRIPTION = {
    "en": "Google's Android System WebView, from the Googlebook, shows web pages inside apps. It updates from the Aurora Store. Restart to finish.",
    "pt": "O WebView do sistema Android do Google, do Googlebook, mostra páginas da web dentro dos apps. Atualiza pela Aurora Store. Reinicie para concluir.",
    "zh": "来自 Googlebook 的 Google Android System WebView，用于在应用内显示网页。通过 Aurora Store 更新。重启后完成安装。",
}

# The add-on "gemini": Gemini and Magic Pointer, as on a Googlebook (owner, 2026-12-29). Every app is a priv-app of the
# Googlebook image, one APK each with x86_64 code where it has native code, signed by Google (the Play Store updates
# them). On a Googlebook the assistant is the Google app, which holds Gemini (config_defaultAssistant there and in
# editions/PcGoogleViewerFrameworkOverlay); the Gemini app is a small launcher that opens Gemini in the Google app.
# Magic Pointer reads the screen under the pointer and asks Gemini or AICore about it. AICore here is Google's stub: the
# Play Store replaces it with the real one on a system that declares the AICore features (editions/pc-gemini.xml).
# The Googlebook's on-device intelligence apps come along (owner, 2026-12-29): Android System Intelligence (the system
# UI intelligence: smart text selection, on-device speech recognition), Private Compute Services (its network
# component) and Desktop System Intelligence. Magic Pointer reads the screen through PcDisplayCapture
# (packages/apps/PcDisplayCapture), which is in the system and installed only for the users pc-gemini.xml names.
GEMINI_APPS = {
    "com.google.android.googlequicksearchbox": "product/priv-app/Satin/Satin.apk",
    "com.google.android.apps.bard": "product/priv-app/GeminiShell_305/GeminiShell_305.apk",
    "com.google.android.desktop.gpointer.app":
        "product/priv-app/ContextualCursorPrebuilt/ContextualCursorPrebuilt.apk",
    "com.google.android.aicore":
        "product/priv-app/AICorePrebuilt-aicore_20260302.01_RC00/AICorePrebuilt-aicore_20260302.01_RC00.apk",
    "com.google.android.as":
        "product/priv-app/DevicePersonalizationAiAiPrebuiltPixel2025/DevicePersonalizationAiAiPrebuiltPixel2025.apk",
    "com.google.android.as.oss":
        "product/priv-app/DeviceIntelligenceNetworkPrebuiltAstrea/DeviceIntelligenceNetworkPrebuiltAstrea.apk",
    "com.google.android.desktop.alai": "product/priv-app/ALAIPrebuiltRelease/ALAIPrebuiltRelease.apk",
}

# The Gemini app asks for no privileged permission; every other app above has an entry in the allowlists below.
GEMINI_WITHOUT_PRIVILEGES = {"com.google.android.apps.bard"}

# The Googlebook's privileged allowlists that name the apps above: the Google app, AICore, Android System Intelligence
# and Private Compute Services in privapp-permissions-google-p.xml (also in google-apps), the Google app's last two in
# velvet_app-privapp-permissions.xml, Magic Pointer and Desktop System Intelligence in
# privapp-permissions-android-desktop-common.xml. The add-on carries its own file with those entries (gemini_texts),
# so a gemini add-on without google-apps, or left behind when google-apps goes, still starts: with
# ro.control_privapp_permissions=enforce a priv-app missing one stops system_server at boot (the 20261209-1019 boot loop).
GEMINI_ALLOWLISTS = (
    "product/etc/permissions/privapp-permissions-google-p.xml",
    "product/etc/permissions/velvet_app-privapp-permissions.xml",
    "product/etc/permissions/privapp-permissions-android-desktop-common.xml",
)
GEMINI_ALLOWLIST_DEST = "system/product/etc/permissions/privapp-permissions-pc-gemini.xml"

# This tree's file: the features Gemini, Magic Pointer, Circle to Search and AICore look for, and the users each app is
# installed for, as on a Googlebook.
GEMINI_EDITION_FILES = [("editions/pc-gemini.xml", "system/product/etc/sysconfig/pc-gemini.xml")]

# The add-on's folder in the system it lays over, as google-apps has one: the first start setup tells by it that the
# add-on is active (AddonSetup.findPresence).
GEMINI_MARK = "system/product/etc/pc-addons/gemini/addon.json"

# Google Play services, the Services Framework and the Play Store come from google-apps: addon.json names it, for the
# installer and the System updates app (README "Gemini and Magic Pointer"). pc-installd reads addon.json with 32 JSON
# tokens (installd/src/addon.c JSON_TOKENS): gemini's manifest uses 24.
REQUIRES = {"gemini": ["google-apps"]}

GEMINI_DESCRIPTION = {
    "en": "Gemini, Google's assistant, and Magic Pointer, as on a Googlebook. Needs the Google apps add-on. Restart to finish.",
    "pt": "O Gemini, assistente do Google, e o Magic Pointer, como no Googlebook. Precisa do add-on dos apps do Google. Reinicie para concluir.",
    "zh": "Gemini（Google 的助理）和 Magic Pointer，与 Googlebook 上的一样。需要 Google 应用附加组件。重启后完成安装。",
}

DESCRIPTIONS = {"google-apps": GOOGLE_APPS_DESCRIPTION, "webview": WEBVIEW_DESCRIPTION, "gemini": GEMINI_DESCRIPTION}


def none_entries():
    """(files to add, paths to hide) of the add-on without Google services."""
    return [], list(MICROG_PATHS)


def _require_files(sources):
    """sources, once every one of them is a file."""
    missing = [path for path, _ in sources if not path.is_file()]
    if missing:
        raise FileNotFoundError(missing[0])
    return sources


def google_entries(reference):
    """(files to add, paths to hide) of the Google add-on: Google's files taken from reference, the edition's
    own from this tree."""
    sources = [(Path(reference) / source, dest) for source, dest in GOOGLE_FILES]
    sources += [(DEVICE / source, dest) for source, dest in EDITION_FILES]
    return _require_files(sources), list(GAPPS_HIDDEN)


def google_apps_entries(reference):
    """(files to add, paths to hide) of the google-apps add-on: the Google apps edition's files, Google's
    taken from reference and the edition's own from this tree."""
    sources = [(Path(reference) / source, dest) for source, dest in GOOGLE_FILES if dest in GOOGLE_APPS_DESTS]
    sources += [(DEVICE / source, dest) for source, dest in EDITION_FILES]
    return _require_files(sources), list(GOOGLE_APPS_HIDDEN)


def webview_entries(reference):
    """(files to add, paths to hide) of the webview add-on: Google's WebView taken from reference, nothing hidden."""
    return _require_files([(Path(reference) / source, dest) for source, dest in WEBVIEW_FILES]), []


def gemini_entries(reference):
    """(files to add, paths to hide) of the gemini add-on: Google's apps taken from reference, this tree's sysconfig.
    It hides nothing: it only adds packages google-apps does not have."""
    sources = [(Path(reference) / source, "system/" + source) for source in GEMINI_APPS.values()]
    sources += [(DEVICE / source, dest) for source, dest in GEMINI_EDITION_FILES]
    return _require_files(sources), []


def _read_allowlist_entries(path, packages):
    """{package: [(tag, permission)]} of the privapp-permissions entries of path that name one of packages."""
    entries = {}
    for element in ET.parse(path).getroot().iter("privapp-permissions"):
        if element.get("package") in packages:
            entries.setdefault(element.get("package"), []).extend(
                (child.tag, child.get("name")) for child in element
                if child.tag in ("permission", "deny-permission") and child.get("name"))
    return entries


def gemini_allowlist(reference):
    """The privapp-permissions file of the gemini add-on: every entry the Googlebook's allowlists have for its apps.
    Refuses to make one that leaves a privileged app out: that add-on would stop the system at boot."""
    entries = {}
    for source, _ in _require_files([(Path(reference) / path, None) for path in GEMINI_ALLOWLISTS]):
        for package, items in _read_allowlist_entries(source, GEMINI_APPS).items():
            known = entries.setdefault(package, [])
            known += [item for item in dict.fromkeys(items) if item not in known]
    missing = sorted(set(GEMINI_APPS) - GEMINI_WITHOUT_PRIVILEGES - set(entries))
    if missing:
        raise ValueError(f"no privileged allowlist for {missing[0]} in {', '.join(GEMINI_ALLOWLISTS)}")
    lines = ['<?xml version="1.0" encoding="utf-8"?>',
             "<!-- Made by addons/make_addon.py from the Googlebook's allowlists for the gemini add-on's apps. -->",
             "<permissions>"]
    for package in sorted(entries):
        lines.append(f"    <privapp-permissions package={quoteattr(package)}>")
        lines += [f"        <{tag} name={quoteattr(name)}/>" for tag, name in entries[package]]
        lines.append("    </privapp-permissions>")
    return "\n".join(lines + ["</permissions>", ""])


def gemini_texts(reference):
    """(path, content) of the files the gemini add-on writes itself: its privileged allowlist."""
    return [(GEMINI_ALLOWLIST_DEST, gemini_allowlist(reference))]


def addon_manifest(name, version=None, build=None):
    manifest = {"format": FORMAT, "name": name, "title": TITLES[name], "android": ANDROID, "arch": ARCH}
    if name in DESCRIPTIONS:
        manifest["description"] = DESCRIPTIONS[name]
    if name in REQUIRES:
        manifest["requires"] = REQUIRES[name]
    if version:
        manifest["version"] = version
    # The system it was made and checked for (ro.system.build.date.utc): an update that brings the add-on along
    # (the Google apps edition moving to the microG update) takes only the one made for its own build.
    if build:
        manifest["build"] = build
    return manifest


def _stage(staging, files, hidden, texts=()):
    for source, dest in files:
        (staging / dest).parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(source, staging / dest)
    for dest, text in texts:
        (staging / dest).parent.mkdir(parents=True, exist_ok=True)
        (staging / dest).write_text(text, encoding="utf-8")
    for path in hidden:
        (staging / path).parent.mkdir(parents=True, exist_ok=True)


def _debugfs_commands(staging, hidden):
    """Owner, mode and SELinux label of every staged entry (as the build sets them), then the whiteouts."""
    commands = []
    for entry in sorted(staging.rglob("*")):
        path = "/" + entry.relative_to(staging).as_posix()
        mode = "040755" if entry.is_dir() else "0100644"
        commands += [f"sif {path} uid 0", f"sif {path} gid 0", f"sif {path} mode {mode}",
                     f'ea_set {path} security.selinux "{LABEL}"']
    for path in hidden:  # debugfs' mknod only takes a name in the current directory
        parent, name = path.rsplit("/", 1)
        commands += [f"cd /{parent}", f"mknod {name} c 0 0", "cd /"]
    return commands


def build_image(image, files, hidden, texts=()):
    """An ext4 image with files (source, path), text files (path, content) and whiteouts at the hidden paths."""
    image = Path(image)
    with tempfile.TemporaryDirectory() as tmp:
        staging = Path(tmp) / "root"
        staging.mkdir()
        _stage(staging, files, hidden, texts)
        payload = sum(f.stat().st_size for f in staging.rglob("*") if f.is_file())
        size_kb = payload * 11 // 10 // 1024 + 16 * 1024
        image.unlink(missing_ok=True)
        subprocess.run(["mke2fs", "-q", "-t", "ext4", "-O", "^has_journal", "-d", str(staging),
                        str(image), f"{size_kb}K"], check=True)
        commands = Path(tmp) / "commands"
        commands.write_text("\n".join(_debugfs_commands(staging, hidden)) + "\n")
        subprocess.run(["debugfs", "-w", "-f", str(commands), str(image)], check=True,
                       capture_output=True)
    subprocess.run(["e2fsck", "-fy", str(image)], capture_output=True)


def write_zip(out, image, manifest):
    with zipfile.ZipFile(out, "w", zipfile.ZIP_STORED) as z:
        z.write(image, "addon.img")
        z.writestr("addon.json", json.dumps(manifest, indent=2) + "\n")


ENTRIES = {"google": google_entries, "google-apps": google_apps_entries, "webview": webview_entries,
           "gemini": gemini_entries, "none": lambda _reference: none_entries()}
ENTRIES_NEEDING_REFERENCE = ("google", "google-apps", "webview", "gemini")
# What the System updates app compares: the release stamp for google-apps and gemini, the APK's versionName for webview.
ENTRIES_NEEDING_VERSION = ("google-apps", "webview", "gemini")
# The folder an add-on leaves in the system it lays over, with its manifest.
MARKS = {"google-apps": GOOGLE_APPS_MARK, "gemini": GEMINI_MARK}
# Files an add-on writes itself, made from the reference.
TEXTS = {"gemini": gemini_texts}


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("name", choices=sorted(TITLES))
    ap.add_argument("--from", dest="reference", type=Path,
                    help="product/ and system_ext/ of a Google image (google, google-apps, webview, gemini)")
    ap.add_argument("--version", help="the add-on's version, what the System updates app compares (google-apps, webview, gemini)")
    ap.add_argument("--build", help="ro.system.build.date.utc of the system the add-on is made for (google-apps)")
    ap.add_argument("-o", "--out", type=Path, required=True)
    a = ap.parse_args()
    if a.build and not a.build.isdigit():
        ap.error("--build is ro.system.build.date.utc, digits only")
    if a.name in ENTRIES_NEEDING_REFERENCE and not a.reference:
        ap.error(f"{a.name} needs --from")
    if a.name in ENTRIES_NEEDING_VERSION and not a.version:
        ap.error(f"{a.name} needs --version")
    files, hidden = ENTRIES[a.name](a.reference)
    manifest = addon_manifest(a.name, a.version, a.build)
    texts = [(MARKS[a.name], json.dumps(manifest, indent=2) + "\n")] if a.name in MARKS else []
    texts += TEXTS[a.name](a.reference) if a.name in TEXTS else []
    with tempfile.TemporaryDirectory() as tmp:
        image = Path(tmp) / "addon.img"
        build_image(image, files, hidden, texts)
        write_zip(a.out, image, manifest)
    print(f"{a.out}: {a.out.stat().st_size // (1024 * 1024)} MiB")


if __name__ == "__main__":
    main()
