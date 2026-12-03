# Getting the Hop-tunes @VERSION@ Android app into F-Droid

This kit is **not** a finished F-Droid package like the AUR, Flathub and Debian kits are. Read this first, because
the honest state is different:

- Hop-tunes' own release APK (`Hop-tunes-android.apk`, application id `io.github.thestylewithin.hoptunes`,
  version @VERSION@, versionCode @VERSIONCODE@) is built and signed by its author, not by CI.
- **Official F-Droid** builds every app from source on its own servers and signs it with its own key. Hop-tunes needs
  **Qt 6.8 for Android**, the NDK, and TagLib, SQLite, libwebp (and OpenSSL for the optional Kick app), all of which F-Droid
  would have to build from source. Nobody has written that build recipe, so this kit holds only the listing and a draft
  metadata file. It would be a large piece of work (building Qt from source is hours), and a different signing key means
  people who installed the author's APK would have to uninstall before moving to F-Droid's.

## What is in this kit

- `fastlane/` : the store listing F-Droid reads from the source repository (title, short and full description, this
  release's changelog, four phone screenshots). It is already in the Hop-tunes repository; the copy here is the version
  that was tagged.
- `io.github.thestylewithin.hoptunes.yml` : DRAFT metadata for `fdroiddata` (categories, license, source links, the
  `NonFreeNet` anti-feature for the optional Kick app). It has **no build recipe**.

## Ways to get it to people, easiest first

1. **Your own F-Droid repository (no one's permission needed).** Run F-Droid's `fdroidserver` tools over the
   author-signed release APK (`fdroid init`, put the APK in `repo/`, `fdroid update`, serve the folder over https).
   People add the repository address to the F-Droid app and get updates with the **same signature** as the
   direct download, so no uninstall is ever needed. See https://f-droid.org/docs/Setup_an_F-Droid_App_Repo/ .
   Not tried by Hop-tunes' pipeline.
2. **IzzyOnDroid.** A well-known third-party F-Droid-compatible repository that serves a developer-signed APK taken from
   a GitHub release. Applications go through an issue on https://gitlab.com/IzzyOnDroid/repo ; check its current
   inclusion rules there. The fastlane listing in this kit is what it reads. Not tried.
3. **Official F-Droid.** Needs the source build recipe described above. Start from the draft metadata, write the
   `build:` steps, and open a merge request on https://gitlab.com/fdroid/fdroiddata following
   https://f-droid.org/docs/Submitting_to_F-Droid_Quick_Start_Guide/ . Expect review about the anti-feature,
   prebuilt binaries (Qt, OpenSSL) and build time.

## Honest notes for a reviewer

- No telemetry, no ads, no accounts. The only network code is the optional Kick app, off until the person allows it;
  it is listed as the `NonFreeNet` anti-feature because Kick is a proprietary service.
- The screenshots are renders of the app's phone layout made by its automated UI test with a small sample library, not
  photos of a phone. Replace them if you want real ones.
- `fastlane/.../changelogs/@VERSIONCODE@.txt` is the changelog for this release; add a new file named after each new
  versionCode.
