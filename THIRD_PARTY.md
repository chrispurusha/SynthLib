# Third-Party Software

SynthLib bundles the following third-party libraries in `ThirdParty/`, as git submodules except miniaudio, which is one file. Not all are used by every consuming project — see each project's README for which apply.

---

## GLFW

- **Description**: A multi-platform library for creating windows with OpenGL/Vulkan contexts and managing input, events, and more.
- **Website**: [https://www.glfw.org](https://www.glfw.org)
- **Source Code**: [https://github.com/glfw/glfw](https://github.com/glfw/glfw)
- **License**: [Zlib/libpng License](https://www.glfw.org/license.html)

> GLFW is provided under the zlib/libpng license, a permissive license that allows modification and redistribution under almost any terms, including commercial use. No attribution is legally required, but is appreciated.

---

## FreeType 2

- **Description**: A freely available font engine that can load, hint, and render many font formats including TrueType, OpenType, Type 1, and others.
- **Website**: [https://freetype.org](https://freetype.org)
- **Source Code**: [https://github.com/freetype/freetype](https://github.com/freetype/freetype)
- **License**: [FreeType License](https://freetype.org/license.html) (BSD-style with optional GPLv2 alternative)

> This project uses **FreeType 2**, the actively maintained version of FreeType. It is dual-licensed under a BSD-style FreeType License and optionally GPLv2. The BSD-style license is compatible with both open-source and proprietary software, and it does not impose copyleft restrictions.

---

## libusb

- **Description**: A cross-platform library that provides generic access to USB devices, allowing user-space applications to communicate with USB hardware without kernel-mode drivers.
- **Website**: [https://libusb.info](https://libusb.info)
- **Source Code**: [https://github.com/libusb/libusb](https://github.com/libusb/libusb)
- **License**: LGPL v2.1
- **Used by**: G2Alike

> libusb is licensed under the GNU Lesser General Public License v2.1, which permits both open-source and proprietary use as long as modifications to the library itself are released under the same license. Applications may link to it without being subject to full GPL copyleft provisions.

---

## miniaudio

- **Description**: A single-file audio playback and capture library.
- **Website**: [https://miniaud.io](https://miniaud.io)
- **Source Code**: [https://github.com/mackron/miniaudio](https://github.com/mackron/miniaudio) - vendored as `ThirdParty/miniaudio/miniaudio.h` (0.11.25)
- **License**: Public domain (Unlicense) or MIT No Attribution, at the user's choice
- **Used by**: Linux builds, for audio devices

---

For detailed license terms, please refer to the license files provided with each library or visit their official license pages.
