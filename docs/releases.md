# Releases

Tags and release names use the version only, such as `v0.11`. The launcher's
updater compares versions as numbers, so every release has to be higher than
the last one: `v0.11` comes after `v0.10`, and `v0.2` would count as older.

Releases stay marked as prereleases while the games are still being tested.

## Publishing one

1. Write the notes as `docs/releases/<version>.md`. The first line, without its
   `# `, becomes the release's title.
2. Start the **Release** workflow from the Actions tab, or with
   `gh workflow run release.yml -f tag=<version>`. It makes the tag on the
   commit the run starts from. Untick *Publish* to build and test the three
   downloads without publishing them.
3. The workflow builds the Windows, Linux and macOS zips. Each holds NativeTM,
   the recompiler, each game's settings, the release notes and a C compiler
   (Zig 0.13.0). Nothing from the games is ever included.
4. Once it has published, the **Prune releases** workflow deletes every other
   release and tag, so only the newest one is left.
5. Point the download badges and the release note link in the README at the new
   version.

Players on an earlier version are offered the new one by the launcher's
updater.
