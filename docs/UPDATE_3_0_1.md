# Dorfplatformer Timetravel 3.0.1 — development

3.0.0 is development-complete, not yet published to stable. Its immutable build 500 release plan remains unchanged.

## Changes in development

- New MenuScript title layout in `assets/menus/title.menu`: Play and Edit are centered, Settings is in the top-left, and version/build and copyright labels are scripted. The title logo now uses a decorative MenuScript `image` component with separate full/Lite atlas frames. Images respect layout and aspect ratio and never take control focus or execute actions. Lite or retired Android mode retains the centered Play button without Edit.
- Build IDs use the workflow creation time in UTC, as integer Unix epoch seconds. Every game platform/edition uses the same value, including reruns; the launcher's independent date-based identity remains independent. The legacy 3.0.0 build 500 override remains intact. The game no longer lists the separate build timestamp and timezone in About. Nightly builds show the embedded build ID on the title screen, in About and in the updater; stable/prerelease builds retain their ordinary version labels. The actual release version remains intact for update checks and compatibility.
- 3.0.1 is published to **all** stable users when explicitly released, with the same game build and packages for both groups. The new MenuScript title (including the Quick Launch drawer) is experiment feature ID **1**, initially enabled for 5%; the remaining 95% see the original 3.0.0 title.

## Independent feature experiments

The backend publishes one versioned JSON snapshot at `https://benno111.github.io/Dorfplatformer-API/feature-experiments.json`. IDs are positive integers (1–2147483647); never reuse a shipped ID for an unrelated feature. Each entry has a percentage from 0 to 100 (up to two decimal places). The three Slim UI screens roll out independently at 7% each, the unified menu skin at 3%, and the Slim level intro and gameplay interface at 5% each:

```json
{
  "schema": 1,
  "features": [
    {"id": 1, "percentage": 5},
    {"id": 2, "percentage": 7},
    {"id": 3, "percentage": 7},
    {"id": 4, "percentage": 7},
    {"id": 5, "percentage": 3},
    {"id": 6, "percentage": 5},
    {"id": 7, "percentage": 5}
  ]
}
```

Every feature obtains its own independent uniformly random installation bucket (0–9999), stored in `feature-experiments/buckets/<feature-id>.txt` under the edition's save root. A bucket below percentage × 100 enables that feature. Assignments are not mutually exclusive: at 5% and 20%, about 1% of players are expected to get both. Changing one percentage does not reroll or affect another feature. The previous main-menu bucket and cached percentage migrate to ID 1. Corrupt or unwritable bucket files fail closed. No account or bucket upload is required. Players can select **Settings → General Settings → A/B Experiments → Reroll A/B Testing IDs** to request fresh independent random numbers for every feature on the next launch. A reroll atomically switches the local bucket generation; the running session, feature percentages, saves, login and update channel remain unchanged. After restart the new generation stores buckets below `feature-experiments/generations/<generation>/buckets/` and deliberately does not import the old main-menu number again. The same page lists registered features and IDs received from the backend, current and next-launch percentages, and ENABLED/DISABLED states. Viewing the next-launch list creates and persists those actual random buckets (not a separate prediction); rerolling refreshes the list. If the asynchronous backend refresh publishes a new valid snapshot, the next-launch column updates automatically. IDs not implemented in the installed binary are marked UNAVAILABLE; they cannot be enabled by configuration alone. Keep the descriptive feature registry in `FeatureExperiments.h` updated when adding implemented IDs.

To implement a new experiment, reserve a unique ID in `src/FeatureExperiments.h`, guard the shipped implementation with `FeatureExperiments::enabled(id)` after game initialization, and use **Update feature experiment** in GitHub Actions to set that ID's percentage. The backend can add feature entries without changing the app build; an entry cannot activate code that is not present in the client. A 0% entry or an absent ID in a valid snapshot disables the feature. Updating one entry preserves all other entries.

The game reads a last-known-good snapshot from `feature-experiments/config.json` and refreshes it asynchronously in public-server mode; changes take effect after a successful refresh and restart. Without a valid snapshot, feature 1 defaults to 5% (or the previously cached menu percentage), and features 2–4 each default to 7%, feature 5 defaults to 3%, and features 6–7 each default to 5%. Offline/integrated/LAN and retired Android retain their last valid configuration. The backend workflow also mirrors ID 1 to the older preview-build percentage endpoint. No release metadata is changed: the **Update stable** workflow publishes the same build to everyone, and the 3.0.0 scheduled publication and minimum build 500 remain unchanged.

## Slim UI experiments and overrides

| ID | Screen | Initial rollout |
| --- | --- | ---: |
| 2 | Loading (asset loading and gameplay transitions) | 7% |
| 3 | Startup (renderer-ready initialization progress) | 7% |
| 4 | Game Over (campaign lives exhausted) | 7% |
| 5 | Unified menu design and icons | 3% |
| 6 | Slim level intro cards | 5% |
| 7 | Slim gameplay interface | 5% |

The startup and loading variants use a lightweight Slim-style progress panel, including before gameplay assets exist. The game-over dialog uses the Slim menu renderer and blurred gameplay backdrop; continuing preserves the original return-to-selection behavior. The original screens and flow remain for the control groups. Hardmode's automatic restart and ordinary deaths with lives remaining are unchanged.

Feature 6 reuses the original intro timing, title/area data and event handling, replacing the artwork panels with frosted Slim cards over the original background. Feature 7 replaces coins, time, optional score/lives, underwater air and touch controls with Slim surfaces and reuses a single reduced-resolution scene blur per frame. The independent settings, completion slide-out and gameplay rules stay unchanged.

In **Settings → General Settings → A/B Experiments**, cycle each registered feature's override between Automatic, Force On and Force Off. The global A/B switch supersedes every override, including feature 1. Changes are saved separately from the server configuration, activate on restart, and do not reroll buckets. The page shows the current and next-launch states. Overrides are retained when the global switch is disabled so that re-enabling restores them. Unknown IDs are informational only.

## Unified menu design (feature ID 5)

A shared rounded midnight-blue panel style, the original game's white rounded title-button sprites, gray inset-outline row sprites, and circular pause-button sprites, subtle focus outlines, cyan slider states, red destructive icons, and scalable original line icons are used by the title, scripted Slim menus (including settings, profile, online levels, save selection, quick launch and popups), gameplay pause controls, loading panels, connection feedback and editor menus. Existing layouts, input, actions, sprite-based content artwork, existing experiment eligibility, and platform-native dialogs are preserved. Feature 5 works independently from IDs 1–4, including when the original title is selected. It can be forced on or off from A/B Experiments; the global disable overrides it. The renderer uses SDL geometry without importing additional menu assets.

## Verification

Run the build-ID and manual channel Python tests, backend experiment configuration tests, C++ title layout, independent feature experiment and update manifest tests, then the platform CI builds. Test the title layout with touch, keyboard and controller. Releasing 3.0.1 to stable is a separate action.

## Quick launch drawer

The experimental title menu's Quick Launch handle opens a MenuScript bottom sheet (tap/click, swipe upward from the handle or the center of the bottom edge, or select with keyboard/controller). Swipe down from its header, use the close control, or press Back to dismiss. Valid Adventure and Hardmode saves are listed with the active slot first and go straight to their existing resume path; empty slots can be selected in the regular save selector. Full editions with online levels enabled show three recommendations rotating every 15 seconds from the complete public catalog, plus normal online and saved-custom-level browsing. The 15-second rotation uses the cached complete catalog, defers during touch/scroll gestures, and does not change saves or open the wrong level. The catalog is loaded asynchronously; offline play and save resuming do not wait for it. Lite and retired Android retain the save section without online recommendations.


## Local level server

Full editions can switch between the public server and a private LAN guest
server in General Settings → Level Server, without changing the saved
public login or the game update channel. The local mode supports browsing,
playing, saving and verified uploads without sign-in. Start the server with
`python3 server/game_server.py --local-mode --host 127.0.0.1 --port 8080`
(or bind its actual private IPv4 address for other devices). Its database is
separate and guest writes cannot overwrite or delete published levels.


### Integrated server

Select **Use Integrated Server** in General Settings → Level Server. The
game runs its own durable guest catalog in-process without Python,
an internet connection, an account, or even a loopback socket. Levels reside in
`integrated-level-server/levels` under the game save directory, separate from
the public server and the standalone Python server. Verified uploads and
browse/play/save work with the same level API. To let other devices connect,
choose **Share on LAN / Set Host Address** and enter this device's private IPv4
address and a free TCP port. Switch other devices to Join LAN Server at that
address. Stop LAN Sharing or select another server to stop the listener.
On-device access survives a failed LAN bind; on mobile keep the host game
running in the foreground. The integrated catalog is append-only for guests
and limited to 100 published levels, just like standalone local guest mode.
