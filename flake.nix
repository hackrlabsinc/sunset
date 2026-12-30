{
  description = "Image editor and vector illustrator";

  inputs = {
    nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";
    blood-nix = {
      url = "github:grisetio/blood-nix";
      inputs.nixpkgs.follows = "nixpkgs";
    };
  };

  outputs = {
    self,
    nixpkgs,
    blood-nix,
  }: let
    inherit (nixpkgs) lib;
    version = lib.head (builtins.match ".*\n    version: \"([^\"]+)\".*" (builtins.readFile ./app/package.blood));
    forAllSystems = lib.genAttrs (builtins.attrNames blood-nix.packages);

    # What a build or shell needs to compile Blood's `ui` package, `lettering` and `files`.
    toolchain = system: let
      pkgs = nixpkgs.legacyPackages.${system};
      fileLibraries = with pkgs; [lcms2 libheif libjpeg libwebp zlib];
      uiLibraries = with pkgs; [
        fontconfig
        freetype
        harfbuzz
        libxcb
        libxkbcommon
        wayland
        blood-nix.packages.${system}.blood-ui
      ];
      nativeLibraries = uiLibraries ++ fileLibraries;
      headers = map (library: "${lib.getDev library}/include") nativeLibraries;

      # Blood only lets a fetched package read system headers that sit beside the
      # compiler (anomalyco/blood#1775), so copy the ones the packages need there.
      clang = (blood-nix.lib.${system}.selectBlood {src = ./.;}).cc.overrideAttrs (previous: {
        postFixup =
          previous.postFixup
          + ''
            for headers in ${toString headers}; do
              cp -rL --no-preserve=mode "$headers"/. "$out/include/"
            done
            cp -r "$out"/include/freetype2/. "$out"/include/harfbuzz/. "$out/include/"
          '';
      });
    in
      if pkgs.stdenv.hostPlatform.isLinux
      then {
        # Library outputs only: the `dev` outputs would add refused header paths.
        buildInputs = map lib.getLib nativeLibraries;
        BLOOD_CC = "${clang}/bin/clang";
      }
      else {buildInputs = fileLibraries;};

    # Draws `sans-serif` as Inter and `monospace` as Geist Mono on Linux.
    fontsConf = pkgs:
      pkgs.writeText "sunset-fonts.conf" ''
        <?xml version="1.0"?>
        <!DOCTYPE fontconfig SYSTEM "fonts.dtd">
        <fontconfig>
          <include ignore_missing="yes">/etc/fonts/fonts.conf</include>
          <dir>${pkgs.inter}/share/fonts</dir>
          <dir>${pkgs.geist-font}/share/fonts</dir>
          <match target="pattern">
            <test qual="any" name="family"><string>sans-serif</string></test>
            <edit name="family" mode="prepend_first" binding="strong"><string>Inter</string></edit>
          </match>
          <match target="pattern">
            <test qual="any" name="family"><string>monospace</string></test>
            <edit name="family" mode="prepend_first" binding="strong"><string>Geist Mono</string></edit>
          </match>
        </fontconfig>
      '';
  in {
    packages = forAllSystems (system: let
      pkgs = nixpkgs.legacyPackages.${system};
    in {
      default = blood-nix.lib.${system}.buildBloodPackage ({
          pname = "sunset";
          inherit version;
          src = ./.;
          entry = "sunset.main";
          doLint = true;
          meta = {
            mainProgram = "sunset";
            license = lib.licenses.gpl3Plus;
          };
        }
        // lib.optionalAttrs pkgs.stdenv.hostPlatform.isLinux {
          nativeBuildInputs = [pkgs.makeWrapper];
          # The build has no fonts of its own, and tests lay out text.
          FONTCONFIG_FILE = fontsConf pkgs;
          postFixup = ''
            for program in "$out"/bin/*; do
              wrapProgram "$program" \
                --set-default FONTCONFIG_FILE ${fontsConf pkgs}
            done
          '';
        }
        // toolchain system);
    });

    checks = forAllSystems (system: {inherit (self.packages.${system}) default;});

    apps = forAllSystems (system: let
      pkgs = nixpkgs.legacyPackages.${system};
      # Runs `text` from the root of the checkout, in the development shell.
      command = name: description: runtimeInputs: text: {
        type = "app";
        program = lib.getExe (pkgs.writeShellApplication {
          name = "sunset-${name}";
          inherit runtimeInputs;
          text = ''
            if [ ! -f workspace.blood ]; then
              echo "Run this from the root of the sunset checkout." >&2
              exit 1
            fi
            if [ -z "''${SUNSET_DEV_SHELL:-}" ]; then
              export SUNSET_DEV_SHELL=1
              exec nix develop --command "$0" "$@"
            fi
            ${text}
          '';
        });
        meta.description = description;
      };
    in {
      dev = command "dev" "Open Sunset and rebuild it on every save" [pkgs.fswatch] (builtins.readFile ./dev.sh);
      build = command "build" "Build Sunset into result/sunset" [] ''
        mkdir -p result
        exec blood build sunset.main -o result/sunset "$@"
      '';
      test = command "test" "Run the tests" [] ''exec blood test "$@"'';
      lint = command "lint" "Check for mistakes and dead code" [] ''exec blood lint "$@"'';
      check = command "check" "Check types, lints and tests" [] ''
        blood check
        blood lint
        blood test
      '';
    });

    devShells = forAllSystems (system: let
      pkgs = nixpkgs.legacyPackages.${system};
    in {
      default = blood-nix.lib.${system}.mkDevShell ({src = ./.;}
        // toolchain system
        // lib.optionalAttrs pkgs.stdenv.hostPlatform.isLinux {
          FONTCONFIG_FILE = fontsConf pkgs;
        });
    });

    formatter = forAllSystems (system: blood-nix.formatter.${system});
  };
}
