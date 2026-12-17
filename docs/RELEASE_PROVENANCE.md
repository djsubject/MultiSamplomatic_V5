# Release 2 provenance

Release 2 Alpha 3 source ZIP SHA-256: `b20315850c9838799e31a2fca362c59a77afd67e4dce8d16e43dbacf69269f6e`. All four C++ files and three Lua scripts match byte-for-byte. CMake differs only in project version (5.0.0 to 5.0.1). See BASELINE_SHA256.txt for candidate checksums.

Dependency: JUCE 8.0.6, commit `51a8a6d7aeae7326956d747737ccf1575e61e209`.

Companion asset: `JUCE_8.0.6_Corresponding_Source.tar.gz` — unmodified tracked upstream tree exported with `git archive` from that exact commit. Its SHA-256 is:

`8e0d9d262ca3be4b3b12b1c6a06e5f90a89370b85c97a9ce3e966018593cd857`

Keep the dependency source archive available as a release asset with the corresponding project source and any distributed compiled binary. It need not be committed into the project repository. The license notices and third-party information are in the root and licenses directory.

Identity retained: MultiSamplomatic V5, Subject Audio, OAtl, Msv6, com.openaudiotools.multisamplomatic.v4alpha3. Version 5.0.1. Final Windows compilation and host smoke test passed (user-reported).
