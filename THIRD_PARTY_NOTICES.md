# Licence and third-party notices

The root LICENSE (SPDX: 0BSD) covers the original MultiSamplomatic sampler/bridge code and original project-authored build scripts. It grants broad permission without requiring personal credit. It does **not** relicense third-party frameworks, embedded dependencies, host interfaces, screenshots of other software or sample content.

## JUCE 8.0.6

- Upstream: https://github.com/juce-framework/JUCE
- Release tag: 8.0.6
- Verified Git commit: 51a8a6d7aeae7326956d747737ccf1575e61e209
- Exact upstream source: https://github.com/juce-framework/JUCE/tree/51a8a6d7aeae7326956d747737ccf1575e61e209
- Upstream licence and list of bundled dependencies: https://github.com/juce-framework/JUCE/blob/8.0.6/LICENSE.md

JUCE's modules are dual-licensed under AGPLv3 and JUCE's separate commercial licensing terms. If distributing the compiled plug-in under the open-source route, the JUCE-linked combined work must comply with AGPLv3 and the applicable bundled dependency licences, even though the project's original source is independently available under 0BSD. A commercial JUCE licence is a separate route, subject to its terms. Do not describe a JUCE-linked binary as solely 0BSD.

A copy of the AGPLv3 licence text is provided in [licenses/AGPL-3.0.txt](licenses/AGPL-3.0.txt). JUCE's upstream licensing notice is preserved in [licenses/JUCE-8.0.6-LICENSE.md](licenses/JUCE-8.0.6-LICENSE.md); its relative links refer to the original JUCE source tree. The exact dependency tree contains its own individual notices and licence files, including the VST3 SDK included with this version. Its [SDK licence notice](licenses/JUCE-8.0.6-VST3-SDK-LICENSE.txt) offers the Steinberg licence or GPLv3 for that SDK version; the [GPLv3 text](licenses/GPL-3.0.txt) is also included.

When publishing a compiled VST3 using the open-source route, provide corresponding source for that exact binary (including this project, the exact JUCE tree and build scripts), preserve applicable notices and include the necessary licence information. The companion JUCE 8.0.6 source archive (see [release provenance](docs/RELEASE_PROVENANCE.md)) is produced from the pinned upstream commit; it is separate from this repository package. Keep it available alongside the binary release, rather than relying solely on the automatic dependency download.

Official references:
- JUCE 8 EULA: https://juce.com/legal/juce-8-licence/
- AGPLv3: https://www.gnu.org/licenses/agpl-3.0.en.html
- 0BSD: https://spdx.org/licenses/0BSD.html

## Inter typeface

`Source/ui/fonts/Inter-Regular.ttf` and `Source/ui/fonts/Inter-SemiBold.ttf` are altered versions of [Inter](https://github.com/rsms/inter) 4.1, Copyright (c) 2016 The Inter Project Authors, under the SIL Open Font License 1.1 in [licenses/INTER-OFL-1.1.txt](licenses/INTER-OFL-1.1.txt). They contain fewer characters, use digits of equal width by default and have no hinting. They are embedded in the plug-in for its new window.

## REAPER SDK interface declarations

`Source/ReaperPitchShift.h` and `Source/ReaperPitchShift.cpp` contain a reduced, altered version of two interface declarations (`IReaperPitchShift` and `IReaperHostApplication`) from the [REAPER SDK](https://github.com/justinfrankel/reaper-sdk), Copyright (C) Cockos Incorporated, under the licence in [licenses/REAPER-SDK-LICENSE.txt](licenses/REAPER-SDK-LICENSE.txt). The pitch shifting engines themselves (élastique, SoundTouch, Rubber Band and others) are part of REAPER; they are requested from the running host and are not included, linked or distributed here.

REAPER is a product of Cockos. The optional original Lua scripts call REAPER's ReaScript API; the host itself is not distributed here. The screenshots illustrate the workflow and no audio sample content is distributed.
