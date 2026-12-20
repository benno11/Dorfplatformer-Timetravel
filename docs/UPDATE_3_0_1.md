# Dorfplatformer Timetravel 3.0.1 — development

3.0.0 is development-complete, not yet published to stable. Its immutable build 500 release plan remains unchanged.

## Changes in development

- New MenuScript title layout in `assets/menus/title.menu`: Play and Edit are centered, Settings is in the top-left, and version/build and copyright labels are scripted. The title logo now uses a decorative MenuScript `image` component with separate full/Lite atlas frames. Images respect layout and aspect ratio and never take control focus or execute actions. Lite or retired Android mode retains the centered Play button without Edit.
- Build IDs use the workflow creation time in UTC, as integer Unix epoch seconds. Every game platform/edition uses the same value, including reruns; the launcher's independent date-based identity remains independent. The legacy 3.0.0 build 500 override remains intact. The game no longer lists the separate build timestamp and timezone in About.
- 3.0.1 is published to **all** stable users when explicitly released, with the same game build and packages for both groups. Only the main-menu experience is A/B tested: initially 5% get the new MenuScript title (including the Quick Launch drawer), and 95% retain the original 3.0.0 title layout, logo placement, Settings/Play/Editor row and footer.
 
Each edition's game save root stores an anonymous installation bucket 0–9999 in `main-menu-ab-bucket.txt`. Buckets 0–499 use the new menu at 5%; all others use the classic menu. The assignment is independent of the updater and remains stable across updates; deleting the cohort file or reinstalling without existing data may reassign it. Invalid or unwritable buckets use the classic menu. No login or telemetry is required.

The **Update stable** workflow now publishes the selected build to everyone. Use the separate **Update main menu experiment** workflow to set 0–100% independently of releases (0 disables the new title; 100 enables it for every successfully enrolled installation). It updates only the dedicated feature percentage file in Dorfplatformer-API, not the update manifest, SideStore source, minimum build, or pinned packages. The game loads the last valid cached percentage at startup, defaulting to 5%, and refreshes it asynchronously in public-server mode; changes apply on the next launch after a successful refresh. Offline/integrated/LAN and retired Android retain their last valid percentage (or 5%). The current menu never changes mid-session. The 3.0.0 scheduled publication and minimum build 500 remain unchanged.

## Verification

Run the build-ID and manual channel Python tests, C++ title layout, menu experiment and update manifest tests, then the platform CI builds. Test the title layout with touch, keyboard and controller. Releasing 3.0.1 to stable is a separate action.

## Quick launch drawer

The experimental title menu's Quick Launch handle opens a MenuScript bottom sheet (tap/click, swipe upward from the handle or the center of the bottom edge, or select with keyboard/controller). Swipe down from its header, use the close control, or press Back to dismiss. Valid Adventure and Hardmode saves are listed with the active slot first and go straight to their existing resume path; empty slots can be selected in the regular save selector. Full editions with online levels enabled show three rotating daily recommendations from the complete public catalog, plus normal online and saved-custom-level browsing. The catalog is loaded asynchronously; offline play and save resuming do not wait for it. Lite and retired Android retain the save section without online recommendations.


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
