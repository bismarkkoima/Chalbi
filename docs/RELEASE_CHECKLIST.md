# Release checklist

## Automatic

- [ ] `ctest` passes with the Vulkan validation layer installed
- [ ] `./gradlew testDebugUnitTest lintDebug` passes
- [ ] `./gradlew connectedDebugAndroidTest` passes on an Adreno phone
- [ ] `./gradlew connectedDebugAndroidTest` passes on a Mali or Immortalis phone

## By hand, on each phone

- [ ] Each landscape renders in each quality to the last pass
- [ ] Orbit, pinch, two-finger drag, Height and Zoom respond at once, and the picture sharpens after letting go
- [ ] Rotating the screen, switching apps and locking the phone return to the same scene
- [ ] Cut and overlap shapes render correctly in every finish
- [ ] A worm, two walkers and a rock stand on the ground on every land, and stay responsive while a slider moves
- [ ] Every template opens, matches its picture and can be edited, and "Back to my scene" returns to the earlier scene
- [ ] Selected-area rendering leaves the rest of the picture alone
- [ ] A saved scene reopens the same after a restart
- [ ] An exported picture opens in the gallery
- [ ] Ten minutes on Ultra: no crash, no device loss, and the phone stays comfortable to hold
- [ ] TalkBack reads every control

## Store

- [ ] `versionCode` raised
- [ ] Signed with the release key, and the key is backed up away from this computer
- [ ] Privacy policy and data safety form match the app (no network permission, no data collected)
