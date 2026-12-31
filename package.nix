# SmoothTalker for Speech Dispatcher, on NixOS and Sona Linux.
#
#   nix-build -E 'with import <nixpkgs> { config.allowUnfree = true; }; callPackage ./package.nix { }'
#
# What it installs:
#   bin/sd_sbtalker               the Speech Dispatcher module (linux/)
#   bin/sbtalker-say       says a text without Speech Dispatcher
#   bin/sbtalker-voice-setup   adds the voice to your own Speech Dispatcher
#   bin/sbtalker-settings  the engine's own settings
# nixos-module.nix adds the voice for everybody on a computer.
#
# License: this repository gives no license for the engine, which was rebuilt
# from a commercial program or carries data from one (README.md), so the
# package says "unfree". The files in linux/ are under the MIT license.
{ lib, stdenv, python3, coreutils, pipewire }:

stdenv.mkDerivation {
  pname = "sbtalker-speechd";
  version = "1.0.0";
  src = lib.cleanSource ./.;

  nativeBuildInputs = [ python3 ];
  dontConfigure = true;

  buildPhase = ''
    runHook preBuild
    make -j$NIX_BUILD_CORES CC=$CC libsbtalker.a
    $CC -std=gnu11 -O2 -Wall -Wextra -Ilinux -Iinclude -Isrc -Idriver -o sd_sbtalker \
      linux/sd_engine.c linux/adapter.c nvda/dll/sbtdll.c driver/sbtdrv.c libsbtalker.a -lpthread -lm
    runHook postBuild
  '';

  doCheck = true;
  checkPhase = ''
    runHook preCheck
    make -j$NIX_BUILD_CORES CC=$CC selfcheck driver-test
    python3 linux/test_module.py ./sd_sbtalker
    runHook postCheck
  '';

  installPhase = ''
    runHook preInstall
    install -Dm755 sd_sbtalker $out/bin/sd_sbtalker
    mkdir -p $out/libexec/speech-dispatcher-modules
    ln -s $out/bin/sd_sbtalker $out/libexec/speech-dispatcher-modules/sd_sbtalker
    install -Dm644 linux/sbtalker.conf $out/etc/speech-dispatcher/modules/sbtalker.conf
    for f in say settings voice-setup; do
      substitute linux/$f.sh $out/bin/sbtalker-$f \
        --subst-var-by shell ${stdenv.shell} --subst-var out \
        --subst-var-by coreutils ${coreutils} \
        --subst-var-by module sbtalker --subst-var-by command sbtalker \
        --subst-var-by title "SmoothTalker"
      chmod 755 $out/bin/sbtalker-$f
    done
    mkdir -p $out/share/applications
    substitute linux/voice-setup.desktop $out/share/applications/sbtalker-voice-setup.desktop \
      --subst-var-by command sbtalker --subst-var-by title "SmoothTalker"
    runHook postInstall
  '';

  passthru.speechdModules = [ "sbtalker" ];

  meta = {
    description = "SmoothTalker 3.5 (SBTalker, the voice of Dr. Sbaitso), an American English voice, for Speech Dispatcher";
    homepage = "https://github.com/joshknnd1982/sbtalker-c89";
    license = lib.licenses.unfree;
    platforms = [ "x86_64-linux" ];
    mainProgram = "sbtalker-say";
  };
}
