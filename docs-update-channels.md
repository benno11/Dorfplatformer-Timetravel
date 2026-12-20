# Update channels

Open Settings → Updater and choose **Use stable**, **Use prerelease**, or
**Use nightly**, then check for updates. The selection is saved separately in
the edition's user preferences and survives installation updates.
`update_channel` in `assets/config.json` sets the default for new users. The game, sandbox updater and
Windows tray resolve the same setting. `stable` remains the default and uses
`update_manifest_url` (or the legacy `windows_update_manifest_url`). Unknown
channels do not fall back to a different channel.

Nightly selects the newest successfully packaged build from `main` or `nightly`
for the current operating system, architecture and full/lite edition. Each
platform job publishes independently, so a failed Windows build does not block
an Android update. Pull requests and agent branches cannot publish channels.
Android publishes ABI-specific release APKs under its shared `android-universal`
channel tag; the manifest selects the matching architecture and excludes debug APKs; iOS uses the device IPA, never a simulator package.
Platforms with no build have no channel download rather than another OS's file.

Prerelease is a fixed weekly snapshot. The anchor is **2026-11-10 00:00 UTC**
(01:00 in Berlin), recurring every Tuesday. The promoter chooses the latest
successful build completed at or before that week's cutoff for each target.
The scheduled workflow can run late without changing the cutoff. Repeating it
reuses the stored snapshot. With no qualifying build, the previous pin remains;
there is no fabricated historical November 10 build. After enabling this
workflow, the first new snapshot can only include builds actually published
before its cutoff. Run “Weekly prerelease snapshot” manually to reconcile the
current week after enabling it.

Packages live at build-specific release URLs. Each channel exposes a separate
`update-manifest.json` release asset, including its build ID, commit and package
URL. Weekly dated snapshot releases retain the selected manifest. Do not delete
build releases referenced by snapshots. Git branches hold source; these release
manifests select the packages offered by the updater.

CI stamps the edition into the packaged config. Builds from `nightly` and
`prerelease` default to their respective channel. Existing downgrade protection remains: selecting
an older prerelease after a newer nightly does not install the older bundle.
The Linux/Android/iOS updater opens the package download using the existing OS
flow; Windows uses its existing installer handoff.

## Checks

```sh
python3 -m unittest discover -s comp -p test_update_channels.py
c++ -std=c++17 -Isrc -Ithird_party tests/UpdateManifestTest.cpp -o /tmp/update_manifest_test
/tmp/update_manifest_test
```

## SideStore source selection

Run **Publish SideStore source** in GitHub Actions and choose the
`selection_mode` input:

- `updater` (default): read the current `stable-ios-arm64-full`,
  `prerelease-ios-arm64-full`, and `nightly-ios-arm64-full` updater manifests.
  Stable first checks the deployed stable API manifest and requires its iOS
  URL and build ID to agree with the platform manifest. Without a stable iOS
  package, publish an empty stable feed rather than substituting another channel.
  For available packages, download the exact referenced
  public device IPA for each, and verify the release commit, asset size and
  SHA-256 digest. The SideStore sources retain their existing URLs. The IPA's
  Info.plist supplies the actual app version and build number. Older nightly
  and manually pinned stable/prerelease manifests which mistakenly record the
  release/run number instead of an overridden build ID produce a warning
  and use the verified IPA build. Other mismatches still fail publication.
  Manual promotion now reads the verified device IPA's actual build ID before
  publishing manifests, so re-pinning the same source corrects the updater.
- `automatic`: retain the original workflow-run and weekly snapshot selection
  for nightly and prerelease; stable still follows the game updater.

Scheduled, build-triggered and channel-promotion-triggered publications use
`updater` mode. Stable: `/stable/source.json`; prerelease: `/prerelease/source.json`;
nightly: `/nightly/source.json`. The original `/source.json` remains a nightly alias.
No updater channel or stable release is modified by this workflow.

## Cleanup old release packages

In Actions, select **Cleanup draft releases and nightly builds**, then **Run
workflow** on main. Leave apply unchecked for a read-only preview. The log lists
release IDs, tags and total asset size. After reviewing it, run again with apply
checked to delete eligible releases. The default retention window is six hours
since the most recent asset upload or release creation; the minimum is six hours.

Actual drafts (including duplicate draft tags) and old unreferenced
`build-<run>-<attempt>-<target>-<edition>` platform prereleases and legacy
`sidestore-build-<id>` iOS mirrors are eligible. Published release candidates
and stable releases, floating channel releases, historical weekly pins,
SideStore selection releases, and packages referenced by their manifests,
the stable API, live SideStore sources or the scheduled release plan are kept.
Enable `include_old_snapshots` to also consider dated platform snapshots from
earlier weeks and their otherwise unreferenced packages. This is off by default
because those historical snapshots are normally retained. The current weekly
snapshot and all known referenced releases remain protected.
The script refuses to apply if release publishers are active, a required
reference source cannot be read, or the deletion plan changes. Only release
objects and their assets are removed; Git tags, branches, Actions artifacts and
workflow history are not deleted. Links outside the known reference sources
are not tracked, so review the preview before applying.

## Independent feature A/B experiments (3.0.1+)

The **Update stable** workflow publishes the same stable game build to all installations. Use **Update feature experiment** to update a numeric feature ID's rollout percentage without downloading a newer game build. ID 1 is the new title screen (5% initially); each additional ID gets a separate persisted random installation bucket, so players can receive multiple experiments simultaneously. The configuration is cached offline and an online refresh applies on the next launch. Unknown IDs do not download or execute code. Legacy staged-release metadata remains readable for older configurations, but stable publication no longer emits a staged build. See [3.0.1 development](docs/UPDATE_3_0_1.md).
