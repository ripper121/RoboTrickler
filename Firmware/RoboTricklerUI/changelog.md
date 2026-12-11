# Changelog

## 2.15 (pre-release)

### Firmware-Update

Es gibt zwei Möglichkeiten, die Firmware über USB zu installieren:

1. **Webbrowser:** Öffne den [Web-Updater](https://ripper121.github.io/RoboTrickler/), wähle eine Version aus und folge den Anweisungen auf dem Bildschirm.
2. **USB-Paket:** Lade `USB-Flash.zip` von der [Release-Seite](https://github.com/ripper121/RoboTrickler/releases/latest) herunter und entpacke es. Starte unter Windows `flash.bat`. Unter macOS oder Linux findest du die Anleitung zum Flashen im [Wiki](https://github.com/ripper121/RoboTrickler/wiki).

Formatiere nach der gewählten Methode die SD-Karte als FAT32. Entpacke die zur Firmware passende `SD-Files.zip` und kopiere ihren Inhalt direkt in das Hauptverzeichnis der SD-Karte.

Bei Fehlern oder Fragen: [Kontakt](https://shop.strenuous.dev/contact).

---

### Firmware update

Choose one of two ways to install the firmware over USB:

1. **Web browser:** Open the [browser updater](https://ripper121.github.io/RoboTrickler/), select a release, and follow the on-screen instructions.
2. **USB package:** Download `USB-Flash.zip` from the [releases page](https://github.com/ripper121/RoboTrickler/releases/latest) and extract it. On Windows, run `flash.bat`; on macOS or Linux, follow the [wiki's USB flashing instructions](https://github.com/ripper121/RoboTrickler/wiki).

After either method, format the SD card as FAT32. Extract the matching `SD-Files.zip` and copy its contents to the root of the SD card.

For errors or questions, [contact us](https://shop.strenuous.dev/contact).

---

### Highlights

- Larger, consistently spaced touchscreen controls, release-to-activate behavior, and cancellation when sliding off a button.
- One shared profile-tuning dialog for weight per revolution, map-limit factor, measurement counts, and step counts, including a motor test before saving.
- Compact profiles with defaults for optional fields, plus a configurable `general.trickleMapLimitFactor`.
- Complete USB installation from the browser using the 8 MB firmware/LittleFS layout.
- Optional 180-degree rotation of both the display and touchscreen, configurable from the web settings page.
- Redesigned browser file editor with a clearer desktop-style layout, status feedback, and improved file navigation.
- More robust file replacement, update validation, motor-error handling, and coordination between touchscreen, web, and trickler tasks.
- Updated German manual with current API methods and screenshots in `docs/screenshots/`.

### Added

- On-device tuning of `general.trickleMapLimitFactor` from `0.010` to `1.000`, with a default of `0.650`. Changing the factor or weight per revolution recalculates Stepper 1 map entries; step counts explicitly edited in the same tuning session take precedence.
- Factor support in generated profiles, the web profile editor, translations, and profile-creation tools; bundled compact `min` profile.
- Step-tuning motor test using the selected entry's motor, speed and direction with the unsaved step count. The test runs outside the LVGL callback, disables repeat activation while active, and is cancelled when the dialog closes.
- `unit` in `GET /getTricklerState`: the unit the scale last reported, `"g"` or `"gn"`, or `""` if the scale sends none. Target and weight are in this unit, so API clients can check or convert before `POST /setTarget`.
- `trickle` in `GET /getTricklerState`: `0` for inactive operation, `1` for running/waiting, and `2` for finished while waiting for the charge to be removed. `running` remains true in states `1` and `2`.
- Browser USB installer at [ripper121.github.io/RoboTrickler](https://ripper121.github.io/RoboTrickler/) with release selection and English/German SD-card instructions. Its build verifies consistency of release images; a GitHub Pages workflow refreshes the available releases.
- `tools/tools.py` as a common launcher for firmware, release, filesystem, manual, and profile tools.
- Native LVGL layout verification and reproducible manual screenshots, including a local web preview with illustrative device responses.
- Regression tests for SDK tool discovery, production build settings, and repeatable LVGL compatibility fixes.
- Optional `display.rotate180` configuration. When enabled, the firmware applies the matching display orientation and touch calibration at startup. Existing configurations without the new `display` object remain valid and default to the normal orientation.

### Changed

- Updated ESP32 Arduino core from 3.3.11 to 3.3.12 and LVGL from 9.5.0 to 9.6.0. Migrated the RGB565 configuration and object-flag APIs while retaining the 24 KiB LVGL pool, enabled widgets, and fonts.
- Build tooling discovers installed ESP32 partition tables, esptool, and mklittlefs instead of pinning their versions. Firmware and release builds default to a 1800-second compile timeout, configurable with `--compile-timeout`.
- Production USB packages disable both application debugging and ESP32 core logging. Updated IDE include paths, build instructions, and touchscreen verification results for the new dependencies.
- Trickler and tuning controls use 44-pixel touch targets and 8-pixel spacing. Profile navigation buttons are 88 pixels high, with a larger central profile/action row.
- The tuning-mode selector is at the top, Save/Close stay at the bottom, and Step tuning places the `1`/`10`/`100` increment selector beside the blue motor-test triangle directly below the step count. The map-entry selector is on the next row.
- Save uses a green disk icon and Cancel a red cross. Confirmation dialogs use action symbols for OK, create, copy and delete; long text scrolls above fixed buttons. Compact Flash/SD icons open confirmations that spell out the copy direction.
- During operation, touchscreen target-weight controls are replaced by a full-width display of the live remaining delta (`targetWeight − scale weight`) and the calculated weight of the next bulk or fine trickle; disabled tab captions are hidden. The web interface disables profile selection while running; target/profile API mutations are rejected during a run.
- Normal profiles require `general.targetWeight`, Stepper 1 `weightPerRev`, and each map entry's `diffWeight`, `measurements`, and `stepper.steps`. Supported omitted fields receive defaults; unknown fields remain invalid. The web profile editor accepts this compact schema too.
- Automatically created profile filenames range from `powder_1.txt` to `powder_32.txt`; the total limit is still 32 valid profiles, including `calibrate`.
- **API migration:** `/setTarget`, `/setProfile`, `/system/start`, `/system/stop`, and `/reboot` now require **POST**. Read endpoints remain GET. Invalid target/profile arguments return `400`, and conflicting operations return `409`. Browser mutations validate the request origin; non-browser clients may omit `Origin`.
- File-editor paths and upload sizes are checked. Uploads and filesystem synchronization stage replacements through temporary files and backups. Firmware and LittleFS updates check image sizes against their partitions; firmware version checks bound the response size and reject malformed versions.
- Translation parsing retains only the required JSON section. Shared dialogs, directly rendered button symbols and fewer style allocations reduce memory use within the unchanged 24 KiB LVGL pool.
- Release tooling now builds only the 8 MB layout with LittleFS; the legacy 4 MB build option and legacy SD package are removed. Production builds clean stale build/staging output before rebuilding.
- Updated trickler CAD models and RS232 board design files.
- The browser file editor now uses a compact dark desktop-style interface with a title bar, current-file indicator, toolbar, Explorer sidebar, status bar, cursor position, localized operation states, and clearer upload controls. Loading a file also updates the upload target path, and text files open without retaining stale undo history.
- The bundled web home page now identifies firmware 2.15.

### Fixed

- Blank and invalid scale-stream lines no longer consume measurement attempts; only successfully parsed numbers count toward the limit. Two seconds without a valid weight trigger a timeout, preventing an endless loop on invalid input.
- Fixed release image generation after ESP32 core upgrades by removing the hardcoded 3.3.11 partition-table path.
- Fixed native LVGL audit failures caused by deprecated color-depth and pool-expansion settings. Version-checked LVGL 9.6.0 source fixes remove zero-circle-cache comparison and style-selector warnings without suppressing diagnostics or increasing memory use; firmware builds and the native audit reapply them after library reinstalls.
- Invalid `config.txt` is preserved as `config.cor.txt` before defaults are written; an older recovery copy is replaced. Corrupt profile recovery likewise replaces the matching `.cor.txt` consistently on SD and LittleFS.
- Interrupted configuration/profile replacements can recover their backups when filesystems are mounted. Failed file writes no longer report a successful upload.
- Synchronized runtime state, weight snapshots and dialog flags reduce conflicting operations and duplicate completion handling across tasks.
- Failed or partial I2S writes latch a motor-output fault and reject further moves until restart. Initialization now checks task, mutex and I2S setup failures; motor timing validation rejects unsupported step-rate combinations.
- Step-tuning tests interrupt the idle scale-poll wait so a missing scale response does not delay the requested test.
- File-editor create, delete, and directory-list requests now send named, URL-encoded path parameters that match the firmware handlers, preventing HTTP 500 errors for these operations and supporting special characters safely.
