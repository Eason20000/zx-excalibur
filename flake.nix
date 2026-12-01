{
  description = "Clean-room driver bring-up for the Zhaoxin C-960 (Excalibur/CHX002)";

  inputs.nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";

  outputs =
    { self, nixpkgs }:
    let
      systems = [ "x86_64-linux" ];
      forAll = f: nixpkgs.lib.genAttrs systems (system: f nixpkgs.legacyPackages.${system});
    in
    {
      packages = forAll (pkgs: {
        default = pkgs.stdenv.mkDerivation {
          pname = "zx-excalibur";
          version = "0.1.0";
          src = ./.;
          nativeBuildInputs = [ pkgs.gnumake ];
          buildPhase = "make";
          installPhase = ''
            mkdir -p $out/bin
            cp tests/m0_probe $out/bin/zx6k-m0
            cp tests/m0_patch $out/bin/zx6k-m0-patch
            cp tests/m1_replay $out/bin/zx6k-m1
            cp tests/m1_seq $out/bin/zx6k-seq
          '';
        };
      });

      apps = forAll (pkgs: {
        default = {
          type = "app";
          program = "${self.packages.${pkgs.system}.default}/bin/zx6k-m0";
        };
      });

      devShells = forAll (pkgs: {
        default = pkgs.mkShell {
          buildInputs = [
            pkgs.gcc
            pkgs.gnumake
          ];
        };
      });
    };
}
