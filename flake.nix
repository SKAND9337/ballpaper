{
  description = "Ballpaper — native Wayland wallpaper browser and engine";
  inputs.nixpkgs.url = "https://channels.nixos.org/nixos-unstable/nixexprs.tar.zst";
  outputs = { self, nixpkgs }: let
    systems = [ "x86_64-linux" "aarch64-linux" ];
    each = f: nixpkgs.lib.genAttrs systems (system: f nixpkgs.legacyPackages.${system});
  in {
    packages = each (pkgs: { default = pkgs.callPackage ./nix/package.nix {}; });
    devShells = each (pkgs: { default = pkgs.mkShell {
      inputsFrom = [ (pkgs.callPackage ./nix/package.nix {}) ];
      packages = with pkgs; [ python3 sway grim wtype mpvpaper ffmpeg-headless hellwal wl-clipboard ];
      shellHook = ''export BALLPAPER_LIBRARY_ASSETS_DIR="$PWD/vendor/noctalia-ui/assets"'';
    }; });
    apps = nixpkgs.lib.genAttrs systems (system: { default = {
      type = "app"; program = "${self.packages.${system}.default}/bin/ballpaper";
    }; });
  };
}
