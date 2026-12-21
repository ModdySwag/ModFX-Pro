# Third-party notices

ModFX Pro embeds the following font files in its binary (for the custom UI
typefaces). They are shipped unmodified and are redistributed under the SIL
Open Font License, Version 1.1, which requires this notice and the licence
text to accompany them.

## Fonts

| File in `Assets/Fonts` | Family | Copyright |
| --- | --- | --- |
| `BarlowCondensed-Medium.ttf` | Barlow Condensed Medium | Copyright 2017 The Barlow Project Authors (https://github.com/jpt/barlow) |
| `BarlowCondensed-SemiBold.ttf` | Barlow Condensed SemiBold | Copyright 2017 The Barlow Project Authors (https://github.com/jpt/barlow) |
| `BarlowCondensed-Bold.ttf` | Barlow Condensed Bold | Copyright 2017 The Barlow Project Authors (https://github.com/jpt/barlow) |
| `IBMPlexMono-Medium.ttf` | IBM Plex Mono Medium | Copyright 2017 IBM Corp. All rights reserved. |
| `IBMPlexMono-SemiBold.ttf` | IBM Plex Mono SemiBold | Copyright 2017 IBM Corp. All rights reserved. |

Each font file carries the same copyright and licence statement in its own
`name` table (IDs 0, 13, 14).

## SIL Open Font License, Version 1.1

```
SIL OPEN FONT LICENSE Version 1.1 - 26 February 2007

PREAMBLE
The goals of the Open Font License (OFL) are to stimulate worldwide
development of collaborative font projects, to support the font creation
efforts of academic and linguistic communities, and to provide a free and
open framework in which fonts may be shared and improved in partnership
with others.

The OFL allows the licensed fonts to be used, studied, modified and
redistributed freely as long as they are not sold by themselves. The
fonts, including any derivative works, can be bundled, embedded,
redistributed and/or sold with any software provided that any reserved
names are not used by derivative works. The fonts and derivatives,
however, cannot be released under any other type of license. The
requirement for fonts to remain under this license does not apply
to any document created using the fonts or their derivatives.

DEFINITIONS
"Font Software" refers to the set of files released by the Copyright
Holder(s) under this license and clearly marked as such. This may
include source files, build scripts and documentation.

"Reserved Font Name" refers to any names specified as such after the
copyright statement(s).

"Original Version" refers to the collection of Font Software components as
distributed by the Copyright Holder(s).

"Modified Version" refers to any derivative made by adding to, deleting,
or substituting -- in part or in whole -- any of the components of the
Original Version, by changing formats or by porting the Font Software to a
new environment.

"Author" refers to any designer, engineer, programmer, technical
writer or other person who contributed to the Font Software.

PERMISSION & CONDITIONS
Permission is hereby granted, free of charge, to any person obtaining
a copy of the Font Software, to use, study, copy, merge, embed, modify,
redistribute, and sell modified and unmodified copies of the Font
Software, subject to the following conditions:

1) Neither the Font Software nor any of its individual components,
in Original or Modified Versions, may be sold by itself.

2) Original or Modified Versions of the Font Software may be bundled,
redistributed and/or sold with any software, provided that each copy
contains the above copyright notice and this license. These can be
included either as stand-alone text files, human-readable headers or
in the appropriate machine-readable metadata fields within text or
binary files as long as those fields can be easily viewed by the user.

3) No Modified Version of the Font Software may use the Reserved Font
Name(s) unless explicit written permission is granted by the corresponding
Copyright Holder. This restriction only applies to the primary font name as
presented to the users.

4) The name(s) of the Copyright Holder(s) or the Author(s) of the Font
Software shall not be used to promote, endorse or advertise any
Modified Version, except to acknowledge the contribution(s) of the
Copyright Holder(s) and the Author(s) or with their explicit written
permission.

5) The Font Software, modified or unmodified, in part or in whole,
must be distributed entirely under this license, and must not be
distributed under any other license. The requirement for fonts to
remain under this license does not apply to any document created
using the Font Software.

TERMINATION
This license becomes null and void if any of the above conditions are
not met.

DISCLAIMER
THE FONT SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO ANY WARRANTIES OF
MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT
OF COPYRIGHT, PATENT, TRADEMARK, OR OTHER RIGHT. IN NO EVENT SHALL THE
COPYRIGHT HOLDER BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY,
INCLUDING ANY GENERAL, SPECIAL, INDIRECT, INCIDENTAL, OR CONSEQUENTIAL
DAMAGES, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
FROM, OUT OF THE USE OR INABILITY TO USE THE FONT SOFTWARE OR FROM
OTHER DEALINGS IN THE FONT SOFTWARE.
```

## Framework and SDK

- **JUCE 9.0.4** — Copyright (c) Raw Material Software Limited. JUCE is dual-licensed under the GNU Affero General Public License v3 (AGPLv3) and a commercial JUCE licence. This ModFX Pro release is distributed under AGPL-3.0-only; the full licence is in `LICENSE`. JUCE is fetched at the pinned 9.0.4 tag by `CMakeLists.txt` and is not otherwise modified. Upstream source and licence: https://github.com/juce-framework/JUCE/tree/9.0.4 and https://juce.com/legal/juce-9-licence/.
- **Steinberg VST3 SDK 3.8.0** — Copyright Steinberg Media Technologies GmbH. The VST 3 SDK is distributed under the MIT licence and is included through JUCE's `juce_audio_processors` module. Upstream: https://github.com/steinbergmedia/vst3sdk.
- JUCE also bundles third-party libraries. Their versions, copyright notices and licences are listed in JUCE's SPDX software bill of materials at https://github.com/juce-framework/JUCE/blob/9.0.4/JUCE.spdx.json; those components are used under their respective compatible licences.

## Redistributable runtime

The Windows installer embeds Microsoft's **Visual C++ 2015-2022 x64 Redistributable** (`vc_redist.x64.exe`) from the Visual Studio installation, and installs it only when the x64 runtime is absent. It is Microsoft software under the Microsoft Visual Studio licence terms; it is not part of ModFX Pro's AGPL-licensed source. The portable/zip build does not bundle it: install the same Microsoft redistributable or run the Setup once if the runtime is missing.

