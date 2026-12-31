SmoothTalker on Linux
=====================

SmoothTalker 3.5 (SBTalker, the voice of Dr. Sbaitso), an American English voice, as a voice for Speech Dispatcher: for
Linda and Orca, and every program that speaks through Speech Dispatcher.
Made for Sona Linux and NixOS, on 64-bit Intel and AMD computers.

Install it from a release: download the .nix-closure.xz file, then

    xz -dc FILE.nix-closure.xz | sudo nix-store --import
    nix profile add STORE-PATH

STORE-PATH is the line in the release's .store-path.txt file. Or build it from
this repository's folder:

    nix-build -E 'with import <nixpkgs> { config.allowUnfree = true; }; callPackage ./package.nix { }'

Then add the voice for yourself, and hear it:

    sbtalker-voice-setup
    spd-say -o sbtalker "Hello"

sbtalker-voice-setup --remove takes it out again. Without Speech Dispatcher:

    sbtalker-say "Hello"
    sbtalker-say --voices

Files: sd_engine.c is the Speech Dispatcher module, the same in every engine's
repository; adapter.c connects this engine to it. test_module.py checks the
module the way the server talks to it, test_server.sh through a real server.

License: the files in this folder are under the MIT license. That does not
cover the engine; see the README at the top of the repository.
