# Releases

Every update of `main` that changes the game becomes a release: packages for Windows, Linux and macOS on x86-64 and ARM64, with
a description, the changes and the people who made them. Nothing else starts it, neither `development` nor pull requests.

1. **Plan.** `tools/release.py plan` picks the version and writes the notes. If only documentation, tests or tools changed since
   the last release, it ends here.
2. **Build.** Each system compiles on its own kind of machine with `tools/release_build.sh`: a clean DebugUI build, the tests that
   need no game data, the package, and a start of the program from the unpacked package.
3. **Publish.** Only when all required packages are there. The release appears complete, with `SHA256SUMS`, or not at all.

| Package | Built on | Required |
| --- | --- | --- |
| Linux x86-64, ARM64 | Ubuntu 22.04 (glibc 2.35), in a container | yes |
| macOS ARM64, x86-64 | macOS 15 | yes |
| Windows x86-64 | MSYS2 UCRT64 | yes |
| Windows ARM64 | MSYS2 CLANGARM64 | no: experimental, left out with a warning when it does not build |

## The version

`VERSION` holds the first two numbers, for example `0.1`. The third counts up by itself: `v0.1.0`, `v0.1.1`, `v0.1.2`. For a bigger
step write `0.2` into `VERSION` on `development`; the next release is `v0.2.0`. `openug2 --version` and `BUILD.txt` tell which one
a package is.

## The description

The text at the top of a release is the text of the pull request that merged `development` into `main`. Write there what the
version brings. Its title becomes the release's name too, unless it is a plain "Merge development into main".

Below it the notes list by themselves: every merged pull request with its author, the changes that came without one, everybody who
contributed, and who did so for the first time. To see them before a release:

```sh
python3 tools/release.py plan --out /tmp/notes && cat /tmp/notes/notes.md
```

A published release can still be edited on GitHub.

## Switching it on

The workflow waits in `.github/workflows-disabled/release.yml`. Somebody with the right to change workflows moves it once:

```sh
git checkout development && git pull
mkdir -p .github/workflows
git mv .github/workflows-disabled/release.yml .github/workflows/release.yml
git commit -m "Switch the release workflow on" && git push
```

Then allow Actions in the repository's settings (Settings, Actions, General). The merge of `development` into `main` that brings
the file makes the first release. Later changes to the scripts in `tools/` need no change to the workflow.

## When something fails

- A machine or a download failed: open the run and choose *Re-run failed jobs*. No version is lost, the number is only taken when
  the release appears.
- The build or a test failed: fix it on `development` and merge again. The next release contains everything since the last one.
- A bad release: delete the release and its tag on GitHub, or fix the fault and release the next version. Published packages are
  never replaced by the workflow.

`python3 -m unittest discover -s tools -p release_test.py` checks version choice, notes and publication on an invented repository.
