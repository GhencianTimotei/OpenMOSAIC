# Parts by others

| Part | From | Licence |
|---|---|---|
| `openmosaic/sdk-patches/luban-lite.patch` and `..._defconfig`: changes to files of the SDK | [Luban-lite](https://github.com/artinchip/luban-lite), Copyright ArtInChip Technology Co., Ltd, and the projects it contains (RT-Thread, CherryUSB) | Apache License 2.0; the change to `tools/scripts/elf_parse.py`: GPL 2.0 or later (a build script, not part of the firmware) |
| `openmosaic/src/ui/om_fonts.c`: letters drawn from Roboto | Google | [Apache License 2.0](https://www.apache.org/licenses/LICENSE-2.0) |
| `app/ios`, `app/macos`: project templates | [Flutter](https://github.com/flutter/flutter) | BSD 3-Clause |

The built firmware contains the SDK, and the built app contains Flutter and its packages, under their own licences. The app is built with the packages in `app/pubspec.lock`.

`openmosaic/include/vst2` was written for this project from the publicly known interface and contains no Steinberg code. VST is a trademark of Steinberg Media Technologies GmbH.
