# Dorfplatformer Timetravel 3.0.1 — development

3.0.0 is development-complete, not yet published to stable. Its immutable build 500 release plan remains unchanged.

## Changes in development

- New MenuScript title layout in `assets/menus/title.menu`: Play and Edit are centered, Settings is in the top-left, and version/build and copyright labels are scripted. The title logo now uses a decorative MenuScript `image` component with separate full/Lite atlas frames. Images respect layout and aspect ratio and never take control focus or execute actions. Lite or retired Android mode retains the centered Play button without Edit.
- Build IDs use the workflow creation time in UTC, as integer Unix epoch seconds. Every game platform/edition uses the same value, including reruns; the launcher's independent date-based identity remains independent. The legacy 3.0.0 build 500 override remains intact. The game no longer lists the separate build timestamp and timezone in About.
- Stable testing starts with a 5% staged rollout after 3.0.0 is public. In the **Update stable** workflow, select the published source draft tag and percentage: 5 starts, higher percentages expand the same cohort, 0 removes the candidate, and 100 promotes it to the ordinary stable pins. This is manual promotion, not automatic publication. A candidate may not be older than or equal to public stable.

Each rollout-aware client stores a random integer 0–9999 in `update-rollout-bucket.txt` alongside its existing update channel preference, with no account or personal identifier. The same edition on a device keeps its assignment as the percentage grows. A 5% rollout accepts 0–499. The default stable manifest and platform pins remain unchanged until 100%. Nightly/pre-release are separate. Missing compatible candidate packages fall back to ordinary stable. Cancelling removes the offer; it does not downgrade installations.

Older shipped 3.0.0 game clients and older launchers cannot interpret the staged metadata. Updated Windows/Linux launchers can enroll installations of 3.0.0; older clients and public SideStore source stay on the full stable release until promotion. Mobile clients may test through prerelease before promotion. Do not enforce the candidate build as the server minimum during the rollout.

## Verification

Run the build-ID and manual channel Python tests, C++ title layout and update manifest tests, then the platform CI builds. Test the title layout with touch, keyboard and controller. Releasing 3.0.1 to stable is a separate action.

## Quick launch drawer

The title menu's Quick Launch handle opens a MenuScript bottom sheet (tap/click, swipe upward from the handle or the center of the bottom edge, or select with keyboard/controller). Swipe down from its header, use the close control, or press Back to dismiss. Valid Adventure and Hardmode saves are listed with the active slot first and go straight to their existing resume path; empty slots can be selected in the regular save selector. Full editions with online levels enabled show three rotating daily recommendations from the complete public catalog, plus normal online and saved-custom-level browsing. The catalog is loaded asynchronously; offline play and save resuming do not wait for it. Lite and retired Android retain the save section without online recommendations.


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
