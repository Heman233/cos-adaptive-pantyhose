# Third-party notices

## SKSE Menu Framework header

`vendor/SKSEMenuFramework/include/SKSEMenuFramework.h`

- Source: local SKSE Menu Framework 3 example header
- License: MIT
- Copyright: 2024 Thiago Kaique
- SHA256: `27D777446505FCF4D1D4D42C57BEA953962B2C17B9E028E4D55C6F6545AC5E65`
- Full license: `vendor/SKSEMenuFramework/LICENSE`

## SKEE BodyMorph interface header

`vendor/SKEE/include/IPluginInterface.h`

- Source: local RaceMenu/SKEE public interface header used by the previously validated
  AdeptivePantyhose compatibility build
- Header SHA256: `8A540CCD921A147D01509388ADB41C3417FEDEE9BF2854AF645AB747BAD73FAA`
- The header is included for ABI-compatible interface exchange and is not redistributed
  as a separate runtime DLL.

## Build dependencies

CommonLibSSE-NG, nlohmann-json, SimpleIni, spdlog and their transitive dependencies are
compile-time/link-time dependencies obtained from the pinned workspace toolchain. Their
license files remain in the corresponding package/tool directories.
