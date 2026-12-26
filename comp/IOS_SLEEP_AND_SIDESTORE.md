# iOS sleep and SideStore

The iOS event loop saves private settings, pauses mixer tracks without discarding
stream positions, and blocks on foreground events instead of drawing background
frames. Gameplay stays paused on return; unsaved editor changes are autosaved.
The app does not request background audio or other persistent background modes.
iOS can still reclaim a suspended app under memory pressure.

## Quick resume

iOS keeps a separate `quick_resume.cbor` in the edition's save directory. A live
snapshot is written every five seconds and when backgrounding. On cold launch,
a compatible snapshot skips the menu and intro and restores gameplay paused.
Player, map, coins, checkpoints, moving platforms and boss state are retained.
Normal progression slots and encrypted private saves keep their existing formats.
Changed or missing level files and invalid snapshots fall back to normal startup.
Leaving a level, dying, or completing it invalidates the old live snapshot.
Remote URL levels do not use quick-resume snapshots.

During startup and foreground recovery, iOS shows a silent loading frame until
the complete UI/game frame is presented. Protected private saves are retried
after unlock; existing private data must load successfully before it can be
replaced. Temporary key/file failures do not permanently disable the store.

## SideStore source

Source URL: https://benno11.github.io/Dorfplatformer-Timetravel/source.json
Landing page: https://benno11.github.io/Dorfplatformer-Timetravel/

In repository Settings → Pages, select **GitHub Actions** as the source once.
Then run the **Publish SideStore source** workflow. It also refreshes after Build
Game completes and every six hours. No additional repository secrets are needed.

The default publisher follows the game updater manifests and uses their exact
public device IPA URLs. It verifies the release commit, size, SHA-256, bundle
identifier and build version; simulator packages are excluded. The app remains
unsigned unless CI signing is configured; SideStore re-signs it.

Run local source tests with:

    python3 -m unittest discover -s comp -p test_sidestore.py

### Update channels

- Stable: https://benno11.github.io/Dorfplatformer-Timetravel/stable/source.json
- Prerelease: https://benno11.github.io/Dorfplatformer-Timetravel/prerelease/source.json
- Nightly: https://benno11.github.io/Dorfplatformer-Timetravel/nightly/source.json

The original `/source.json` remains a nightly alias for existing subscribers.
The landing page offers all three channels. They share the actual IPA bundle
identifier; subscribe to one preferred channel to avoid competing updates.

Stable follows the deployed stable API manifest and the matching
`stable-ios-arm64-full` platform manifest. If the stable API has no iOS IPA,
the stable source is empty until an iOS build is promoted. Prerelease and
nightly follow their corresponding iOS platform manifests. Manual stable and
prerelease promotions and weekly snapshots trigger a source refresh; the
six-hour schedule also reconciles deployment delays.

Any successful iOS package from a repository branch can advance the nightly updater pin. SideStore refreshes after branch builds and follows that verified pin, even when another platform failed. The optional legacy automatic selection mode remains available for prerelease only; stable and nightly always follow their own updater manifests.

For the December 21, 2026 rollout, the stable source is available to subscribe to ahead of time but contains no apps until the 06:00 Berlin release window and the matching build 500 API/platform manifests are visible. The scheduled build 500 promotion triggers a source refresh; additional rollout-morning refreshes reconcile propagation delays. Nightly and prerelease always show the actual verified IPA bundle build ID, not its workflow run or release tag number.
