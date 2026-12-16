# apk-patcher

Patches the official Gear VR build of Smash Hit with missing assets from the Android build.

- Suggested version of Smash Hit Android .apk build: `1.3.4`

## Usage

```sh
python3 apk_patcher.py --help
```

Only Python 3 (stdlib) is required.

## Important: APK signature

Modifying invalidates the `META-INF` signature. The patched file MUST NOT be installed on a headset — it is only intented for use in SmashHit-VR project.
