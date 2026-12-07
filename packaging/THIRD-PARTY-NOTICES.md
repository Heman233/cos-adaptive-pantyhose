# Third-Party Notices

## Adjustable Pantyhose

Copyright (C) 2026 Cos Adaptive Pantyhose contributors.

The project is licensed under GNU GPL version 3 or later
(`GPL-3.0-or-later`). The complete license text is provided as `LICENSE.txt`.
Corresponding source and build configuration:

```text
https://github.com/Heman233/cos-adaptive-pantyhose
```

The Nexus archive intentionally contains only runtime files, this notice, and
the complete license material. User documentation, developer tools, tests, and
evidence reports are maintained in the GitHub repository. Development build
artifacts such as the PDB are not part of the Nexus archive and are not required
at runtime.

## CommonLibSSE-NG

- Version: `7.5.4`
- Commit: `c5424463bba9af0d75cde8640ba7ddd4cacb9e39`
- Upstream: `https://github.com/alandtse/CommonLibSSE-NG`
- License: `GPL-3.0-or-later` with the Modding Exception and the GPL-3.0 Linking
  Exception (with Corresponding Source).
- Full text in this package:
  - `LICENSES/CommonLibSSE-NG/COPYING.txt`
  - `LICENSES/CommonLibSSE-NG/EXCEPTIONS.md`
  - `LICENSES/CommonLibSSE-NG/LICENSE-MIT.txt`
  - `LICENSES/CommonLibSSE-NG/README.md`

CommonLibSSE-NG states that a plugin statically linking it forms a combined work and
must itself be licensed under GPL-3.0-or-later or another GPL-compatible license.

## SKSE Menu Framework header

- File: `vendor/SKSEMenuFramework/include/SKSEMenuFramework.h`
- License: MIT
- Copyright: 2024 Thiago Kaique
- Header SHA256: `27D777446505FCF4D1D4D42C57BEA953962B2C17B9E028E4D55C6F6545AC5E65`
- Full license in this package:
  `LICENSES/SKSEMenuFramework/LICENSE.txt`

## SKEE BodyMorph interface header

- File: `vendor/SKEE/include/IPluginInterface.h`
- Purpose: ABI-compatible SKEE interface exchange.
- Header SHA256: `8A540CCD921A147D01509388ADB41C3417FEDEE9BF2854AF645AB747BAD73FAA`
- The header is not accompanied by a separate runtime DLL in this package.

## Other build dependencies

`nlohmann-json`, `SimpleIni`, `spdlog` and their transitive dependencies are obtained
through the pinned vcpkg baseline recorded in `vcpkg.json`. Their license terms remain
in effect; this notice does not relicense those components. The stored copyright texts
for direct dependencies are included under `LICENSES/vcpkg/`.
