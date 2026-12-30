# Building GenBridge

[SynthLib](https://github.com/chrispurusha/SynthLib) must be checked out beside this folder; its [build notes](https://github.com/chrispurusha/SynthLib/blob/main/Docs/build.md) say what it needs. The VST3 needs the VST3 SDK too, at
`~/Documents/vst3sdk` or `$VST3_SDK`.

    ./do-plugin                     both formats, installed; or ./do-plugin au for the Audio Unit alone
    ./do-monitor                    GenBridge Monitor, installed in /Applications
    ./do-poc                        the command line program that measures the two clocks
    ./do-uncrustify                 after any edit
    ./do-release beta               the .dmg and the Linux .tar.gz, on the Desktop

Nothing from JUCE may be copied into this repository: [why](how-it-works.md#juces-licence).
