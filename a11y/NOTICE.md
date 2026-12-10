# Accessibility apps notices

The microG edition ships a screen reader and a speech engine. Neither is part of this repository: the
APKs are the projects' own release builds, downloaded by `a11y/fetch_a11y.sh`, not changed, and keep
their upstream signatures.

- **BackTalk** (`fyi.quin.backtalk`), a fork of Google's TalkBack by Quin and contributors, Apache License 2.0.
  Source: https://github.com/trypsynth/backtalk
- **eSpeak NG** for Android (`com.reecedunn.espeak`) 1.52.0, GNU General Public License 3.0 or later.
  eSpeak NG: Copyright the eSpeak NG authors, https://github.com/espeak-ng/espeak-ng. The Android app:
  Copyright Reece H. Dunn, https://github.com/espeak-ng/espeak-ng-android-app. The complete corresponding
  source of the 1.52.0 APK is in the espeak-ng repository, tag 1.52.0, which is where the release APK comes
  from. The APK is only stored in the system image next to our code; nothing of ours is linked into it.
