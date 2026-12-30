# SynthLib

A shared C/C++ library for synthesizer editor applications. Common code and third-party dependencies extracted from the editor projects to avoid duplication and keep behaviour consistent across them.

It is free and open source. Donations are gratefully received: see [Support](#support).

## Projects using SynthLib

- [G2Alike](https://github.com/chrispurusha/G2Alike) — Nord G2 modular synthesizer editor
- [EmuUtility](https://github.com/chrispurusha/EmuUtility) — utility for E-mu samplers
- [SynthPatchLibEdit](https://github.com/chrispurusha/SynthPatchLibEdit) — editor and librarian for hardware synthesizers
- ...and more in my repo list

## Structure

```
SynthLib/
  src/           — shared C/C++ source files
  audio/         — CoreAudio device access and a ring buffer
  plugin/        — the VST3 and Audio Unit wrappers
  ThirdParty/    — submodules: glfw, freetype, libusb
  do-build       — the one build; everything lands in build/
```

## Using SynthLib in a project

Clone it beside the project, run `./do-build`, and link `build/libSynthLib.a`. One build serves every project: nothing in the library is specific to one, and what differs is passed in at run time. See [Docs/build.md](Docs/build.md).

## Support

If this is useful to you, you can [buy me a coffee](https://www.buymeacoffee.com/chrispurusha).

## Licence

GNU General Public License v3. See [LICENSE](./LICENSE).

## Working with LLMs

Development started as a solo project. As the project has evolved, I've recently incorporated LLM-assisted development into the workflow, using it as a tool for research, coding, debugging, and experimentation.
