# Release provenance and verification

The release package uses the original V5 Beta 2A as its source baseline. All four C++ files, all three Lua scripts and CMakeLists.txt were compared byte-for-byte to the original Beta 2A ZIP and match exactly. See BASELINE_SHA256.txt for the per-file checksums; use `sha256sum -c docs/BASELINE_SHA256.txt` in the project root on systems with that command.

Original Beta 2A ZIP SHA-256:

`a53806f62c10404f0f4878125ced64dd3eb9ae287071b67d90fe492b50c8c270`

Dependency: JUCE 8.0.6, commit `51a8a6d7aeae7326956d747737ccf1575e61e209`.

Companion asset: `JUCE_8.0.6_Corresponding_Source.tar.gz` — unmodified tracked upstream tree exported with `git archive` from that exact commit. Its SHA-256 is:

`8e0d9d262ca3be4b3b12b1c6a06e5f90a89370b85c97a9ce3e966018593cd857`

Keep the dependency source archive available as a release asset with the corresponding project source and any distributed compiled binary. It need not be committed into the project repository. The license notices and third-party information are in the root and licenses directory.

Identity retained from V5 Beta 2A: product MultiSamplomatic V5; vendor Subject Audio; version 5.0.0; manufacturer code OAtl; plug-in code Msv6; bundle identifier com.openaudiotools.multisamplomatic.v4alpha3. Legacy bridge/preferences paths remain as-is.

Package validation: source equality, archive integrity, documentation paths and build configuration references checked. No new compiled build or host test was performed during packaging. The original V5 Beta 2A was tested on Windows/REAPER by the creator; the updated packaging and any target-platform binaries should pass RELEASE_SMOKE_TEST.md before public distribution.
