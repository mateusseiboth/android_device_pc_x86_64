# The microG edition's screen reader (BackTalk) and speech engine (eSpeak NG). Inherited by device.mk.
# The APKs are upstream's, never in git: a11y/fetch_a11y.sh puts them, with their Android.bp, in the local
# vendor/pc-a11y-local. Without that folder the build has neither app (and no shortcut target to match).
# The Google apps edition hides both (addons/make_addon.py GAPPS_HIDDEN) and keeps TalkBack and Google's
# voice; its overlay-config.xml leaves PcBackTalkFrameworkOverlay off.
#
# eSpeak NG needs no setting: with no tts_default_synth set, Android picks the highest ranked engine of the
# system image (TtsEngines.getHighestRankedEngineName), and in the microG edition eSpeak NG is the only one.

PC_A11Y_DIR := vendor/pc-a11y-local

ifneq ($(wildcard $(PC_A11Y_DIR)/Android.bp),)
PRODUCT_PACKAGES += \
    PcBackTalk \
    PcEspeak
endif

# Always built: editions/overlay-config.xml names it, and every overlay it names must be in /system/overlay.
PRODUCT_PACKAGES += PcBackTalkFrameworkOverlay
