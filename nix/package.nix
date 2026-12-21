{ lib, stdenv, meson, ninja, pkg-config, wayland-scanner, wayland, wayland-protocols,
  libglvnd, freetype, fontconfig, cairo, pango, harfbuzz, libxkbcommon, glib,
  nlohmann_json, tomlplusplus, libwebp, libjpeg, libpng, zlib, stb, fetchFromGitHub, autoAddDriverRunpath, makeWrapper,
  ffmpeg-headless, libpulseaudio, yt-dlp, hellwal, curl, libsecret, wl-clipboard, xdg-utils, dbus, withHellwal ? true }:
let
  # The decode patch is written against 1.6.0 with byte-identical output; any other version stays stock so a bump cannot break the build.
  libwebpThumbnail = if libwebp.version == "1.6.0"
    then libwebp.overrideAttrs (old: { patches = (old.patches or [ ]) ++ [ ./libwebp-decode-speed.patch ]; })
    else libwebp;
in
stdenv.mkDerivation {
  pname = "ballpaper";
  version = "0.1.0";
  src = lib.cleanSourceWith {
    src = ./..;
    filter = path: type: lib.cleanSourceFilter path type
      && !(lib.elem (baseNameOf path) [ "build" "build-codeql" "result" ".git" "__pycache__" "website" ".github" ]);
  };
  nativeBuildInputs = [ meson ninja pkg-config wayland-scanner autoAddDriverRunpath makeWrapper ];
  buildInputs = [ wayland wayland-protocols libglvnd freetype fontconfig cairo pango
    harfbuzz libxkbcommon glib nlohmann_json tomlplusplus libwebpThumbnail libjpeg libpng zlib curl libsecret ffmpeg-headless libpulseaudio
    (stb.overrideAttrs (_: {
      version = "unstable-2025-10-26";
      src = fetchFromGitHub {
        owner = "nothings"; repo = "stb";
        rev = "f1c79c02822848a9bed4315b12c8c8f3761e1296";
        hash = "sha256-BlyXJtAI7WqXCTT3ylww8zoG0hBxaojJnQDvdQOXJPE=";
      };
    }))
  ];
  nativeCheckInputs = [ dbus ];
  doCheck = true;
  postFixup = ''
    wrapProgram $out/bin/ballpaper --prefix PATH : ${lib.makeBinPath ([ ffmpeg-headless yt-dlp wl-clipboard xdg-utils ] ++ lib.optionals withHellwal [ hellwal ])}
    wrapProgram $out/bin/ballpaperd --prefix PATH : ${lib.makeBinPath ([ ffmpeg-headless ] ++ lib.optionals withHellwal [ hellwal ])}
    wrapProgram $out/bin/ballpaperctl --prefix PATH : ${lib.makeBinPath ([ ffmpeg-headless yt-dlp ] ++ lib.optionals withHellwal [ hellwal ])}
  '';
  meta = { description = "Native Wayland wallpaper browser"; license = lib.licenses.mit;
    platforms = lib.platforms.linux; mainProgram = "ballpaper"; };
}
